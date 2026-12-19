#include "widgets.hpp"
#include "theme.hpp"
#include <QDateTime>
#include <algorithm>

namespace lens {
void SizeModel::setSizeOrder(const Report *r,SizeMetric by,bool reverse) {
    report=r;
    const bool fallback=by==SizeMetric::Apparent && (!r || !r->canCompare());
    metric=fallback?SizeMetric::Allocated:by;
    ascending=!fallback && reverse;
}

void SizeModel::sortBy(int column) {
    sort(column,column==sortColumn() && !ascending?Qt::AscendingOrder:Qt::DescendingOrder);
}

void SizeModel::sort(int column,Qt::SortOrder order) {
    if (!report || column<allocatedColumn || column>allocatedColumn+1) return;
    const auto by=column==allocatedColumn?SizeMetric::Allocated:SizeMetric::Apparent;
    if (by==SizeMetric::Apparent && !report->canCompare()) return;
    if (by==metric && ascending==(order==Qt::AscendingOrder)) return;
    emit layoutAboutToBeChanged({},VerticalSortHint);
    const auto old=persistentIndexList();
    metric=by;
    ascending=order==Qt::AscendingOrder;
    QModelIndexList updated;
    updated.reserve(old.size());
    for (const auto &idx:old) updated.append(forNode(idx.internalId(),idx.column()));
    changePersistentIndexList(old,updated);
    emit layoutChanged({},VerticalSortHint);
    emit headerDataChanged(Qt::Horizontal,allocatedColumn,allocatedColumn+1);
}

QVariant SizeModel::sizeHeader(int column,int role) const {
    const bool allocated=column==allocatedColumn,active=column==sortColumn();
    const QString title=allocated?"Allocated":"Apparent";
    if (role==Qt::DisplayRole) return active?title+(ascending?" ↑":" ↓"):title;
    if (role==Qt::TextAlignmentRole) return int(Qt::AlignRight|Qt::AlignVCenter);
    if (role==Qt::AccessibleTextRole)
        return active?title+(ascending?", smallest first":", largest first"):title;
    if (role!=Qt::ToolTipRole) return {};
    QString tip=allocated?"Disk blocks counted for this item. Shared blocks can repeat.":
                          "File length, or the sum of file lengths in a folder.";
    if (!allocated && report && !report->canCompare())
        return tip+(report->legacySizes?"\nUpdate the admin helper and rescan to compare sizes.":
                                        "\nNo file lengths are available for this scan.");
    return tip+(active?"\nClick to reverse the order.":"\nClick to sort largest first.")+
           (allocated?"  Alt+1":"  Alt+2");
}

void ItemModel::setReport(const Report *r) {
    setReport(r,r?collect(*r,{},All,-1):ItemRows{},false);
}

ItemRows ItemModel::setReport(const Report *r,ItemRows rows,bool reverse,SizeMetric by) {
    beginResetModel();
    auto previous=std::move(result);
    setSizeOrder(r,by,reverse);
    result=std::move(rows);
    endResetModel();
    return previous;
}

void ItemModel::filter(const QString &name,ItemFilter filter,int volume) {
    apply(report?collect(*report,name,filter,volume,{},result.driveScope):ItemRows{});
}

void ItemModel::apply(ItemRows rows) {
    setReport(report,std::move(rows),ascending,metric);
}

QModelIndex ItemModel::forNode(Id id,int column) const {
    if (!report || column<0 || column>=Columns || id>=report->items.size() || report->items[id].has(Root)) return {};
    if (result.volume>=0 && int(report->items[id].volume)!=result.volume) return {};
    if (result.driveScope && !result.driveScope->contains(*report,id)) return {};
    if (!result.inResult.empty() && !result.inResult[id]) return {};
    const auto siblings=rows(visibleParent(id));
    const auto it=std::lower_bound(siblings.begin(),siblings.end(),id,
        [this](Id a,Id b){return report->largerFirst(a,b,metric);});
    if (it==siblings.end() || *it!=id) return {};
    return createIndex(report->sortedRow(siblings,it-siblings.begin(),metric,ascending),column,quintptr(id));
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
    auto siblings=rows(parent.isValid()?Id(parent.internalId()):none);
    if (row>=int(siblings.size())) return {};
    return createIndex(row,column,quintptr(siblings[report->sortedRow(siblings,row,metric,ascending)]));
}

QModelIndex ItemModel::parent(const QModelIndex &child) const {
    if (!report || !child.isValid()) return {};
    return forNode(visibleParent(child.internalId()));
}

QVariant ItemModel::headerData(int section,Qt::Orientation orientation,int role) const {
    static const char *labels[]={"Name","Drive / mount","Location","Type"};
    if (orientation!=Qt::Horizontal || section<0 || section>=Columns) return {};
    if (section>=Size) return sizeHeader(section,role);
    if (role==Qt::DisplayRole) return labels[section];
    return {};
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
