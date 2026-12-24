#include "comparison.hpp"
#include <map>

namespace lens {
Id Comparison::Group::count(Filter filter) const {
    switch (filter) {
    case Growth:return growing.size();
    case Reduction:return shrinking.size();
    case Added:return added.size();
    case Gone:return gone.size();
    case Unchanged:return (source?visible.size():rows.size())-changed;
    default:return changed;
    }
}

Comparison::Row Comparison::Group::at(Filter filter,Id pos) const {
    if (filter==Growth) pos=growing[pos];
    if (filter==Reduction) pos=shrinking[pos];
    if (filter==Added) pos=added[pos];
    if (filter==Gone) pos=gone[pos];
    if (filter==Unchanged) pos+=changed;
    return source?source->rows[visible[pos]]:rows[pos];
}

bool Comparison::includes(const Report &r,Row row,const DriveScope &scope) const {
    // A disappeared path only has an old ID. Its mount may have moved to
    // a different position in this scan's inventory.
    return scope.includes(row.now!=none?r.items[row.now].volume:currentMount[old[row.before].volume]);
}

Comparison::Group Comparison::select(const Report &r,const Group &full,const DriveScope &scope) const {
    Group view;
    view.source=&full;
    for (Id i=0;i<full.missingByMount.size();++i)
        if (full.missingByMount[i] && scope.includes(i)) {view.missingLengths=true;break;}
    size_t up=0,down=0;
    for (Id i=0;i<full.rows.size();++i) {
        const bool grows=up<full.growing.size() && full.growing[up]==i;
        const bool shrinks=down<full.shrinking.size() && full.shrinking[down]==i;
        up+=grows;
        down+=shrinks;
        if (!includes(r,full.rows[i],scope)) continue;
        if (grows) view.growing.push_back(Id(view.visible.size()));
        if (shrinks) view.shrinking.push_back(Id(view.visible.size()));
        if (full.rows[i].before==none) view.added.push_back(Id(view.visible.size()));
        if (full.rows[i].now==none) view.gone.push_back(Id(view.visible.size()));
        view.visible.push_back(i);
        view.changed+=i<full.changed;
    }
    return view;
}

Comparison::Values Comparison::values(const Report &r,Row row,SizeMetric metric) const {
    return {row.before==none?0:metric==SizeMetric::Allocated?old[row.before].bytes:old[row.before].apparent,
            row.now==none?0:r.items[row.now].size(metric)};
}

Comparison::Coverage Comparison::coverage(const DriveFilter &drives) const {
    if (!drives || state!=Ready) return {partial,condensed};
    // The old and new inventories may have different orderings. A gap on
    // either side matters only if that mount participates in this view.
    Coverage result{unattributed,false};
    for (Id i=0;i<mounts.size();++i) if (drives->includes(currentMount[i])) {
        result.partial|=mounts[i].limits.partial;
        result.condensed|=mounts[i].limits.condensed;
    }
    return result;
}

std::optional<Comparison::Values> Comparison::totals(bool history,SizeMetric metric,const DriveFilter &drives) const {
    if (state!=Ready || coverage(drives).partial || uncertainSnapshots) return {};
    const bool lengths=metric==SizeMetric::Apparent;
    if ((lengths && !apparent) || (history && !snapshots)) return {};
    Values net{earlier[history][lengths],latest[history][lengths]};
    if (drives) {
        net={};
        for (Id i=0;i<currentMount.size();++i) {
            const Id now=currentMount[i];
            if (!drives->includes(now)) continue;
            net.before=addLength(net.before,earlierByMount[i][history][lengths]);
            net.now=addLength(net.now,latestByMount[now][history][lengths]);
        }
    }
    if (net.before==unknownSize || net.now==unknownSize) return {};
    return net;
}

std::vector<std::optional<Comparison::Values>> Comparison::mountTotals(bool history,SizeMetric metric) const {
    std::vector<std::optional<Values>> result(currentMount.size());
    const bool lengths=metric==SizeMetric::Apparent;
    if (state!=Ready || unattributed || uncertainSnapshots || (lengths && !apparent) || (history && !snapshots))
        return result;
    for (Id i=0;i<currentMount.size();++i) {
        if (mounts[i].limits.partial) continue;
        const Id now=currentMount[i];
        Values v{earlierByMount[i][history][lengths],latestByMount[now][history][lengths]};
        if (v.before!=unknownSize && v.now!=unknownSize) result[now]=v;
    }
    return result;
}

Comparison::FileChanges Comparison::fileChanges(bool history,SizeMetric metric,const DriveFilter &drives) const {
    FileChanges result;
    const auto &parts=changesByMount[2*history+(metric==SizeMetric::Apparent)];
    for (Id i=0;i<parts.size();++i) {
        if (drives && !drives->includes(i)) continue;
        const auto &part=parts[i];
        result.added.files+=part.added.files;
        result.gone.files+=part.gone.files;
        result.added.bytes=addLength(result.added.bytes,part.added.bytes);
        result.gone.bytes=addLength(result.gone.bytes,part.gone.bytes);
        for (unsigned j=0;j<typeCount;++j) {
            auto &to=result.types[j];
            to.before=addLength(to.before,part.types[j].before);
            to.now=addLength(to.now,part.types[j].now);
        }
    }
    return result;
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
    bytes+=(earlierByMount.capacity()+latestByMount.capacity())*sizeof(Summary)+currentMount.capacity()*sizeof(Id);
    for (auto &m:mounts) bytes+=m.ref.path.size()+m.ref.source.size()+m.ref.root.size()+m.ref.fs.size();
    for (auto &g:groups)
        bytes+=g.rows.capacity()*sizeof(Row)+(g.growing.capacity()+g.shrinking.capacity()+
               g.added.capacity()+g.gone.capacity())*sizeof(Id)+
               g.missingByMount.capacity()/8;
    for (auto &parts:changesByMount) bytes+=parts.capacity()*sizeof(FileChanges);
    return bytes;
}

void Comparison::discard(State reason) {
    const auto previous=previousTime,current=currentTime;
    *this=Comparison{};
    state=reason;
    previousTime=previous;
    currentTime=current;
}

void Comparison::observe(const Report &r,Context context,Summary &summary,std::vector<Summary> &parts,
                         const std::vector<Id> &toOld) {
    uint64_t skipped=0;
    uncertainSnapshots|=r.snapshotInfoUnavailable;
    aliases|=r.links || r.aliases;
    // Whole-scope totals come from the scan, never from summing nested
    // folders. Compaction retains subtotals even when it drops file rows.
    parts.resize(r.perVolume.size());
    std::vector<Id> roots(parts.size());
    for (Id root:r.snapshotRoots) {
        auto i=r.items[root].volume;
        ++roots[i];
        parts[i][1][1]=addLength(parts[i][1][1],r.items[root].apparent);
    }
    for (Id i=0;i<r.perVolume.size();++i) {
        const auto &v=r.perVolume[i];
        auto &limits=mounts[toOld.empty()?i:toOld[i]].limits;
        limits.partial|=v.skipped!=0;
        limits.condensed|=v.condensed();
        skipped+=v.skipped;
        auto &part=parts[i];
        part[0]={v.liveBytes(),v.apparent};
        part[1][0]=v.snapshotBytes;
        if (roots[i]!=v.snapshotsIncluded) part[1][1]=unknownSize;
        for (int h:{0,1}) for (int m:{0,1})
            summary[h][m]=addLength(summary[h][m],part[h][m]);
    }
    unattributed|=context.unknown || r.total.skipped>skipped;
}

uint64_t Comparison::capture(const Report &r,Context context,Progress &progress,std::stop_token stop) {
    discard(First);
    if (r.stopped || r.items.empty() || r.volumes.empty()) {state=Incomplete;return 0;}
    if (r.includeSnapshots!=progress.includeSnapshots) {state=OptionsChanged;return 0;}
    const bool targetedNow=!progress.target.all();
    if (r.targeted!=targetedNow || r.folder!=progress.target.folder) {state=TargetChanged;return 0;}
    budget=progress.budget;
    const auto bytes=r.items.size()*sizeof(Previous)+r.names.size()+r.volumes.size()*(sizeof(Mount)+sizeof(Summary));
    if (bytes>budget/3) {state=TooLarge;return 0;}
    try {
        Pacer pacer(progress,stop);
        prior=context;
        targeted=r.targeted;
        folder=r.folder;
        snapshots=r.includeSnapshots;
        apparent=!r.legacySizes;
        mounts.reserve(r.volumes.size());
        for (size_t i=0;i<r.volumes.size();++i)
            mounts.push_back({MountRef(r.volumes[i]),r.volumes[i].external,r.perVolume[i].alias});
        observe(r,context,earlier,earlierByMount);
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
    currentMount.resize(mounts.size());
    for (Id i=0;i<r.volumes.size();++i) {
        const auto &v=r.volumes[i];
        const auto pos=byMount.find({v.id,v.path});
        if (pos==byMount.end()) return discard(MountsChanged);
        const auto &m=mounts[pos->second];
        if (m.ref!=MountRef(v) || m.external!=v.external || m.alias!=r.perVolume[i].alias)
            return discard(MountsChanged);
        volume.push_back(pos->second);
        currentMount[pos->second]=i;
        byMount.erase(pos);
    }
    apparent&=!r.legacySizes;
    observe(r,context,latest,latestByMount,volume);
    const auto n=old.size(),m=r.items.size();
    // A key chain and two ID maps while matching. Each output row has
    // at most two metrics and one directional index per metric. Check
    // additional new/gone indices against actual counts before allocating.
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
                if (parent==none) mounts[mount].limits.partial=true;
            } else if (((old[match].flags^e.flags)&(Directory|SnapshotRoot|InSnapshot|Root)) ||
                       ((old[match].flags|e.flags)&Duplicate)) {
                newToOld[i]=oldToNew[match]=blocked;
                if ((old[match].flags^e.flags)&(Directory|SnapshotRoot|InSnapshot|Duplicate)) mounts[mount].limits.partial=true;
            } else {
                newToOld[i]=match;
                oldToNew[match]=i;
            }
        }
    }
    for (Id i=0;i<n;++i) {
        if (!(i&8191)) pacer.indexCheckpoint();
        if (oldToNew[i]!=none) continue;
        if (old[i].parent==none) {oldToNew[i]=blocked;mounts[old[i].volume].limits.partial=true;continue;}
        const Id parent=oldToNew[old[i].parent];
        if (parent==blocked || (parent!=none && uncertain(r.items[parent].flags))) oldToNew[i]=blocked;
    }
    std::array<Id,8> counts{},positive{},negative{},added{},gone{};
    std::array<bool,2> reuseOrder{};
    std::vector<std::array<bool,2>> unchanged;
    auto add=[&](Row row,bool count) {
        const auto flags=(row.before==none?0:old[row.before].flags)|(row.now==none?0:r.items[row.now].flags);
        const Id mount=row.now!=none?r.items[row.now].volume:currentMount[old[row.before].volume];
        if (flags&Partial) mounts[volume[mount]].limits.partial=true;
        if (flags&Condensed) mounts[volume[mount]].limits.condensed=true;
        if (flags&(Root|Partial|Duplicate)) return;
        std::optional<FileType> category;
        for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
            if (metric==SizeMetric::Apparent && !apparent) break;
            const unsigned k=index(flags&InSnapshot,!(flags&Directory),metric);
            auto &g=groups[k];
            const auto value=values(r,row,metric);
            if (value.now==unknownSize || value.before==unknownSize) {
                if (!g.missingLengths) g.missingByMount.resize(mounts.size());
                g.missingLengths=true;
                g.missingByMount[mount]=true;
                continue;
            }
            const bool changed=value.now!=value.before || row.before==none || row.now==none;
            if (count) {
                ++counts[k];
                positive[k]+=value.now>value.before;
                negative[k]+=value.now<value.before;
                added[k]+=row.before==none;
                gone[k]+=row.now==none;
                g.changed+=changed;
            } else if (!changed && reuseOrder[k%2]) {
                unchanged[row.before][k%2]=true;
            } else {
                g.rows.push_back(row);
                if ((flags&Directory) || !changed) continue;
                auto &part=changesByMount[2*bool(flags&InSnapshot)+(metric==SizeMetric::Apparent)][mount];
                if (!category) category=classify(name(r,row));
                auto &type=part.types[unsigned(*category)];
                type.before=addLength(type.before,value.before);
                type.now=addLength(type.now,value.now);
                if (row.before==none) {
                    ++part.added.files;
                    part.added.bytes=addLength(part.added.bytes,value.now);
                } else if (row.now==none) {
                    ++part.gone.files;
                    part.gone.bytes=addLength(part.gone.bytes,value.before);
                }
            }
        }
    };
    for (bool count:{true,false}) {
        for (Id i=0;i<n;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            if (oldToNew[i]==none) add({i,none},count);
        }
        if (!count) {
            // Gone paths were the last users of this map. The two flags
            // per previous entry fit inside the same working budget.
            std::vector<Id>().swap(oldToNew);
            if (reuseOrder[0] || reuseOrder[1]) unchanged.resize(n);
        }
        for (Id i=0;i<m;++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            if (newToOld[i]!=blocked) add({newToOld[i],i},count);
        }
        if (!count) break;
        uint64_t needed=memory()+maps+current+changesByMount.size()*mounts.size()*sizeof(FileChanges);
        for (unsigned k=0;k<groups.size();++k)
            needed+=counts[k]*sizeof(Row)+(uint64_t(positive[k])+negative[k]+added[k]+gone[k])*sizeof(Id);
        if (needed>budget) return discard(TooLarge);
        for (auto &parts:changesByMount) parts.resize(mounts.size());
        for (unsigned k=0;k<groups.size();++k) {
            const auto &order=k%2?r.apparentOrder:r.order;
            // Keep the direct sort for small groups and unranked reports.
            if (!order.empty() && counts[k]-groups[k].changed>order.size()/16) reuseOrder[k%2]=true;
            groups[k].rows.reserve(counts[k]);
            groups[k].growing.reserve(positive[k]);
            groups[k].shrinking.reserve(negative[k]);
            groups[k].added.reserve(added[k]);
            groups[k].gone.reserve(gone[k]);
        }
    }
    partial=unattributed;
    for (const auto &mount:mounts) {
        partial|=mount.limits.partial;
        condensed|=mount.limits.condensed;
    }
    // Largest movement first, then zero-byte arrivals and departures.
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
            if (g.rows[i].before==none) g.added.push_back(i);
            if (g.rows[i].now==none) g.gone.push_back(i);
        }
    }
    // Unchanged rows follow even zero-byte gaps. The scan has already
    // sorted them by decreasing size and increasing ID for each metric.
    for (unsigned by=0;by<2;++by) {
        if (!reuseOrder[by]) continue;
        const auto metric=by?SizeMetric::Apparent:SizeMetric::Allocated;
        unsigned steps=0;
        for (Id id:by?r.apparentOrder:r.order) {
            if (!(steps++&8191)) pacer.indexCheckpoint();
            const Id before=newToOld[id];
            if (before>=blocked || !unchanged[before][by]) continue;
            const auto &e=r.items[id];
            groups[index(e.has(InSnapshot),!e.has(Directory),metric)].rows.push_back({before,id});
        }
    }
    state=Ready;
}
}
