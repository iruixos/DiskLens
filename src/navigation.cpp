#include "navigation.hpp"
#include <QScrollBar>
#include <QTreeView>
#include <unordered_map>

namespace lens {
namespace {
bool sameMount(const Volume &a,const Volume &b) {
    return a.id==b.id && a.path==b.path && a.root==b.root && a.source==b.source && a.fs==b.fs;
}

template<class Model>
void restoreView(const Navigation::View &state,QTreeView *view,const Model &model) {
    for (const auto &b:state.expanded) {
        auto index=model.forNode(b.id);
        if (index.isValid() && model.hasChildren(index)) view->expand(index);
    }
    QModelIndex selected;
    if (state.selected) selected=model.forNode(state.selected->id,state.column);
    if (selected.isValid()) view->setCurrentIndex(selected);
    QModelIndex top;
    if (state.top) top=model.forNode(state.top->id);
    if (top.isValid()) view->scrollTo(top,QAbstractItemView::PositionAtTop);
    else if (selected.isValid()) view->scrollTo(selected);
    else view->scrollToTop();
    view->horizontalScrollBar()->setValue(state.horizontal);
}
}

QModelIndex singleSelection(QTreeView *view) {
    const auto ranges=view->selectionModel()->selection();
    if (ranges.size()!=1 || ranges.front().height()!=1) return {};
    const auto current=view->currentIndex();
    return ranges.front().contains(current)?current:QModelIndex(ranges.front().topLeft());
}

void Navigation::remember(const Report &r,QTreeView *tree,const QSet<Id> &branches,
                          QTreeView *items,const QSet<Id> &folders,bool sameReport,Id mapParent,Id mapItem) {
    saved=true;
    auto bookmark=[&](Id id)->std::optional<Bookmark> {
        if (sameReport) return Bookmark{{},{},false,false,id};
        if (id<r.items.size()) {
            const auto &entry=r.items[id];
            return Bookmark{r.volumes[entry.volume],r.path(id),false,entry.has(Directory)};
        }
        const auto i=id-r.items.size();
        if (i>=r.volumes.size()) return {};
        return Bookmark{r.volumes[i],{},true,true};
    };
    auto capture=[&](View &state,QTreeView *view,const QSet<Id> &expanded) {
        for (Id id:expanded)
            if (auto b=bookmark(id)) state.expanded.push_back(std::move(*b));
        const auto selected=singleSelection(view);
        if (selected.isValid()) {
            state.selected=bookmark(selected.internalId());
            state.column=selected.column();
        }
        auto first=view->indexAt({2,2});
        if (first.isValid()) state.top=bookmark(first.internalId());
        state.horizontal=view->horizontalScrollBar()->value();
    };
    capture(drives,tree,branches);
    capture(all,items,folders);
    // A single mount opens directly on its contents. Follow that automatic
    // starting level if a rescan adds or removes a drive. A folder the user
    // entered, or an exact return from Admin mode, keeps its original path.
    const auto visible=driveScope?driveScope->mounts.size():r.volumes.size();
    const auto first=driveScope?driveScope->mounts.front():0;
    mapOverview=!sameReport && (visible==1?mapParent==r.items.size()+first:mapParent==none);
    if (mapParent!=none && !mapOverview) mapFolder=bookmark(mapParent);
    if (mapItem!=none) mapSelection=bookmark(mapItem);
}

void Navigation::resolve(const Report &r,std::stop_token stop) {
    for (size_t i=0;mount && i<r.volumes.size();++i)
        if (sameMount(*mount,r.volumes[i])) volume=int(i);
    // A stopped scan may have a small, complete index of partial results.
    // Use its default view rather than applying an interrupted search.
    if (stop.stop_requested()) *this={};
    if (driveScope) driveScope=driveScope->restored(r);
    if (driveScope && volume>=0 && !driveScope->includes(volume)) volume=-1;
    if (!r.includeSnapshots) {
        if (filter.category.history) filter.category={};
        filter.advanced.source=AdvancedFilters::Both;
    }
    if (!r.datedEntries) filter.advanced.modified=AdvancedFilters::Any;
    if (!r.canCompare() && filter.advanced.sizeMetric==SizeMetric::Apparent) {
        filter.advanced.lower={};
        filter.advanced.upper={};
        filter.advanced.sizeMetric=SizeMetric::Allocated;
    }
    rows=ItemModel::collect(r,query,filter,volume,r.stopped?std::stop_token{}:stop,driveScope);
    if (!saved || stop.stop_requested()) return;

    // Compare raw names before reconstructing paths. Row numbers, ordering
    // and the set of retained entries can all change between reports.
    std::unordered_multimap<std::string_view,Bookmark*> names;
    auto queue=[&](Bookmark &b) {
        if (b.root) {
            for (size_t i=0;i<r.volumes.size();++i)
                if (sameMount(b.mount,r.volumes[i])) b.id=Id(r.items.size()+i);
        } else names.emplace(std::string_view(b.path).substr(b.path.rfind('/')+1),&b);
    };
    if (mapFolder) queue(*mapFolder);
    if (mapSelection) queue(*mapSelection);
    for (auto view:{&drives,&all}) {
        for (auto &b:view->expanded) queue(b);
        if (view->selected) queue(*view->selected);
        if (view->top) queue(*view->top);
    }
    for (Id id=0;id<r.items.size() && !names.empty();++id) {
        if ((id&511)==0 && stop.stop_requested()) return;
        const auto &e=r.items[id];
        if (e.has(Root)) continue;
        auto [it,end]=names.equal_range(r.name(id));
        if (it==end) continue;
        const auto path=r.path(id);
        while (it!=end) {
            auto &b=*it->second;
            if (b.folder==e.has(Directory) && path==b.path && sameMount(b.mount,r.volumes[e.volume])) {
                b.id=id;
                it=names.erase(it);
            } else ++it;
        }
    }
}

void Navigation::restore(QTreeView *tree,QTreeView *items) const {
    restoreView(drives,tree,*static_cast<TreeModel*>(tree->model()));
    restoreItems(items);
}
void Navigation::restoreItems(QTreeView *items) const {
    restoreView(all,items,*static_cast<ItemModel*>(items->model()));
}
}
