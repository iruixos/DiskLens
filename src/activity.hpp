#pragma once
#include "scanner.hpp"
#include "preference.hpp"
#include <QWidget>
#include <deque>
#include <optional>

class QLabel;
class QPushButton;

namespace lens {
// Samples come from the desktop timer, never the per-entry loop. Keep a
// short window so a stalled device decays to zero and a pause resets it.
class ScanMetrics {
    struct Point { qint64 ms; uint64_t entries; };
    std::deque<Point> recent;
    qint64 pausedAt=-1,pausedMs=0;
    qint64 lastChange=0;
    uint32_t volume=0;
    uint64_t skipped=0;
public:
    qint64 activeMs=0,quietMs=0;
    std::optional<uint64_t> perSecond;
    void sample(qint64 elapsedMs,const ScanActivity &,bool walking,bool paused);
};

class ActivityPanel final : public QWidget {
    ScanMetrics metrics;
    QLabel *disk,*mount,*volumes,*entries,*rate,*elapsed,*memory,*helper,*folder;
    QPushButton *reveal;
    SizeFormat format;
    bool hiddenFolders=false;
    QString abbreviated;
    qint64 nextMemoryCheck=0;
    void displayFolder();
public:
    ActivityPanel();
    void begin(bool administrator,SizeFormat sizes={},bool hideFolders=false);
    void present(const ScanActivity &,Progress::Stage,qint64 elapsedMs,bool paused,bool stopping);
    qint64 quietMs() const {return metrics.quietMs;}
    void clear();
};
}
