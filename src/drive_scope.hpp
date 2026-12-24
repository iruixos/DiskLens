#pragma once
#include "scanner.hpp"
#include <map>
#include <memory>
#include <set>

namespace lens {
struct DriveScope;
// No filter means the original report. Item IDs, mount numbers and the scan
// target always refer to that report, even when the visible rows change.
using DriveFilter=std::shared_ptr<const DriveScope>;
struct DriveScope {
    std::vector<Id> mounts;
    std::vector<int> position;
    unsigned drives=0,visibleDrives=0;
    bool splitDrive=false;
    ScanSummary summary;
    ReportStats stats;
    bool condensed=false,partial=false,snapshots=false,limitedDirect=false,limitedIndependent=false;

    bool includes(Id mount) const {
        return mount<position.size() && position[mount]>=0;
    }
    bool contains(const Report &r,Id node) const {
        return node!=none && includes(node<r.items.size()?r.items[node].volume:Id(node-r.items.size()));
    }
    bool indexedRanking(DirectoryMode mode) const {
        return mode==DirectoryMode::Direct?limitedDirect:mode==DirectoryMode::Independent && limitedIndependent;
    }
    // Indices are local to a single report. Resolve mount identities again
    // before applying a selection to the next scan.
    static DriveFilter select(const Report &,const std::set<Id> &hidden);
    DriveFilter restored(const Report &) const;
private:
    // A new device can reuse a drive name. Only carry exclusions across
    // rescans when the actual members still match.
    std::map<std::pair<uint64_t,std::string>,MountRef> omitted;
};
inline const ReportStats &visibleStats(const Report &report,const DriveFilter &filter) {
    return filter?filter->stats:static_cast<const ReportStats &>(report);
}
}
