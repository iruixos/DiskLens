#include "drive_scope.hpp"
#include "dashboard.hpp"

namespace lens {
namespace {
void mergeStats(const Report &r,ReportStats &result,const ReportStats &part) {
    result.fileTypes.indexedOnly|=part.fileTypes.indexedOnly;
    for (bool history:{false,true}) {
        for (unsigned i=0;i<typeCount;++i) {
            auto &total=result.fileTypes.scopes[history][i];
            total.files+=part.fileTypes.scopes[history][i].files;
            total.bytes+=part.fileTypes.scopes[history][i].bytes;
            result.indexedFiles[history][i]+=part.indexedFiles[history][i];
        }
        // The combined top 20 is contained in the union of each mount's
        // top 20. Keep the same tie break as the full scan.
        for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
            auto &to=result.ranking(history,metric);
            const auto &from=part.ranking(history,metric);
            auto combine=[&](std::vector<Id> &out,const std::vector<Id> &ids) {
                if (ids.empty()) return;
                out.insert(out.end(),ids.begin(),ids.end());
                std::sort(out.begin(),out.end(),[&](Id a,Id b){return r.largerFirst(a,b,metric);});
                if (out.size()>maxRanks) out.resize(maxRanks);
            };
            combine(to.files,from.files);
            combine(to.dirs,from.dirs);
            combine(to.independent,from.independent);
            for (auto folder:from.direct) to.addDirect(folder);
        }
    }
}
}

DriveFilter DriveScope::select(const Report &r,const std::set<std::string> &keys,const DriveScope *previous) {
    if (keys.empty() || r.volumes.size()<2 || r.volumes.size()!=r.perVolume.size()) return {};
    const auto groups=groupDrives(r);
    auto view=std::make_shared<DriveScope>();
    view->drives=groups.size();
    view->position.resize(r.volumes.size());
    for (const auto &group:groups) {
        if (!keys.contains(group.key)) continue;
        if (previous && !std::all_of(group.mounts.begin(),group.mounts.end(),[&](Id i){
            const auto &v=r.volumes[i];
            auto it=previous->omitted.find({v.id,v.path});
            return it!=previous->omitted.end() && it->second==MountRef(v);
        })) continue;
        view->hidden.insert(group.key);
        for (Id i:group.mounts) {
            const auto &v=r.volumes[i];
            view->position[i]=-1;
            view->omitted.try_emplace(std::pair(v.id,v.path),v);
        }
    }
    if (view->hidden.empty() || view->hidden.size()==groups.size()) return {};
    auto &s=view->summary;
    Space space;
    uint64_t live=0;
    bool overflow=false;
    for (Id i=0;i<r.volumes.size();++i) {
        if (!view->includes(i)) continue;
        view->position[i]=int(view->mounts.size());
        view->mounts.push_back(i);
        const auto &v=r.perVolume[i];
        s.counts.files+=v.files;
        s.counts.dirs+=v.dirs;
        s.counts.skipped+=v.skipped;
        s.counts.bytes+=v.bytes;
        live+=v.liveBytes();
        view->snapshots|=v.snapshotsIncluded || v.snapshotBytes;
        view->condensed|=v.condensed();
        view->limitedDirect|=!r.collectedByMount && v.condensed();
        view->limitedIndependent|=!r.collectedRankings && v.hiddenDirs;
        if (i<r.byMount.size()) mergeStats(r,view->stats,r.byMount[i]);
        else if (v.files) view->stats.fileTypes.indexedOnly=true;
        if (v.filesystem==none) ++space.unavailable;
        else if (v.filesystem==i) {
            if (v.capacity>UINT64_MAX-space.capacity || v.used>v.capacity) overflow=true;
            else {space.capacity+=v.capacity;space.used+=v.used;}
        }
    }
    view->partial=s.counts.skipped || r.stopped || r.snapshotInfoUnavailable;
    // Timings belong to the whole walk. Leave them in Scan details.
    if (r.targeted) {
        s.used=live;
        s.partialUsage=view->partial;
    } else if (space.capacity && !overflow) {
        s.used=space.used;
        s.capacity=space.capacity;
        s.partialUsage=space.unavailable!=0;
    }
    return view;
}
}
