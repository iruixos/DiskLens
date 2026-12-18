// Run via profiles.py. Only this benchmark adds latency to metadata queries.
#include "guard.hpp"
#include "scanner.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTimer>
#include <cassert>
#include <fcntl.h>
#include <iostream>
#include <sys/resource.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace lens;
namespace {
thread_local unsigned lookups=0,latency=0;
long cpuUs(const rusage &u) {
    return (u.ru_utime.tv_sec+u.ru_stime.tv_sec)*1000000+u.ru_utime.tv_usec+u.ru_stime.tv_usec;
}
}

extern "C" int __real_statx(int,const char *,int,unsigned,struct statx *);
extern "C" int __wrap_statx(int fd,const char *path,int flags,unsigned mask,struct statx *out) {
    ++lookups;
    if (latency) std::this_thread::sleep_for(std::chrono::microseconds(latency));
    return __real_statx(fd,path,flags,mask,out);
}

int main(int argc,char **argv) {
    if (argc!=3 || !restrictFilesystem()) return 2;
    QCoreApplication app(argc,argv);
    const int mode=std::stoi(argv[1]),delay=std::stoi(argv[2]);
    assert(mode>=0 && mode<=3 && delay>=0 && delay<=1000);
    struct statx st{};
    assert(statx(AT_FDCWD,"Fixture",AT_SYMLINK_NOFOLLOW,STATX_MNT_ID|STATX_TYPE,&st)==0 && S_ISDIR(st.stx_mode));
    Inventory inventory{{{st.stx_mnt_id,"Fixture","/dev/test","fixture","/"}}};
    Progress progress;
    progress.pacing=ScanProfile{static_cast<ScanProfile::Mode>(mode),{17,8}}.pacing();
    QElapsedTimer clock;
    QTimer timer;
    timer.setTimerType(Qt::PreciseTimer);
    qint64 last=0,maxGap=0;
    auto tick=[&] {
        auto now=clock.nsecsElapsed();
        maxGap=std::max(maxGap,now-last);
        last=now;
    };
    QObject::connect(&timer,&QTimer::timeout,tick);
    unsigned queries=0;
    int niceLevel=0;
    Report report;
    rusage before{},after{};
    assert(!getrusage(RUSAGE_SELF,&before));
    clock.start();
    timer.start(5);
    std::jthread worker([&](std::stop_token token){
        lowerWorkerPriority(progress.pacing);
        niceLevel=getpriority(PRIO_PROCESS,0);
        latency=delay;
        report=scan(inventory,false,progress,token);
        queries=lookups;
        QMetaObject::invokeMethod(&app,&QCoreApplication::quit,Qt::QueuedConnection);
    });
    app.exec();
    worker.join();
    tick();
    assert(!getrusage(RUSAGE_SELF,&after));
    assert(report.total.files==8192 && report.total.dirs==64 && !report.total.skipped);
    assert(report.live.files.size()==maxRanks && !report.condensed() && !report.stopped);
    std::cout<<last/1e6<<" "<<maxGap/1e6<<" "<<after.ru_maxrss<<" "<<queries<<" "
             <<after.ru_inblock-before.ru_inblock<<" "<<(cpuUs(after)-cpuUs(before))/1000.<<" "<<niceLevel<<"\n";
}
