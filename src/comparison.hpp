#pragma once
#include "drive_scope.hpp"
#include <optional>

namespace lens {
// Two consecutive completed scans, one result view. The previous side
// keeps raw component names and measurements only, never a second index.
class Comparison {
public:
    enum State {First, Pending, Ready, TargetChanged, OptionsChanged, ModeChanged,
                MountsChanged, Incomplete, TooLarge, Unavailable};
    enum Filter {Changes, Growth, Reduction, Unchanged, Added, Gone};
    struct Context {
        bool admin=false,external=false;
        unsigned unknown=0;
    };
    struct Row {
        Id before=none,now=none;
        bool operator==(const Row &) const=default;
    };
    struct Values {
        uint64_t before,now;
        uint64_t magnitude() const {return now>=before?now-before:before-now;}
    };
    struct Coverage {
        bool partial=false,condensed=false;
    };
    // Comparable file paths only. Directory subtotals can overlap.
    struct FileChanges {
        TypeTotal added,gone;
        std::array<Values,typeCount> types{};
    };
    struct Group {
        std::vector<Row> rows;
        std::vector<Id> growing,shrinking,added,gone;
        Id changed=0;
        bool missingLengths=false;
        std::vector<bool> missingByMount;
        // A filtered view retains just positions in the original ordering.
        const Group *source=nullptr;
        std::vector<Id> visible;
        Id count(Filter filter) const;
        Row at(Filter filter,Id position) const;
    };
    State state=First;
    int64_t previousTime=0,currentTime=0;
    bool partial=false,condensed=false,uncertainSnapshots=false,aliases=false;
    bool snapshots=false,apparent=false;
    // The budget is for the current run. The caller reserves the returned
    // amount before a local walk. A remote helper keeps its own limits.
    uint64_t capture(const Report &,Context,Progress &,std::stop_token);
    void compare(const Report &,Context,Progress &,std::stop_token);
    const Group &group(bool history,bool files,SizeMetric metric) const {
        return groups[index(history,files,metric)];
    }
    Values values(const Report &,Row,SizeMetric) const;
    Coverage coverage(const DriveFilter &drives) const;
    std::optional<Values> totals(bool history,SizeMetric,const DriveFilter &drives={}) const;
    std::vector<std::optional<Values>> mountTotals(bool history,SizeMetric) const;
    FileChanges fileChanges(bool history,SizeMetric,const DriveFilter &drives={}) const;
    Group select(const Report &,const Group &,const DriveScope &) const;
    bool includes(const Report &,Row,const DriveScope &) const;
    const char *name(const Report &,Row) const;
    uint64_t parentKey(const Report &r,Row row) const {
        // IDs from the preceding scan and this scan are independent.
        return row.now!=none?r.items[row.now].parent:(uint64_t{1}<<32)|old[row.before].parent;
    }
    std::string path(const Report &,Row) const;
    uint64_t memory() const;
private:
    static unsigned index(bool history,bool files,SizeMetric metric) {
        return 4*history+2*files+(metric==SizeMetric::Apparent);
    }
    struct Previous {
        uint64_t bytes,apparent;
        Id parent,offset,volume;
        uint16_t flags;
    };
    struct Mount {
        MountRef ref;
        bool external,alias;
        Coverage limits{};
    };
    using Summary=std::array<std::array<uint64_t,2>,2>;
    Summary earlier{},latest{};
    std::vector<Summary> earlierByMount,latestByMount;
    std::vector<Id> currentMount;
    std::array<Group,8> groups;
    std::array<std::vector<FileChanges>,4> changesByMount;
    std::vector<Previous> old;
    std::vector<char> names;
    std::vector<Mount> mounts;
    Context prior;
    std::string folder;
    bool targeted=false,unattributed=false;
    uint64_t budget=0;
    void discard(State);
    void observe(const Report &,Context,Summary &,std::vector<Summary> &,const std::vector<Id> &toOld={});
    void build(const Report &,Context,Pacer &);
};
}
