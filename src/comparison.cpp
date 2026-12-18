#include "comparison.hpp"
#include <map>

namespace lens {
Id Comparison::Group::count(Filter filter) const {
    switch (filter) {
    case Growth:return growing.size();
    case Reduction:return shrinking.size();
    case Unchanged:return rows.size()-changed;
    default:return changed;
    }
}

Comparison::Row Comparison::Group::at(Filter filter,Id pos) const {
    switch (filter) {
    case Growth:return rows[growing[pos]];
    case Reduction:return rows[shrinking[pos]];
    case Unchanged:return rows[changed+pos];
    default:return rows[pos];
    }
}

Comparison::Values Comparison::values(const Report &r,Row row,SizeMetric metric) const {
    return {row.before==none?0:metric==SizeMetric::Allocated?old[row.before].bytes:old[row.before].apparent,
            row.now==none?0:r.items[row.now].size(metric)};
}

std::optional<Comparison::Values> Comparison::totals(bool history,SizeMetric metric) const {
    if (state!=Ready || partial || uncertainSnapshots) return {};
    const bool lengths=metric==SizeMetric::Apparent;
    if ((lengths && !apparent) || (history && !snapshots)) return {};
    Values net{earlier[history][lengths],latest[history][lengths]};
    if (net.before==unknownSize || net.now==unknownSize) return {};
    return net;
}

const char *Comparison::name(const Report &r,Row row) const {
    return row.now!=none?r.name(row.now):names.data()+old[row.before].offset;
}

std::string Comparison::path(const Report &r,Row row) const {
    if (row.now!=none) return r.path(row.now);
    std::vector<Id> parts;
    for (Id id=row.before;id!=none;id=old[id].parent) parts.push_back(id);
    std::string text;
    for (auto it=parts.rbegin();it!=parts.rend();++it) {
        if (!text.empty() && text.back()!='/') text+='/';
        text+=names.data()+old[*it].offset;
    }
    return text;
}

uint64_t Comparison::memory() const {
    uint64_t bytes=old.capacity()*sizeof(Previous)+names.capacity()+mounts.capacity()*sizeof(Mount)+folder.size();
    for (auto &m:mounts) bytes+=m.ref.path.size()+m.ref.source.size()+m.ref.root.size()+m.ref.fs.size();
    for (auto &g:groups)
        bytes+=g.rows.capacity()*sizeof(Row)+(g.growing.capacity()+g.shrinking.capacity())*sizeof(Id);
    return bytes;
}

void Comparison::discard(State reason) {
    const auto previous=previousTime,current=currentTime;
    *this=Comparison{};
    state=reason;
    previousTime=previous;
    currentTime=current;
}

void Comparison::observe(const Report &r,Context context,Summary &summary) {
    partial|=r.total.skipped || context.unknown;
    condensed|=r.condensed();
    uncertainSnapshots|=r.snapshotInfoUnavailable;
    aliases|=r.links || r.aliases;
    // Whole-scope totals come from the scan, never from summing nested
    // folders. Compaction retains subtotals even when it drops file rows.
    uint64_t roots=0;
    for (const auto &v:r.perVolume) {
        partial|=v.skipped!=0;
        summary[0][0]=addLength(summary[0][0],v.liveBytes());
        summary[0][1]=addLength(summary[0][1],v.apparent);
        summary[1][0]=addLength(summary[1][0],v.snapshotBytes);
        roots+=v.snapshotsIncluded;
    }
    if (r.snapshotRoots.size()!=roots) summary[1][1]=unknownSize;
    else for (auto root:r.snapshotRoots) summary[1][1]=addLength(summary[1][1],r.items[root].apparent);
}

uint64_t Comparison::capture(const Report &r,Context context,Progress &progress,std::stop_token stop) {
    discard(First);
    if (r.stopped || r.items.empty() || r.volumes.empty()) {state=Incomplete;return 0;}
    if (r.includeSnapshots!=progress.includeSnapshots) {state=OptionsChanged;return 0;}
    const bool targetedNow=!progress.target.all();
    if (r.targeted!=targetedNow || r.folder!=progress.target.folder) {state=TargetChanged;return 0;}
    budget=progress.budget;
    const auto bytes=r.items.size()*sizeof(Previous)+r.names.size()+r.volumes.size()*sizeof(Mount);
    if (bytes>budget/3) {state=TooLarge;return 0;}
    try {
        Pacer pacer(progress,stop);
        prior=context;
        targeted=r.targeted;
        folder=r.folder;
        snapshots=r.includeSnapshots;
        apparent=!r.legacySizes;
        observe(r,context,earlier);
        mounts.reserve(r.volumes.size());
        for (size_t i=0;i<r.volumes.size();++i)
            mounts.push_back({MountRef(r.volumes[i]),r.volumes[i].external,r.perVolume[i].alias});
        old.reserve(r.items.size());
        for (const auto &e:r.items) {
            if (!(old.size()&8191)) pacer.indexCheckpoint();
            old.push_back({e.bytes,e.apparent,e.parent,e.offset,e.volume,e.flags});
        }
        names.reserve(r.names.size());
        for (size_t i=0;i<r.names.size();i+=256*1024) {
            pacer.indexCheckpoint();
            names.insert(names.end(),r.names.begin()+i,r.names.begin()+std::min(r.names.size(),i+256*1024));
        }
        state=Pending;
        return memory();
    } catch (const Pacer::IndexStopped &) {discard(Incomplete);}
      catch (const std::bad_alloc &) {discard(TooLarge);}
      catch (const std::length_error &) {discard(TooLarge);}
    return 0;
}

void Comparison::compare(const Report &r,Context context,Progress &progress,std::stop_token stop) {
    if (r.stopped || stop.stop_requested() || r.items.empty() || r.volumes.empty()) {
        discard(Incomplete);
        return;
    }
    if (state!=Pending) return;
    progress.enter(Progress::Comparing);
    try {
        Pacer pacer(progress,stop);
        pacer.indexCheckpoint();
        build(r,context,pacer);
    } catch (const Pacer::IndexStopped &) {discard(Incomplete);}
      catch (const std::bad_alloc &) {discard(TooLarge);}
      catch (const std::length_error &) {discard(TooLarge);}
}

void Comparison::build(const Report &r,Context context,Pacer &pacer) {
    if (prior.admin!=context.admin) return discard(ModeChanged);
    if (targeted!=r.targeted || folder!=r.folder) return discard(TargetChanged);
    if (prior.external!=context.external || snapshots!=r.includeSnapshots) return discard(OptionsChanged);
    if (mounts.size()!=r.volumes.size()) return discard(MountsChanged);
    // Device discovery order and row IDs can change between scans.
    std::map<std::pair<uint64_t,std::string_view>,Id> byMount;
    for (Id i=0;i<mounts.size();++i) {
        auto &m=mounts[i].ref;
        if (!byMount.emplace(std::pair(m.id,std::string_view(m.path)),i).second) return discard(MountsChanged);
    }
    std::vector<Id> volume;
    for (Id i=0;i<r.volumes.size();++i) {
        const auto &v=r.volumes[i];
        const auto pos=byMount.find({v.id,v.path});
        if (pos==byMount.end()) return discard(MountsChanged);
        const auto &m=mounts[pos->second];
        if (m.ref!=MountRef(v) || m.external!=v.external || m.alias!=r.perVolume[i].alias)
            return discard(MountsChanged);
        volume.push_back(pos->second);
        byMount.erase(pos);
    }
    apparent&=!r.legacySizes;
    observe(r,context,latest);
    const auto n=old.size(),m=r.items.size();
    // A key chain and two ID maps while matching. Each output row has
    // at most two metrics and one directional index per metric. Allocate
    // exact capacities after counting so vector growth cannot double this.
    const auto maps=(n+m)*sizeof(Id);
    const auto work=maps+std::max(2*n*sizeof(Id),2*(n+m)*(sizeof(Row)+sizeof(Id)));
    const auto current=r.names.capacity()+r.items.capacity()*sizeof(Entry)+sizeof(Id)*
        (r.order.capacity()+r.apparentOrder.capacity()+r.starts.capacity()+r.children.capacity()+
         r.positions.capacity()+r.apparentChildren.capacity()+r.snapshotRoots.capacity());
    if (memory()+work+current>budget) return discard(TooLarge);

    // Match raw names under already matched parents. Never materialize
    // millions of full paths. Hash collisions require exact equality.
    constexpr Id blocked=none-1;
    std::vector<Id> oldToNew(n,none),newToOld(m,none);
    auto uncertain=[&](uint16_t flags) {
        return uncertainSnapshots || (flags&(Partial|Duplicate|Condensed));
    };
    {
        std::vector<Id> heads(n,none),next(n);
        auto bucket=[n](Id mount,Id parent,std::string_view name) {
            auto hash=std::hash<std::string_view>{}(name);
            return (hash+size_t(parent)*2654435761u+mount)%n;
        };
        for (Id i=0;i<n;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto &e=old[i];
            auto &head=heads[bucket(e.volume,e.parent,names.data()+e.offset)];
            next[i]=head;
            head=i;
        }
        for (Id i=0;i<m;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto &e=r.items[i];
            const Id parent=e.parent==none?none:newToOld[e.parent];
            if (e.parent!=none && parent>=blocked) {
                newToOld[i]=parent; // inherit an absent or unobserved subtree
                continue;
            }
            const Id mount=volume[e.volume];
            const std::string_view name=r.name(i);
            Id match=none;
            for (Id j=heads[bucket(mount,parent,name)];j!=none;j=next[j]) {
                const auto &a=old[j];
                if (a.volume!=mount || a.parent!=parent || name!=names.data()+a.offset) continue;
                if (match!=none || oldToNew[j]!=none) return discard(Unavailable);
                match=j;
            }
            if (match==none) {
                // A missing component under a partial or compacted parent
                // might have been skipped. Its descendants inherit that gap.
                if (parent==none || uncertain(old[parent].flags)) newToOld[i]=blocked;
                if (parent==none) partial=true;
            } else if (((old[match].flags^e.flags)&(Directory|SnapshotRoot|InSnapshot|Root)) ||
                       ((old[match].flags|e.flags)&Duplicate)) {
                newToOld[i]=oldToNew[match]=blocked;
                if ((old[match].flags^e.flags)&(Directory|SnapshotRoot|InSnapshot|Duplicate)) partial=true;
            } else {
                newToOld[i]=match;
                oldToNew[match]=i;
            }
        }
    }
    for (Id i=0;i<n;++i) {
        if (!(i&8191)) pacer.indexCheckpoint();
        if (oldToNew[i]!=none) continue;
        if (old[i].parent==none) {oldToNew[i]=blocked;partial=true;continue;}
        const Id parent=oldToNew[old[i].parent];
        if (parent==blocked || (parent!=none && uncertain(r.items[parent].flags))) oldToNew[i]=blocked;
    }
    std::array<Id,8> counts{},positive{},negative{};
    auto add=[&](Row row,bool count) {
        const auto flags=(row.before==none?0:old[row.before].flags)|(row.now==none?0:r.items[row.now].flags);
        if (flags&Partial) partial=true;
        if (flags&Condensed) condensed=true;
        if (flags&(Root|Partial|Duplicate)) return;
        for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
            if (metric==SizeMetric::Apparent && !apparent) break;
            const unsigned k=index(flags&InSnapshot,!(flags&Directory),metric);
            auto &g=groups[k];
            const auto value=values(r,row,metric);
            if (value.now==unknownSize || value.before==unknownSize) {g.missingLengths=true;continue;}
            if (count) {
                ++counts[k];
                positive[k]+=value.now>value.before;
                negative[k]+=value.now<value.before;
                g.changed+=value.now!=value.before || row.before==none || row.now==none;
            } else g.rows.push_back(row);
        }
    };
    for (bool count:{true,false}) {
        for (Id i=0;i<m;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            if (newToOld[i]!=blocked) add({newToOld[i],i},count);
        }
        for (Id i=0;i<n;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            if (oldToNew[i]==none) add({i,none},count);
        }
        if (count) for (unsigned k=0;k<groups.size();++k) {
            groups[k].rows.reserve(counts[k]);
            groups[k].growing.reserve(positive[k]);
            groups[k].shrinking.reserve(negative[k]);
        }
    }
    // Drop the temporary maps before sorting. Largest movement first,
    // then zero-byte arrivals/departures, then unchanged rows by size.
    std::vector<Id>().swap(oldToNew);
    std::vector<Id>().swap(newToOld);
    for (unsigned k=0;k<groups.size();++k) {
        auto &g=groups[k];
        auto metric=k%2?SizeMetric::Apparent:SizeMetric::Allocated;
        unsigned comparisons=0;
        std::sort(g.rows.begin(),g.rows.end(),[&](Row a,Row b){
            if (!(++comparisons&8191)) pacer.indexCheckpoint();
            auto av=values(r,a,metric),bv=values(r,b,metric);
            if (av.magnitude()!=bv.magnitude()) return av.magnitude()>bv.magnitude();
            const bool gapA=a.before==none || a.now==none,gapB=b.before==none || b.now==none;
            if (gapA!=gapB) return gapA;
            if (av.now!=bv.now) return av.now>bv.now;
            return a.now==b.now?a.before<b.before:a.now<b.now;
        });
        for (Id i=0;i<g.changed;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto v=values(r,g.rows[i],metric);
            if (v.now>v.before) g.growing.push_back(i);
            if (v.now<v.before) g.shrinking.push_back(i);
        }
    }
    state=Ready;
}
}
