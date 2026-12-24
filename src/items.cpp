#include "widgets.hpp"
#include "theme.hpp"
#include <QDateTime>
#include <QItemSelection>
#include <algorithm>

namespace lens {
void SizeModel::setSizeOrder(const Report *r,SizeMetric by,bool reverse) {
    sorting.cancel();
    ordered.clear();
    pending=false;
    requested={};
    report=r;
    const bool fallback=by==SizeMetric::Apparent && (!r || !r->canCompare());
    metric=fallback?SizeMetric::Allocated:by;
    ascending=!fallback && reverse;
    current={sizeColumn(metric),ascending};
}

std::span<const Id> SizeModel::rows(Id directory) const {
    return report->siblings(directory,metric);
}

RowOrder SizeModel::orderGroup(Id parent,ColumnOrder order,std::stop_token stop) const {
    const auto ids=rows(parent);
    const auto &r=*report;
    if (ids.size()<2) return {};
    auto entry=[&](Id pos)->const Entry &{return r.items[ids[pos]];};
    if (order.column==ItemModel::Name && ids.size()>=SortTask::threshold) {
        // Gather only offsets, never a copy of the names. Looking through
        // the size index and the full entry on every comparison is costly.
        std::vector<Id> offsets(ids.size());
        for (Id i=0;i<ids.size();++i) {
            if (!(i&2047)) RowOrder::checkpoint(stop);
            offsets[i]=entry(i).offset;
        }
        const auto names=r.names.data();
        return RowOrder::build(ids.size(),stop,[&](Id a,Id b) {
            return order.compare(compareNames(names+offsets[a],names+offsets[b]),0);
        },&offsets);
    }
    if (order.column==ItemModel::Name)
        return RowOrder::build(ids.size(),stop,[&](Id a,Id b) {
            return order.compare(compareNames(r.name(ids[a]),r.name(ids[b])),0);
        });
    if (order.column==ItemModel::Drive) {
        if (parent!=none || r.volumes.size()<2) return {};
        return orderLabels(ids.size(),order,stop,[&](Id pos){return entry(pos).volume;},
                           [&](Id pos){return driveMount(r.volumes[entry(pos).volume]).toStdString();});
    }
    if (!tree && order.column==ItemModel::Location) {
        if (parent!=none) return {};
        return orderLabels(ids.size(),order,stop,[&](Id pos){return entry(pos).parent;},
                           [&](Id pos){return r.path(entry(pos).parent);});
    }
    if (tree && order.column==TreeModel::Share) {
        // Siblings share one denominator. Compare exact sizes, excluding
        // snapshot roots and duplicate links whose shares display as dashes.
        const auto total=parent>=r.items.size()?
            (metric==SizeMetric::Allocated?r.perVolume[parent-r.items.size()].liveBytes():
                                           r.perVolume[parent-r.items.size()].apparent):r.items[parent].size(metric);
        if (!total || total==unknownSize) return {};
        const auto share=[&](Id pos){return entry(pos).countsInParent()?entry(pos).size(metric):unknownSize;};
        return RowOrder::build(ids.size(),stop,[&](Id a,Id b){return order.size(share(a),share(b));});
    }
    return orderLabels(ids.size(),order,stop,[&](Id pos){return entry(pos).flags;},
                       [&](Id pos){return entryType(entry(pos)).toStdString();});
}

Id SizeModel::mapRow(Id parent,std::span<const Id> siblings,Id pos,bool inverse) const {
    if (current.column>=allocatedColumn) return report->sortedRow(siblings,pos,metric,ascending);
    if (siblings.size()<2) return pos;
    auto it=ordered.find(parent);
    if (it==ordered.end()) {
        // Most directories are never opened. Only small sibling groups
        // reach this path. Large ones were prepared on the worker.
        it=ordered.emplace(parent,orderGroup(parent,current,{})).first;
    }
    return inverse?it->second.view(pos):it->second.source(pos);
}

Id SizeModel::mapMount(Id pos,bool inverse) const {
    const auto it=ordered.find(none);
    if (it==ordered.end()) return pos;
    return inverse?it->second.view(pos):it->second.source(pos);
}

void SizeModel::sortBy(int column) {
    const bool text=column<allocatedColumn && !(tree && column==TreeModel::Share);
    const auto order=(pending?requested:current).click(column,text);
    sort(column,order.ascending?Qt::AscendingOrder:Qt::DescendingOrder);
}

void SizeModel::sort(int column,Qt::SortOrder direction) {
    if (!report || column<0 || column>allocatedColumn+1) return;
    if (column==allocatedColumn+1 && !report->canCompare()) return;
    const ColumnOrder order{column,direction==Qt::AscendingOrder};
    if (order==requested) return;
    sorting.cancel();
    requested=order;
    if (column>=allocatedColumn) return install(order,{});
    const bool children=!flat() && column!=ItemModel::Drive && (tree || column!=ItemModel::Location);
    const bool background=(!tree && rows(none).size()>=SortTask::threshold) ||
                          (children && report->items.size()>=SortTask::threshold);
    pending=true;
    if (background) emit headerDataChanged(Qt::Horizontal,0,allocatedColumn+1);
    sorting.start(background,[this,order,children](std::stop_token stop){
        Groups groups;
        if (!tree) groups.emplace(none,orderGroup(none,order,stop));
        if (children) {
            const auto &starts=report->starts;
            for (Id id=0;id+1<starts.size();++id) {
                if (!(id&8191)) RowOrder::checkpoint(stop);
                if (starts[id+1]-starts[id]>=SortTask::threshold)
                    groups.emplace(id,orderGroup(id,order,stop));
            }
        }
        return groups;
    },[this,order](std::optional<Groups> groups){
        if (groups) install(order,std::move(*groups));
        else {
            pending=false;
            requested=current;
            emit headerDataChanged(Qt::Horizontal,0,allocatedColumn+1);
        }
    });
}

void SizeModel::install(ColumnOrder order,Groups groups) {
    if (tree) groups.emplace(none,orderMounts(order));
    emit layoutAboutToBeChanged({},VerticalSortHint);
    const auto old=persistentIndexList();
    current=order;
    pending=false;
    ordered=std::move(groups);
    if (order.column>=allocatedColumn)
        metric=order.column==allocatedColumn?SizeMetric::Allocated:SizeMetric::Apparent;
    ascending=order.ascending;
    QModelIndexList updated;
    updated.reserve(old.size());
    for (const auto &idx:old) updated.append(forNode(idx.internalId(),idx.column()));
    changePersistentIndexList(old,updated);
    emit layoutChanged({},VerticalSortHint);
    emit headerDataChanged(Qt::Horizontal,0,allocatedColumn+1);
}

QVariant SizeModel::heading(int column,int role,const QString &title,const QString &help) const {
    if (role==Qt::ForegroundRole && column==sortColumn()) return colors.link;
    const bool text=column<allocatedColumn && !(tree && column==TreeModel::Share);
    return sortHeading(role,title,column==sortColumn(),isAscending(),pending,help,text);
}

QVariant SizeModel::sizeHeader(int column,int role) const {
    const bool allocated=column==allocatedColumn;
    const QString title=allocated?"Allocated":"Apparent";
    if (role==Qt::TextAlignmentRole) return int(Qt::AlignRight|Qt::AlignVCenter);
    QString tip=allocated?"Disk blocks counted for this item. Shared blocks can repeat.":
                          "File length, or the sum of file lengths in a folder.";
    if (role==Qt::ToolTipRole && !allocated && report && !report->canCompare())
        return tip+(report->legacySizes?"\nUpdate the admin helper and rescan to compare sizes.":
                                        "\nNo file lengths are available for this scan.");
    return heading(column,role,title,tip+(allocated?"  Alt+1":"  Alt+2"));
}

void ItemModel::setReport(const Report *r) {
    setReport(r,r?collect(*r,{},All,-1):ItemRows{},false);
}

ItemRows ItemModel::setReport(const Report *r,ItemRows rows,bool reverse,SizeMetric by,int column) {
    beginResetModel();
    setSizeOrder(r,by,column<0 || column>=Size?reverse:false);
    auto previous=std::move(result);
    result=std::move(rows);
    endResetModel();
    if (column>=0) sort(column,reverse?Qt::AscendingOrder:Qt::DescendingOrder);
    return previous;
}

void ItemModel::filter(const QString &name,ItemFilter filter,int volume) {
    apply(report?collect(*report,name,filter,volume,{},result.driveScope):ItemRows{});
}

void ItemModel::apply(ItemRows rows) {
    setReport(report,std::move(rows),isAscending(),metric,chosenColumn());
}

ItemTotals ItemModel::selectedTotals(const QItemSelection &selection) const {
    if (!report || selection.isEmpty()) return {};
    // Iterate row ranges, avoiding a QModelIndex for every cell on Ctrl+A.
    std::vector<Id> ids;
    for (const auto &range:selection) {
        if (!range.isValid() || range.left()!=0) continue;
        const auto parent=range.parent();
        const Id directory=parent.isValid()?Id(parent.internalId()):none;
        const auto siblings=rows(directory);
        if (size_t(range.bottom())>=siblings.size()) continue;
        if (range.top()==0 && size_t(range.height())==siblings.size()) {
            if (selection.size()==1) {
                if (!parent.isValid() && result.flat) return result.totals;
                return ItemTotals::measure(*report,siblings);
            }
            ids.insert(ids.end(),siblings.begin(),siblings.end());
        } else {
            for (int row=range.top();row<=range.bottom();++row)
                ids.push_back(siblings[mapRow(directory,siblings,row)]);
        }
    }
    return ItemTotals::measure(*report,ids);
}

namespace {
QString measurement(const ItemTotals &t,bool apparent,std::optional<SizeFormat> format) {
    const auto value=apparent?t.apparent:t.allocated;
    const auto missing=apparent?t.missingLengths:t.missingBlocks;
    if (value==unknownSize || (missing && missing==t.independent()))
        return format?QStringLiteral("—"):QStringLiteral("Unavailable");
    const auto prefix=missing || t.partial?(format?"≥ ":"At least "):"";
    return prefix+(format?amount(value,*format):number(value)+" bytes");
}
}

QString ItemTotals::summary(SizeFormat format,bool selection,bool compact) const {
    const auto title=selection?number(count())+" selected":QStringLiteral("Results");
    if (duplicates && !independent()) return title+"  ·  Already counted";
    const auto allocatedSize=measurement(*this,false,format);
    const auto apparentSize=measurement(*this,true,format);
    if (compact) return title+"   "+allocatedSize+" alloc.  ·  "+apparentSize+" app.";
    return title+"   "+allocatedSize+" allocated  ·  "+apparentSize+" apparent";
}

QString ItemTotals::breakdown() const {
    QStringList parts;
    if (files) parts<<number(files)+(files==1?" file":" files");
    if (folders) parts<<number(folders)+(folders==1?" folder":" folders");
    return parts.join("  ·  ");
}

QString ItemTotals::details(bool selection) const {
    QStringList lines;
    if (selection) lines<<breakdown();
    else lines<<"Totals for the current results";
    lines<<"Allocated  ·  "+measurement(*this,false,{})<<"Apparent  ·  "+measurement(*this,true,{});
    if (folders) lines<<"A folder includes its contents, even when filtered or collapsed.";
    if (covered) lines<<number(covered)+(covered==1?" row is":" rows are")+" already included in a counted folder.";
    if (duplicates) lines<<number(duplicates)+(duplicates==1?" duplicate path adds":" duplicate paths add")+" no extra bytes.";
    if (snapshots) lines<<"Snapshots are measured separately from live folders.";
    if (partial || missingBlocks || missingLengths)
        lines<<"≥ marks a lower bound. A dash means the size is unavailable.";
    lines<<"Shared blocks can repeat. These totals do not predict space freed.";
    return lines.join('\n');
}

QModelIndex ItemModel::forNode(Id id,int column) const {
    if (!report || column<0 || column>=Columns || id>=report->items.size() || report->items[id].has(Root)) return {};
    if (result.volume>=0 && int(report->items[id].volume)!=result.volume) return {};
    if (result.driveScope && !result.driveScope->contains(*report,id)) return {};
    if (!result.inResult.empty() && !result.inResult[id]) return {};
    const auto directory=visibleParent(id);
    const auto siblings=rows(directory);
    const auto it=std::lower_bound(siblings.begin(),siblings.end(),id,
        [this](Id a,Id b){return report->largerFirst(a,b,metric);});
    if (it==siblings.end() || *it!=id) return {};
    return createIndex(mapRow(directory,siblings,it-siblings.begin(),true),column,quintptr(id));
}

std::span<const Id> ItemModel::rows(Id directory) const {
    const bool apparent=metric==SizeMetric::Apparent;
    if (directory==none) return apparent?result.apparentRoots:result.roots;
    if (result.flat) return {};
    if (result.kind!=Directories) return report->siblings(directory,metric);
    // Both sibling indexes group children by the same parent ID.
    const auto &dirs=apparent?result.apparentDirectories:result.directories;
    auto before=[this](Id id,Id parent){return report->parentNode(id)<parent;};
    auto begin=std::lower_bound(dirs.begin(),dirs.end(),directory,before);
    return {begin,std::lower_bound(begin,dirs.end(),directory+1,before)};
}

Id ItemModel::visibleParent(Id id) const {
    const Id parent=report->items[id].parent;
    if (result.flat || report->items[parent].has(Root)) return none;
    if (!result.inResult.empty() && !result.inResult[parent]) return none;
    return parent;
}

int ItemModel::rowCount(const QModelIndex &parent) const {
    if (!report || parent.column()>0) return 0;
    return rows(parent.isValid()?Id(parent.internalId()):none).size();
}

QModelIndex ItemModel::index(int row,int column,const QModelIndex &parent) const {
    if (!report || row<0 || column<0 || column>=Columns || parent.column()>0) return {};
    const Id directory=parent.isValid()?Id(parent.internalId()):none;
    auto siblings=rows(directory);
    if (row>=int(siblings.size())) return {};
    return createIndex(row,column,quintptr(siblings[mapRow(directory,siblings,row)]));
}

QModelIndex ItemModel::parent(const QModelIndex &child) const {
    if (!report || !child.isValid()) return {};
    return forNode(visibleParent(child.internalId()));
}

QVariant ItemModel::headerData(int section,Qt::Orientation orientation,int role) const {
    static const char *labels[]={"Name","Drive / mount","Location","Type"};
    if (orientation!=Qt::Horizontal || section<0 || section>=Columns) return {};
    if (section>=Size) return sizeHeader(section,role);
    return heading(section,role,labels[section]);
}
QVariant ItemModel::data(const QModelIndex &idx,int role) const {
    if (!idx.isValid()) return {};
    const Id id=idx.internalId();
    const auto &e=report->items[id];
    const auto &mount=report->volumes[e.volume];
    const bool folder=e.has(Directory);
    const auto accent=folder?colors.folder:colors.link;
    if (role==Qt::DisplayRole) {
        switch(idx.column()) {
        case Name:return display(report->name(id));
        case Drive:return driveMount(mount);
        case Location:return display(report->path(e.parent));
        case Type:return entryType(e);
        case Size:return e.missingBlocks()?QStringLiteral("—"):amount(e.bytes,format);
        case Apparent:return e.apparent==unknownSize?QStringLiteral("—"):amount(e.apparent,format);
        }
    }
    if (role==Qt::DecorationRole && idx.column()==0) {
        static const auto dir=icon(Symbol::Folder,&Palette::folder), file=icon(Symbol::File,&Palette::link);
        return folder?dir:file;
    }
    if (role==Qt::TextAlignmentRole && idx.column()>=Size) return int(Qt::AlignVCenter|Qt::AlignRight);
    if (role==Qt::ForegroundRole) {
        if (idx.column()==Drive) return driveColor(mount);
        if (idx.column()==Type && (e.has(InSnapshot) || e.has(ContainsSnapshots))) return colors.snapshot;
        return idx.column()==Name?colors.ink:idx.column()==sortColumn()?accent:colors.muted;
    }
    if (role==Qt::ToolTipRole) {
        auto tip=display(report->path(id))+"\n"+mountInfo(mount)+"\n"+entrySizeNote(e);
        if (e.modified!=unknownModified) {
            const auto date=QDateTime::fromSecsSinceEpoch(e.modified);
            if (date.isValid()) tip+="\nModified  ·  "+date.toString("yyyy-MM-dd HH:mm:ss");
        }
        if (folder && !rows(id).empty()) tip+="\nDouble-click to expand or collapse.";
        return tip;
    }
    return {};
}

}
