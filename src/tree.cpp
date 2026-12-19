#include "widgets.hpp"
#include "theme.hpp"
#include <QApplication>
#include <QFont>
#include <algorithm>

namespace lens {
void TreeModel::setReport(const Report *r,SizeMetric by,bool reverse,DriveFilter scope,int column) {
    beginResetModel();
    setSizeOrder(r,by,column<0 || column>=Size?reverse:false);
    driveScope=std::move(scope);
    endResetModel();
    if (column>=0) sort(column,reverse?Qt::AscendingOrder:Qt::DescendingOrder);
}

RowOrder TreeModel::orderMounts(ColumnOrder order) const {
    const Id count=rowCount();
    if (order.column==Share || count<2) return {};
    auto mount=[&](Id pos){return driveScope?driveScope->mounts[pos]:pos;};
    if (order.column>=Size) {
        auto value=[&](Id pos) {
            const Id id=mount(pos);
            if (id>=report->volumes.size()) return unknownSize;
            const auto &v=report->perVolume[id];
            if (!v.hasUsage(report->stopped && report->lastMount==id)) return unknownSize;
            return order.column==Size?v.liveBytes():v.apparent;
        };
        return RowOrder::build(count,{},[&](Id a,Id b){return order.size(value(a),value(b));});
    }
    std::vector<std::string> labels;
    for (Id pos=0;pos<count;++pos) {
        const auto idx=createIndex(pos,order.column,quintptr(report->items.size()+mount(pos)));
        labels.push_back(data(idx,Qt::DisplayRole).toString().toStdString());
    }
    return RowOrder::build(count,{},[&](Id a,Id b){return order.compare(compareNames(labels[a],labels[b]),0);});
}

int TreeModel::rowCount(const QModelIndex &parent) const {
    if (!report) return 0;
    if (!parent.isValid()) return driveScope?int(driveScope->mounts.size()):int(report->volumes.size()+report->excluded.size());
    const auto node=parent.internalId();
    if (parent.column()!=0 || node+1>=report->starts.size()) return 0;
    return report->starts[node+1]-report->starts[node];
}

QModelIndex TreeModel::index(int row,int column,const QModelIndex &parent) const {
    if (!report || row<0 || column<0 || column>=Columns || row>=rowCount(parent)) return {};
    quintptr node;
    if (parent.isValid()) {
        const auto siblings=report->siblings(parent.internalId(),metric);
        node=siblings[mapRow(parent.internalId(),siblings,row)];
    } else {
        const auto pos=mapMount(row);
        node=report->items.size()+(driveScope?driveScope->mounts[pos]:pos);
    }
    return createIndex(row,column,node);
}

QModelIndex TreeModel::forNode(Id node,int column) const {
    if (!report || node==none || column<0 || column>=Columns) return {};
    if (driveScope && !driveScope->contains(*report,node)) return {};
    if (node>=report->items.size() || report->items[node].has(Root)) {
        auto mount=node>=report->items.size()?Id(node-report->items.size()):report->items[node].volume;
        const Id pos=driveScope?Id(driveScope->position[mount]):mount;
        return pos<Id(rowCount())?index(mapMount(pos,true),column):QModelIndex{};
    }
    const auto parent=report->parentNode(node);
    const auto siblings=report->siblings(parent,metric);
    const auto row=metric==SizeMetric::Allocated?report->positions[node]-report->starts[parent]:
        std::lower_bound(siblings.begin(),siblings.end(),node,[this](Id a,Id b){
            return report->largerFirst(a,b,metric);
        })-siblings.begin();
    return createIndex(mapRow(parent,siblings,row,true),column,quintptr(node));
}

QModelIndex TreeModel::parent(const QModelIndex &child) const {
    if (!child.isValid() || !report || child.internalId()>=report->items.size()) return {};
    return forNode(report->parentNode(child.internalId()));
}

QVariant TreeModel::headerData(int section,Qt::Orientation orientation,int role) const {
    static const char *labels[]={"Mount point / name","Drive / mount","Type / status","% of parent"};
    if (orientation!=Qt::Horizontal || section<0 || section>=Columns) return {};
    if (section>=Size) return sizeHeader(section,role);
    QString help;
    if (section==Share)
        help=metric==SizeMetric::Allocated?"Share of the parent's allocated size":"Share of the parent's apparent size";
    return heading(section,role,labels[section],help);
}

QVariant TreeModel::data(const QModelIndex &idx,int role) const {
    if (!idx.isValid() || !report) return {};
    const auto node=idx.internalId();
    const bool root=node>=report->items.size();
    const Entry *e=root?nullptr:&report->items[node];
    const size_t vol=root?node-report->items.size():e->volume;
    const bool excluded=vol>=report->volumes.size();
    const auto *omitted=excluded?&report->excluded[vol-report->volumes.size()]:nullptr;
    const auto &m=excluded?omitted->mount:report->volumes[vol];
    const bool dir=root || e->has(Directory);
    if (role==Qt::ForegroundRole) {
        if (excluded) return colors.muted;
        if (idx.column()==Drive) return driveColor(m);
        if (!root && idx.column()==Type && (e->has(InSnapshot) || e->has(ContainsSnapshots))) return colors.snapshot;
        if (idx.column()==sortColumn() || idx.column()==Share) return root?driveColor(m):dir?colors.folder:colors.link;
        if (idx.column()==Type || idx.column()>=Size) return colors.muted;
        return colors.ink;
    }
    if (role==Qt::FontRole && root) {
        auto font=QApplication::font();
        font.setWeight(QFont::DemiBold);
        return font;
    }
    if (role==Qt::TextAlignmentRole && idx.column()>=Size) return int(Qt::AlignRight|Qt::AlignVCenter);
    if (role==Qt::DecorationRole && idx.column()==Name) {
        static const QIcon disk=icon(Symbol::Disk,&Palette::drive),usb=icon(Symbol::Disk,&Palette::snapshot),
            off=icon(Symbol::Disk,&Palette::muted),folder=icon(Symbol::Folder,&Palette::folder),file=icon(Symbol::File,&Palette::link);
        if (root) return excluded?off:m.external?usb:disk;
        return dir?folder:file;
    }
    if (role==Qt::ToolTipRole) {
        if (excluded) return display(m.path)+"  ·  "+formatName(m)+"  ·  "+display(omitted->reason);
        if (root) {
            const auto &v=report->perVolume[vol];
            auto tip=mountInfo(m);
            if (v.hasUsage(report->stopped && report->lastMount==vol)) {
                tip+="\nAllocated  ·  "+number(v.liveBytes())+" bytes including shared blocks";
                if (!report->legacySizes && !report->totalsOnly() && v.apparent!=unknownSize)
                    tip+="\nApparent  ·  "+number(v.apparent)+" bytes in files";
            }
            if (v.condensed()) tip+="\nSize includes entries counted without individual rows.";
            if (v.snapshotsIncluded) tip+="\nMount size excludes nested snapshots.";
            return tip;
        }
        return display(report->path(node))+"\n"+mountInfo(m)+"\n"+entrySizeNote(*e);
    }
    if (idx.column()==Share && (role==Qt::DisplayRole || role==Qt::UserRole)) {
        if (root || !e->countsInParent()) return role==Qt::DisplayRole?QVariant("—"):QVariant{};
        const auto &parent=report->items[e->parent];
        const auto &v=report->perVolume[vol];
        const auto total=parent.has(Root)?(metric==SizeMetric::Apparent?v.apparent:v.liveBytes()):parent.size(metric);
        const auto value=e->size(metric);
        if (!total || value==unknownSize || total==unknownSize)
            return role==Qt::DisplayRole?QVariant("—"):QVariant{};
        const double fraction=double(value)/total;
        if (role==Qt::UserRole) return fraction;
        if (value==total) return "100%";
        if (!value) return "0%";
        if (fraction<.001) return "<0.1%";
        if (fraction>.999) return ">99.9%";
        return QString::number(fraction*100,'f',1)+"%";
    }
    if (role!=Qt::DisplayRole) return {};
    switch (idx.column()) {
    case Name:
        if (root) return display(excluded?m.path:report->scanRoot(vol));
        // If only the user's home was accessible, preserve the missing path
        // components between the mount and the first entries we could read.
        if (report->items[e->parent].has(Root) && report->scanRoot(vol)!=report->name(e->parent))
            return display(report->path(node).substr(m.path=="/"?1:m.path.size()+1));
        return display(report->name(node));
    case Drive:
        if (root && !m.label.empty()) return driveName(m)+"  ·  "+display(m.label);
        return root?driveName(m):driveMount(m);
    case Type:
        if (excluded) return display(omitted->reason)+"  ·  "+formatName(m);
        if (root) {
            const auto &info=report->perVolume[vol];
            if (!info.visited) return "Not scanned";
            if (info.alias) return "Already counted";
            if (report->totalsOnly()) return "Totals only  ·  "+formatName(m);
            if (info.skipped || (vol==report->lastMount && report->stopped))
                return "Partial  ·  "+formatName(m);
            if (info.condensed()) return "Condensed  ·  "+formatName(m);
            return (m.external?"External  ·  ":"Internal  ·  ")+formatName(m);
        }
        return entryType(*e);
    case Apparent: {
        if (excluded || report->legacySizes || report->totalsOnly()) return "—";
        if (root && !report->perVolume[vol].hasUsage(report->stopped && report->lastMount==vol)) return "—";
        const auto value=root?report->perVolume[vol].apparent:e->apparent;
        return value==unknownSize?QStringLiteral("—"):amount(value,format);
    }
    case Size:
        if (!root) return e->missingBlocks()?QStringLiteral("—"):amount(e->bytes,format);
        if (excluded || !report->perVolume[vol].hasUsage(report->stopped && report->lastMount==vol)) return "—";
        return amount(report->perVolume[vol].liveBytes(),format);
    }
    return {};
}
}
