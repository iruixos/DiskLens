#pragma once
#include "file_types.hpp"
#include "target.hpp"
#include "workload.hpp"
#include <atomic>
#include <algorithm>
#include <functional>
#include <limits>
#include <span>
#include <stop_token>
#include <string_view>
#include <vector>

namespace lens {
using Id = uint32_t;
inline constexpr Id none = std::numeric_limits<Id>::max();
inline constexpr int64_t unknownModified=std::numeric_limits<int64_t>::min();
enum class SizeMetric { Allocated, Apparent };
inline constexpr uint64_t unknownSize=UINT64_MAX;
// A set of sparse files can exceed 64 bits even on a small filesystem.
// Never turn an unknown or overflowing total into a small apparent size.
inline uint64_t addLength(uint64_t a,uint64_t b) {
    return b>=unknownSize-a?unknownSize:a+b;
}
inline bool sizeFirst(uint64_t a,uint64_t b,Id left,Id right) {
    if (a==b) return left<right;
    return a!=unknownSize && (b==unknownSize || a>b);
}
// Retain enough candidates for every dashboard limit, including after compaction.
inline constexpr unsigned maxRanks=20;
// Bound the amount of sorting still done after Stop during collection.
inline constexpr size_t stoppedRowLimit=8192;
enum Flag : uint16_t { Directory=1, Partial=2, Duplicate=4, Root=8, Condensed=16,
                       SnapshotRoot=32, InSnapshot=64, ContainsSnapshots=128, Hidden=256 };
struct Entry {
    uint64_t bytes;
    Id parent, offset;
    uint32_t volume;
    uint16_t flags;
    int64_t modified=unknownModified; // Unix seconds, including times before 1970.
    uint64_t apparent=unknownSize; // File length, or sum of contained file lengths.
    bool has(Flag f) const { return flags & f; }
    // A partial directory holds a lower bound. On a regular file Partial
    // means the block count is unavailable. Its length can still be known.
    bool missingBlocks() const { return has(Partial) && !has(Directory); }
    uint64_t size(SizeMetric metric) const {
        return metric==SizeMetric::Apparent?apparent:missingBlocks()?unknownSize:bytes;
    }
    // A snapshot starts a separate accounting tree but stays under its real path.
    bool countsInParent() const { return !(flags & (Duplicate|SnapshotRoot)); }
    void includeChild(const Entry &child) {
        if (child.countsInParent()) {
            bytes+=child.bytes;
            apparent=addLength(apparent,child.apparent);
        }
        if (child.flags & (SnapshotRoot|ContainsSnapshots)) flags|=ContainsSnapshots;
        flags|=child.flags & Partial;
    }
};
struct Totals {
    // Sum of per-entry blocks for ranking. Shared extents can appear repeatedly.
    uint64_t bytes=0, files=0, dirs=0, skipped=0;
};
struct Space {
    uint64_t used=0, capacity=0;
    uint32_t unavailable=0;
};
inline constexpr uint64_t noTime=UINT64_MAX;
// All values are nanoseconds. Query time sums just the fstatvfs calls.
// The other timings are offsets from the start of the directory walk.
struct Timings {
    uint64_t query=noTime, dirs=noTime, files=noTime, skipped=noTime;
};
struct ScanSummary {
    Totals counts;
    Timings times;
    // Explicit targets have an allocation subtotal and no independent capacity.
    // Only All drives shows filesystem usage and a capacity denominator.
    uint64_t used=UINT64_MAX, capacity=0;
    bool partialUsage=false;
    bool hasUsage() const {
        // An unreadable target is different from a successfully scanned empty folder.
        return used!=UINT64_MAX && (capacity || !partialUsage || counts.dirs || counts.files);
    }
};
// One bounded, transient sample for the progress panel. A position of zero
// means traversal has not started. Older helpers only supply the position.
struct ScanActivity {
    static constexpr size_t maxName=160;
    ScanSummary summary;
    uint32_t position=0, volumes=0, completed=0;
    uint64_t helperPeak=0;
    std::string mount,folder;
};
struct MountTotals : Totals {
    bool visited=false, alias=false;
    uint64_t hiddenFiles=0, hiddenDirs=0;
    Id filesystem=none; // Index of the first mount of this filesystem.
    uint64_t used=0, capacity=0, snapshotsExcluded=0;
    uint64_t snapshotsIncluded=0, snapshotBytes=0;
    uint64_t apparent=0; // Live file lengths from the indexed roots, including condensed subtotals.
    uint64_t liveBytes() const { return bytes-snapshotBytes; }
    bool hasUsage(bool interrupted) const {
        return visited && !alias && (files || dirs || (!skipped && !interrupted));
    }
    bool condensed() const {return hiddenFiles || hiddenDirs;}
};
struct Progress : ScanControl {
    ScanTarget target;
    enum Stage { Discovering,Walking,Compacting,Transferring,Ranking,Comparing,Restoring };
    std::atomic<Stage> stage{Discovering};
    // Optional synchronous observer for headless scans. Set before starting.
    std::function<void(Stage)> onStage;
    void enter(Stage next) {
        stage=next;
        if (onStage) onStage(next);
    }
    uint64_t budget=indexBudget();
    bool includeSnapshots=false;
    std::atomic<bool> closing{false};
    // The counters and current volume must always describe the same batch.
    ScanSummary snapshot() const { std::lock_guard lock(mutex);return latest.summary; }
    ScanActivity activity() const { std::lock_guard lock(mutex);return latest; }
    void publish(const ScanActivity &value) { std::lock_guard lock(mutex);latest=value; }
private:
    mutable std::mutex mutex;
    ScanActivity latest;
};
enum class DirectoryMode { Overall, Independent, Direct };

enum class AgeBand : uint8_t { Week, Month, HalfYear, Year, Older, Future, Unknown, Count };
inline constexpr unsigned ageCount=unsigned(AgeBand::Count);
// Use the same rolling 24-hour intervals for the chart and its drill-down.
// Unsigned subtraction also handles dates before 1970 without signed overflow.
constexpr AgeBand fileAge(int64_t modified,int64_t reference) {
    if (modified==unknownModified) return AgeBand::Unknown;
    if (modified>reference) return AgeBand::Future;
    const auto elapsed=uint64_t(reference)-uint64_t(modified);
    constexpr uint64_t day=86400;
    if (elapsed<=7*day) return AgeBand::Week;
    if (elapsed<=30*day) return AgeBand::Month;
    if (elapsed<=180*day) return AgeBand::HalfYear;
    if (elapsed<=365*day) return AgeBand::Year;
    return AgeBand::Older;
}
struct AgeTotal {
    uint64_t bytes=0,files=0,missing=0;
    void include(AgeTotal part) {
        bytes=addLength(bytes,part.bytes);
        files+=part.files;
        missing+=part.missing;
    }
};

struct DirectFolder {
    Id id;
    uint64_t bytes;
    bool precedes(const DirectFolder &other) const {
        return bytes==other.bytes?id<other.id:bytes>other.bytes;
    }
    bool operator==(const DirectFolder &) const=default;
};

// Preserve the same bounded leaders for a mount and for the whole report.
// A large drive can occupy every position in the combined rankings.
struct ReportStats {
    struct Ranking {
        std::vector<Id> dirs,files,independent;
        std::vector<DirectFolder> direct;
        void addDirect(DirectFolder folder);
    };
    Ranking live,history,apparentLive,apparentHistory;
    Ranking &ranking(bool snapshots,SizeMetric metric) {
        if (metric==SizeMetric::Apparent) return snapshots?apparentHistory:apparentLive;
        return snapshots?history:live;
    }
    const Ranking &ranking(bool snapshots,SizeMetric metric) const {
        if (metric==SizeMetric::Apparent) return snapshots?apparentHistory:apparentLive;
        return snapshots?history:live;
    }
    FileBreakdown fileTypes;
    std::array<std::array<AgeTotal,ageCount>,2> ages{};
    std::array<std::array<Id,typeCount>,2> indexedFiles{};
    void clearIndex() {
        ages={};
        indexedFiles={};
        live={}; history={}; apparentLive={}; apparentHistory={};
    }
};

struct Report : ReportStats {
    int64_t ageReference=unknownModified;
    bool targeted=false;
    std::string folder;
    const std::string &scanRoot(size_t volume) const {return folder.empty()?volumes[volume].path:folder;}
    // Populated on multi-mount scans. Older helpers can only supply the
    // retained file names and direct contents for individual mounts.
    std::vector<ReportStats> byMount;
    bool collectedByMount=false;
    // Old helpers only provide indexed rows for the two new rankings.
    bool collectedRankings=false;
    bool indexedRanking(DirectoryMode mode) const {
        if (mode==DirectoryMode::Overall || collectedRankings) return false;
        for (const auto &v:perVolume)
            if (v.hiddenDirs || (mode==DirectoryMode::Direct && v.hiddenFiles)) return true;
        return false;
    }
    std::vector<Volume> volumes;
    std::vector<MountTotals> perVolume;
    std::vector<ExcludedMount> excluded;
    std::vector<Entry> items;
    std::vector<char> names;
    std::vector<Id> order,apparentOrder;
    bool legacyDates=false,legacySizes=false,missingSizes=false;
    bool canCompare() const {return !apparentOrder.empty();}
    Id datedEntries=0;
    // Independent snapshot trees, largest first, including nested snapshots.
    std::vector<Id> snapshotRoots;
    // Direct children of node n occupy [starts[n], starts[n+1]) in children.
    // Synthetic mount nodes start after the real entries.
    std::vector<Id> starts, children, positions, apparentChildren;
    bool largerFirst(Id a,Id b,SizeMetric metric=SizeMetric::Allocated) const {
        return sizeFirst(items[a].size(metric),items[b].size(metric),a,b);
    }
    std::span<const Id> siblings(Id node,SizeMetric metric) const {
        if (node>=starts.size() || node+1>=starts.size() ||
            (metric==SizeMetric::Apparent && !canCompare())) return {};
        const auto &ids=metric==SizeMetric::Apparent?apparentChildren:children;
        return std::span(ids).subspan(starts[node],starts[node+1]-starts[node]);
    }
    // Reversing known rows is its own inverse. Missing measurements stay last.
    size_t sortedRow(std::span<const Id> ids,size_t i,SizeMetric metric,bool ascending) const {
        if (!ascending || ids.empty()) return i;
        size_t end=ids.size();
        if (items[ids.back()].size(metric)==unknownSize)
            end=std::partition_point(ids.begin(),ids.end(),[this,metric](Id id){
                return items[id].size(metric)!=unknownSize;
            })-ids.begin();
        return i<end?end-1-i:i;
    }
    // A directory always ranks ahead of its descendants, including ties
    // (the parent has the earlier ID). A snapshot starts a new size tree.
    bool independentDirectory(Id id) const {
        const auto &e=items[id];
        return e.has(Directory) && !(e.flags&(Root|Duplicate)) &&
               (e.has(SnapshotRoot) || items[e.parent].has(Root));
    }
    Id parentNode(Id id) const {
        const auto &entry=items[id];
        return items[entry.parent].has(Root)?Id(items.size()+entry.volume):entry.parent;
    }
    std::vector<std::string> issues;
    Totals total;
    Timings times;
    Space space() const;
    uint64_t liveBytes() const {
        uint64_t sum=0;
        for (const auto &mount:perVolume) sum+=mount.liveBytes();
        return sum;
    }
    bool partialTarget() const {return total.skipped || stopped || snapshotInfoUnavailable;}
    ScanSummary summary() const {
        if (targeted) return {total,times,liveBytes(),0,partialTarget()};
        auto s=space();
        if (!s.capacity) return {total,times};
        return {total,times,s.used,s.capacity,s.unavailable!=0};
    }
    bool includeSnapshots=false;
    bool snapshotInfoUnavailable=false;
    uint64_t links=0, special=0, aliases=0, atimeSkips=0;
    bool stopped=false;
    void discardIndex();
    bool totalsOnly() const {return stopped && items.empty() && (total.files || total.dirs);}
    uint32_t lastMount=none;
    bool condensed() const {
        for (const auto &v:perVolume) if (v.condensed()) return true;
        return false;
    }
    const char *name(Id id) const { return names.data()+items[id].offset; }
    std::string path(Id id) const;
    Id add(std::string_view name, Id parent, uint32_t volume, uint64_t bytes, uint16_t flags,
           int64_t modified=unknownModified,uint64_t apparent=unknownSize);
};

// The administrator helper collects metadata only. Both scan modes build
// the sorted index in the unprivileged desktop process.
Report collectMetadata(const Inventory &,bool,Progress &,std::stop_token,const std::string &home={});
void rankMetadata(Report &,Progress &,std::stop_token);
Report scan(const Inventory &inventory, bool external, Progress &progress, std::stop_token cancel,
            const std::string &home = {});
// Read just the direct subdirectories of one expanded picker row.
std::vector<std::string> listFolders(const Volume &,const std::string &path,std::stop_token,
                                     const ScanTarget &home={});
}
