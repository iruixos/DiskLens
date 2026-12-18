#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <stop_token>

namespace lens {
// The desktop and helper both keep one low-priority worker. The scheduler
// may impose a lower priority than requested. Never try to raise it.
struct Pacing {
    static constexpr unsigned minNice=15,maxNice=19,minBreak=2,maxBreak=30;
    static constexpr unsigned steps=512,workMs=6;
    unsigned niceLevel=15,breakMs=12;
    constexpr bool valid() const {
        return niceLevel>=minNice && niceLevel<=maxNice && breakMs>=minBreak && breakMs<=maxBreak;
    }
    bool operator==(const Pacing &) const=default;
};

struct ScanProfile {
    enum Mode { Eco, Balanced, Performance, Custom };
    Mode mode=Balanced;
    Pacing custom;
    constexpr Pacing pacing() const {
        switch (mode) {
            case Eco: return {19,24};
            case Balanced: return {};
            case Performance: return {15,3};
            case Custom: return custom.valid()?custom:Pacing{};
        }
        return {};
    }
    bool operator==(const ScanProfile &) const=default;
};

// Apply only on the scanning thread. The UI retains normal scheduling.
void lowerWorkerPriority(Pacing pacing={});
uint64_t indexBudget();

class ScanControl {
    std::mutex mutex;
    std::condition_variable_any wake;
    std::atomic<bool> paused{false};
public:
    // Set before starting the worker. Pause and Stop remain independent.
    Pacing pacing;
    void setPaused(bool value);
    bool isPaused() const { return paused.load(); }
    std::chrono::steady_clock::duration rest(std::stop_token stop, bool delay);
};

class Pacer {
    using Clock = std::chrono::steady_clock;
    ScanControl &control;
    std::stop_token stop;
    Clock::time_point started=Clock::now();
    Clock::time_point origin=started;
    unsigned entries=0;
public:
    struct IndexStopped {};
    void indexCheckpoint() {
        checkpoint(false);
        if (stop.stop_requested()) throw IndexStopped{};
    }
    Pacer(ScanControl &control,std::stop_token stop):control(control),stop(stop) {}
    void startWalk() { origin=started=Clock::now(); }
    uint64_t elapsedNs() const {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-origin).count();
    }
    // Limit both large bursts of cached lookups and sustained CPU work.
    void checkpoint(bool lookup=true) {
        bool rest=(lookup && ++entries>=Pacing::steps) ||
                  Clock::now()-started>=std::chrono::milliseconds(Pacing::workMs);
        if (!rest && !control.isPaused()) return;
        origin+=control.rest(stop,rest);
        started=Clock::now();
        entries=0;
    }
};
}
