#include "workload.hpp"
#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <linux/ioprio.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace lens {
void lowerWorkerPriority(Pacing pacing) {
    if (!pacing.valid()) pacing={};
    errno=0;
    int current=getpriority(PRIO_PROCESS,0);
    if (!errno && current<static_cast<int>(pacing.niceLevel)) setpriority(PRIO_PROCESS,0,pacing.niceLevel);
    // Scheduling support varies by device. The pacer runs regardless.
    syscall(SYS_ioprio_set,IOPRIO_WHO_PROCESS,0,IOPRIO_CLASS_IDLE << IOPRIO_CLASS_SHIFT);
}

uint64_t indexBudget() {
    constexpr uint64_t MiB=1024*1024;
    uint64_t budget=128*MiB;
    std::ifstream mem("/proc/meminfo");
    std::string key,unit;
    uint64_t kib;
    while (mem>>key>>kib>>unit) {
        if (key=="MemAvailable:") {
            budget=std::min<uint64_t>(1024*MiB,kib*1024/8);
            break;
        }
    }

    // On a constrained desktop or container the process can have a much
    // smaller allowance than the host. Check cgroup v2 limits up the tree.
    namespace fs=std::filesystem;
    const fs::path root="/sys/fs/cgroup";
    std::ifstream groups("/proc/self/cgroup");
    std::string group;
    while (std::getline(groups,group)) {
        if (!group.starts_with("0::/")) continue;
        const auto path=fs::path(group.substr(3)).lexically_normal().relative_path();
        for (auto dir=root/path;;dir=dir.parent_path()) {
            uint64_t limit,used;
            if ((std::ifstream(dir/"memory.max")>>limit) && (std::ifstream(dir/"memory.current")>>used)) {
                const uint64_t remaining=limit>used?limit-used:0;
                budget=std::min(budget,remaining/8);
            }
            if (dir==root || dir==dir.root_path()) break;
        }
    }
    return budget;
}

void ScanControl::setPaused(bool value) {
    {
        std::lock_guard lock(mutex);
        paused=value;
    }
    wake.notify_all();
}
std::chrono::steady_clock::duration ScanControl::rest(std::stop_token stop,bool delay) {
    std::unique_lock lock(mutex);
    if (delay) wake.wait_for(lock,stop,std::chrono::milliseconds(pacing.valid()?pacing.breakMs:Pacing{}.breakMs),
                            [this]{return paused.load();});
    if (!paused) return {};
    const auto begin=std::chrono::steady_clock::now();
    wake.wait(lock,stop,[this]{return !paused.load();});
    return std::chrono::steady_clock::now()-begin;
}
}
