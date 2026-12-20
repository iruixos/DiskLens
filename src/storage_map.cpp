#include "storage_map.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QAbstractListModel>
#include <QBoxLayout>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <algorithm>
#include <cmath>

namespace lens {
uint64_t MapLevel::size(Id id) const {
    if (id==none) return remainder;
    if (id<report->items.size()) return report->items[id].bytes;
    return report->perVolume[id-report->items.size()].liveBytes();
}
bool MapLevel::hasSize(Id id) const {
    if (id==none) return true;
    if (id<report->items.size()) return !report->items[id].missingBlocks();
    const auto i=id-report->items.size();
    return report->perVolume[i].hasUsage(report->stopped && report->lastMount==i);
}
bool MapLevel::branch(Id id) const {
    return id!=none && (id>=report->items.size() || report->items[id].has(Directory));
}
Id MapLevel::up(Id id) const {
    if (id==none || id>=report->items.size() || report->items[id].has(SnapshotRoot)) return none;
    return report->parentNode(id);
}

void MapLevel::load(const Report *next,bool snapshots,Id folder) {
    report=next;
    history=snapshots;
    parent=folder;
    measured=false;
    total=remainder=0;
    rows.clear();
    if (!report || report->totalsOnly()) {
        std::vector<Id>().swap(rows);
        parent=none;
        return;
    }
    const auto &r=*report;
    if (parent!=none && (parent>=r.items.size()+r.volumes.size() ||
        (driveScope && !driveScope->contains(r,parent)) || !branch(parent) ||
        (parent>=r.items.size()?history:r.items[parent].has(InSnapshot)!=history))) parent=none;
    if (parent==none && !history) {
        for (Id i=0;i<r.volumes.size();++i) {
            if (driveScope && !driveScope->includes(i)) continue;
            const auto &mount=r.perVolume[i];
            if (!mount.visited || mount.alias) continue;
            rows.push_back(Id(r.items.size()+i));
            measured|=hasSize(rows.back());
            total+=mount.liveBytes();
        }
        std::stable_sort(rows.begin(),rows.end(),[this](Id a,Id b){return size(a)>size(b);});
        return;
    }
    uint64_t listed=0;
    if (parent==none) {
        for (Id i=0;i<r.perVolume.size();++i) {
            if (driveScope && !driveScope->includes(i)) continue;
            const auto &mount=r.perVolume[i];
            total+=mount.snapshotBytes;
            measured|=mount.snapshotsIncluded || mount.snapshotBytes;
        }
        for (Id id:r.snapshotRoots) {
            if (driveScope && !driveScope->contains(r,id)) continue;
            rows.push_back(id);
            listed+=size(id);
        }
    } else {
        measured=hasSize(parent);
        total=size(parent);
        // Each immediate child already includes all its own descendants.
        // Snapshot roots have their own accounting tree, even inside a snapshot.
        if (parent+1<r.starts.size()) {
            for (Id pos=r.starts[parent];pos<r.starts[parent+1];++pos) {
                const Id id=r.children[pos];
                const auto &entry=r.items[id];
                if (!entry.countsInParent() || entry.has(InSnapshot)!=history) continue;
                rows.push_back(id);
                listed+=entry.bytes;
            }
        }
    }
    // Compaction retains a parent's full allocation, including absent rows.
    // Directory blocks can also be nonzero with a complete list of children.
    if (total>listed) {
        remainder=total-listed;
        rows.insert(std::lower_bound(rows.begin(),rows.end(),remainder,
            [this](Id id,uint64_t bytes){return size(id)>bytes;}),none);
    }
}

QString MapLevel::name(Id id) const {
    const auto &r=*report;
    if (id==none) {
        if (parent==none) return "Unlisted snapshots";
        if (parent>=r.items.size()) return "Unlisted contents";
        return r.items[parent].has(Condensed)?"Unlisted + directory blocks":"Directory blocks";
    }
    if (id>=r.items.size()) return display(r.scanRoot(id-r.items.size()));
    const auto &entry=r.items[id];
    if (entry.has(SnapshotRoot)) return display(r.path(id));
    if (r.items[entry.parent].has(Root) && r.scanRoot(entry.volume)!=r.name(entry.parent)) {
        const auto &base=r.volumes[entry.volume].path;
        return display(r.path(id).substr(base=="/"?1:base.size()+1));
    }
    return display(r.name(id));
}
QString MapLevel::path(Id id) const {
    if (id==none || id>=report->items.size()) return name(id);
    return display(report->path(id));
}

namespace {
QString share(uint64_t bytes,uint64_t total) {
    if (!total) return "—";
    if (bytes==total) return "100%";
    if (!bytes) return "0%";
    const double value=100.*bytes/total;
    if (value<0.1) return "<0.1%";
    if (value>99.9) return ">99.9%";
    return QString::number(value,'f',1)+"%";
}

QColor color(const MapLevel &level,Id id) {
    if (id==none) return colors.muted;
    if (id>=level.report->items.size()) return driveColor(level.report->volumes[id-level.report->items.size()]);
    if (level.report->items[id].has(SnapshotRoot)) return colors.snapshot;
    if (!level.branch(id)) return colors.link;
    return colors.folder;
}

Symbol symbol(const MapLevel &level,Id id) {
    if (id==none) return Symbol::Layers;
    if (id>=level.report->items.size()) return Symbol::Disk;
    return level.branch(id)?Symbol::Folder:Symbol::File;
}

QFont face(QFont font,int size,QFont::Weight weight=QFont::Normal) {
    font.setPixelSize(size);
    font.setWeight(weight);
    return font;
}

QString detail(const MapLevel &level,Id id,SizeFormat format) {
    if (!level.hasSize(id)) return "Size unavailable";
    const auto bytes=level.size(id);
    QString text=amount(bytes,format)+"  ·  "+number(bytes)+" bytes";
    if (level.total) text+="  ·  "+share(bytes,level.total);
    if (id!=none && id<level.report->items.size() && level.report->items[id].has(Partial))
        text+="  ·  Partial";
    return text;
}

QLabel *caption(const char *name) {
    auto label=new QLabel;
    label->setObjectName(name);
    label->setTextFormat(Qt::PlainText);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    return label;
}

QPushButton *action(const QString &label,const char *name,Symbol mark,Tint ink) {
    auto button=new QPushButton(icon(mark,ink),label);
    button->setObjectName(name);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}
}

class StorageMap::Model final : public QAbstractListModel {
    const StorageMap &view;
public:
    explicit Model(StorageMap *map):QAbstractListModel(map),view(*map) {}
    int rowCount(const QModelIndex &parent={}) const override {
        return parent.isValid()?0:int(view.level.rows.size());
    }
    QVariant data(const QModelIndex &index,int role) const override {
        if (!index.isValid() || index.row()>=rowCount()) return {};
        const auto &level=view.level;
        const auto id=level.rows[index.row()];
        if (role==Qt::UserRole) return id;
        if (role==Qt::UserRole+1) return level.hasSize(id)?QVariant(qulonglong(level.size(id))):QVariant();
        if (role==Qt::DisplayRole) return level.name(id);
        if (role==Qt::ToolTipRole || role==Qt::AccessibleTextRole)
            return level.path(id)+"\n"+detail(level,id,view.format);
        return {};
    }
    void replace(StorageMap &map,const Report *report,bool history,Id id) {
        beginResetModel();
        map.level.load(report,history,id);
        endResetModel();
    }
};

class StorageMap::Delegate final : public QStyledItemDelegate {
    const StorageMap &view;
public:
    explicit Delegate(StorageMap *map):QStyledItemDelegate(map),view(*map) {}
    QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override {return {80,49};}
    void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override {
        const auto &level=view.level;
        auto id=level.rows[index.row()];
        const auto accent=color(level,id);
        const bool selected=opt.state&QStyle::State_Selected;
        const auto area=opt.rect;
        p->save();
        p->setClipRect(area);
        p->fillRect(area,selected?colors.selection:
            (opt.state&QStyle::State_MouseOver || view.hovered==index.row())?colors.raised:colors.panel);
        if (selected || view.hovered==index.row()) {
            const auto stripe=selected && theme::current()==Theme::Skyline?colors.accent:accent;
            p->fillRect(area.left(),area.top()+4,3,area.height()-8,stripe);
        }
        paintSymbol(*p,symbol(level,id),accent,area.left()+11,area.top()+7,16);
        auto text=area.adjusted(34,4,-11,-4);
        p->setFont(face(opt.font,13,QFont::DemiBold));
        p->setPen(colors.ink);
        p->drawText(text,Qt::AlignTop|Qt::AlignLeft,p->fontMetrics().elidedText(level.name(id),Qt::ElideMiddle,
                    text.width()-(level.branch(id)?18:0)));
        if (level.branch(id)) paintSymbol(*p,Symbol::Chevron,colors.secondary,text.right()-13,text.top()+3,14);
        p->setFont(face(opt.font,12));
        p->setPen(accent);
        if (level.hasSize(id)) {
            p->drawText(text,Qt::AlignBottom|Qt::AlignLeft,amount(level.size(id),view.format));
            p->setPen(colors.secondary);
            p->drawText(text,Qt::AlignBottom|Qt::AlignRight,share(level.size(id),level.total));
        } else p->drawText(text,Qt::AlignBottom|Qt::AlignLeft,"Size unavailable");
        p->setPen(QPen(colors.line,theme::developer()?axi::hairline:1));
        p->drawLine(area.bottomLeft(),area.bottomRight());
        if (opt.state&QStyle::State_HasFocus) {
            p->setPen(colors.gold);
            p->drawRect(area.adjusted(0,0,-1,-1));
        }
        p->restore();
    }
};

// Paint a bounded set of rectangles, independent of the number of index
// entries. Small consecutive rows form a zoomable group with their exact sum.
// The side list always exposes every row, including zero-byte files.
class StorageMap::Canvas final : public QWidget {
    struct Range {
        int first,end;
        uint64_t bytes;
        bool contains(int row) const {return row>=first && row<end;}
        bool group() const {return end>first+1;}
    };
    struct Tile {Range range; QRectF rect; size_t tone=0;};
    StorageMap &view;
    std::vector<Tile> tiles;
    std::vector<Range> ranges;
    int hover=-1;
    QPixmap background;
    Theme cachedTheme=Theme::Count;
    QColor cachedAccent;
    SizeFormat cachedFormat;
    QFont cachedFont;
    QPointF cachedOrigin;

    // Recursively split along the longer side, near the halfway point by
    // weight. Each child partitions its parent's area without overlap.
    void layoutTiles(int first,int end,QRectF rect,uint64_t bytes) {
        if (end-first==1) {tiles[first].rect=rect;return;}
        int split=first+1;
        uint64_t sum=tiles[first].range.bytes;
        while (split<end-1 && sum<bytes/2) {
            const auto next=tiles[split].range.bytes;
            if (next>bytes-2*sum) break;
            sum+=next;
            ++split;
        }
        auto a=rect,b=rect;
        if (rect.width()>=rect.height()) {
            a.setWidth(rect.width()*(double(sum)/bytes));
            b.setLeft(a.right());
        } else {
            a.setHeight(rect.height()*(double(sum)/bytes));
            b.setTop(a.bottom());
        }
        layoutTiles(first,split,a,sum);
        layoutTiles(split,end,b,bytes-sum);
    }
    void arrange() {
        background={};
        if (!tiles.empty()) layoutTiles(0,int(tiles.size()),QRectF(rect()),ranges.back().bytes);
        // The visible tiles are bounded by grouping. Compare their shared
        // edges once per layout, so moving the pointer never recolours a map.
        for (size_t i=0;i<tiles.size();++i) {
            auto &tile=tiles[i];
            std::array<qreal,Palette::mapToneCount> shared{};
            const auto near=tile.rect.adjusted(-.5,-.5,.5,.5);
            for (size_t j=0;j<i;++j) {
                const auto edge=near.intersected(tiles[j].rect);
                shared[tiles[j].tone]+=qMax(edge.width(),edge.height());
            }
            // Cycle through the palette, preferring an unused colour. If
            // all are taken, repeat the one with the shortest shared edge.
            tile.tone=i%shared.size();
            for (size_t step=1;step<shared.size() && shared[tile.tone]>0;++step) {
                const auto next=(i+step)%shared.size();
                if (shared[next]<shared[tile.tone]) tile.tone=next;
            }
        }
        update();
    }
    void build() {
        hover=view.hovered=-1;
        tiles.clear();
        const auto &level=view.level;
        const Range frame=ranges.back();
        // Keep the paint cost bounded for folders containing millions of files.
        const uint64_t limit=frame.end-frame.first>120?qMax<uint64_t>(1,frame.bytes/96):0;
        for (int i=frame.first;i<frame.end;++i) {
            const auto bytes=level.size(level.rows[i]);
            if (!bytes) break;
            if (!tiles.empty() && bytes<=limit && tiles.back().range.bytes<=limit-bytes) {
                auto &last=tiles.back().range;
                last.end=i+1;
                last.bytes+=bytes;
            } else tiles.push_back({{i,i+1,bytes},{}});
        }
        arrange();
        view.breadcrumbs();
        view.updateDetails();
    }
    int hit(QPointF at) const {
        for (int i=0;i<int(tiles.size());++i) if (tiles[i].rect.contains(at)) return i;
        return -1;
    }
    void preselect(int tile) {
        if (hover==tile) return;
        hover=tile;
        const auto *range=tile>=0?&tiles[tile].range:nullptr;
        view.hovered=range && !range->group()?range->first:-1;
        setCursor(range?Qt::PointingHandCursor:Qt::ArrowCursor);
        view.updateDetails();
        view.list->viewport()->update();
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {preselect(hit(e->position()));}
    void leaveEvent(QEvent *) override {preselect(-1);}
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button()!=Qt::LeftButton) return;
        const int index=hit(e->position());
        if (index<0) return;
        const auto range=tiles[index].range;
        view.select(range.first);
        if (range.group()) {
            ranges.push_back(range);
            build();
        } else if (view.level.branch(view.level.rows[range.first])) {
            view.activate(range.first);
        }
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        if (e->reason()==QContextMenuEvent::Keyboard) {
            view.context(view.currentRow(),mapToGlobal(rect().center()));
            return;
        }
        const int index=hit(e->pos());
        if (index<0 || tiles[index].range.group()) return;
        view.context(tiles[index].range.first,e->globalPos());
    }
    void keyPressEvent(QKeyEvent *e) override {
        preselect(-1);
        const int row=view.currentRow();
        switch (e->key()) {
        case Qt::Key_Left: case Qt::Key_Up: view.select(qMax(0,row-1));return;
        case Qt::Key_Right: case Qt::Key_Down: view.select(row+1);return;
        case Qt::Key_Home: view.select(0);return;
        case Qt::Key_End: view.select(view.model->rowCount()-1);return;
        case Qt::Key_Space: case Qt::Key_Enter: case Qt::Key_Return: view.activate(row);return;
        default: QWidget::keyPressEvent(e);
        }
    }
    void resizeEvent(QResizeEvent *) override {arrange();}
    void hideEvent(QHideEvent *) override {background={};}
    void focusInEvent(QFocusEvent *) override {update();}
    void focusOutEvent(QFocusEvent *) override {update();}
    // Preview only direct children within a folder's tile. Limit the lookup
    // even if an exceptionally wide folder begins with many excluded links.
    void preview(QPainter &p,Id node,QRectF area,QColor text,QColor detail) const {
        const auto &level=view.level;
        const bool skyline=theme::current()==Theme::Skyline;
        const bool developer=theme::developer();
        // "Other" is drawn on the parent tile. Only the child bands
        // have their own dark background and therefore need light ink.
        const auto remainderInk=detail;
        if (developer) {
            text=colors.ink;
            detail=colors.secondary;
        }
        const auto &r=*level.report;
        if (node+1>=r.starts.size() || area.width()<70 || area.height()<24) return;
        const auto total=level.size(node);
        if (!total) return;
        const Id first=r.starts[node],end=r.starts[node+1];
        const int limit=qBound(2,int(area.height()/22),7);
        int n=0;
        double y=area.top();
        for (Id pos=first;pos<end && pos-first<48 && n<limit;++pos) {
            const auto child=r.children[pos];
            const auto &e=r.items[child];
            if (!e.countsInParent() || e.has(InSnapshot)!=level.history) continue;
            const auto h=area.height()*(double(e.bytes)/total);
            if (h<3) break;
            auto band=QRectF(area.left(),y,area.width(),h-2);
            y+=h;
            p.setPen(Qt::NoPen);
            auto shade=skyline?colors.panel:colors.page;
            if (developer) shade=n%2?colors.panel:colors.page;
            else shade.setAlpha(skyline?(n%2?20:48):(n%2?56:91));
            ++n;
            p.setBrush(shade);
            p.drawRoundedRect(band,theme::radius(4),theme::radius(4));
            if (h<21) continue;
            p.setFont(face(font(),12,QFont::Medium));
            auto label=band.adjusted(8,0,-8,0);
            if (area.width()>=128) {
                paintSymbol(p,symbol(level,child),skyline || developer?text:color(level,child),int(label.left()),int(label.center().y())-7,14);
                label.setLeft(label.left()+19);
            }
            p.setPen(text);
            const auto size=amount(e.bytes,view.format);
            const int needed=p.fontMetrics().horizontalAdvance(size)+12;
            if (label.width()>needed+96) {
                p.setPen(detail);
                p.drawText(label,Qt::AlignVCenter|Qt::AlignRight,size);
                label.setRight(label.right()-needed);
                p.setPen(text);
            }
            p.drawText(label,Qt::AlignVCenter|Qt::AlignLeft,
                       p.fontMetrics().elidedText(level.name(child),Qt::ElideMiddle,int(label.width())));
        }
        if (n && area.bottom()-y>23) {
            p.setFont(face(font(),12));
            p.setPen(remainderInk);
            p.drawText(QRectF(area.left(),y,area.width(),area.bottom()-y),Qt::AlignCenter,"Other");
        }
    }
    void paintTile(QPainter &p,int index,bool active) const {
        const auto &tile=tiles[index];
        const auto cell=tile.rect.adjusted(1.5,1.5,-1.5,-1.5);
        if (cell.width()<1 || cell.height()<1) return;
        const auto &level=view.level;
        const auto range=tile.range;
        const auto id=level.rows[range.first];
        const bool group=range.group();
        const bool folder=level.branch(id);
        const bool developer=theme::developer();
        const auto base=developer && active?colors.accent:colors.mapTiles[tile.tone];
        const bool skyline=theme::current()==Theme::Skyline;
        const auto label=developer?(active?axi::outline:axi::tileText(base)):
                         skyline?theme::skyline::tileText(colors,base):colors.ink;
        const auto ink=skyline || developer?label:group?colors.snapshot:color(level,id);
        const auto detail=skyline || developer?label:theme::mix(ink,colors.ink,.44);
        p.save();
        p.setClipRect(cell);
        QLinearGradient fill(cell.topLeft(),cell.bottomRight());
        QColor border;
        if (developer) {
            border=active && hasFocus()?colors.ink:axi::outline;
        } else if (skyline) {
            // One sharp face parallel to the header, even on narrow tiles.
            // Keep most of the tile at the exact swatch colour.
            const QPointF normal(.8660254,.5);
            fill.setFinalStop(cell.topLeft()+normal*QPointF::dotProduct(cell.bottomRight()-cell.topLeft(),normal));
            fill.setColorAt(.71,base);
            fill.setColorAt(.714,theme::mix(base,label==colors.ink?colors.panel:colors.ink,.10));
            border=active?colors.ink:base;
        } else {
            fill.setColorAt(0,base);
            fill.setColorAt(1,theme::mix(base,colors.page,active?.1:.35));
            border=theme::current()==Theme::Contrast?ink:theme::mix(base,ink,.51);
            if (active) border=theme::mix(ink,colors.ink,.45);
        }
        if (!skyline && !developer && active && hasFocus()) border=colors.gold;
        const auto stroke=developer?axi::hairline:active?(skyline?4.:2.25):1.;
        p.setPen(QPen(border,stroke));
        p.setBrush(developer?QBrush(base):QBrush(fill));
        auto radius=theme::radius(qMin(8.,qMin(cell.width(),cell.height())/4));
        const auto inset=stroke/2;
        p.drawRoundedRect(cell.adjusted(inset,inset,-inset,-inset),radius,radius);
        if (developer && active && qMin(cell.width(),cell.height())>12) {
            // A second edge keeps the selection visible even when the
            // user's exact highlight is itself one of the map neutrals.
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(axi::outline,axi::hairline));
            p.drawRect(cell.adjusted(5,5,-5,-5));
        } else if (skyline && active && qMin(cell.width(),cell.height())>9) {
            // The light inset remains visible even on a navy tile. Dashes
            // distinguish keyboard focus without relying on a third colour.
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(colors.panel,1.5,hasFocus()?Qt::DashLine:Qt::SolidLine));
            p.drawRoundedRect(cell.adjusted(2.5,2.5,-2.5,-2.5),radius,radius);
        }
        if (cell.width()>=22 && cell.width()<66 && cell.height()>82) {
            p.translate(cell.left(),cell.bottom());
            p.rotate(-90);
            p.setFont(face(font(),12,QFont::DemiBold));
            p.setPen(label);
            auto title=group?number(range.end-range.first)+" items":level.name(id);
            p.drawText(QRectF(6,0,cell.height()-12,cell.width()),Qt::AlignCenter,
                       p.fontMetrics().elidedText(title,Qt::ElideMiddle,int(cell.height())-12));
        } else if (cell.width()>38 && cell.height()>22) {
            const bool large=cell.width()>=165 && cell.height()>=86;
            const int pad=large?12:7;
            auto text=cell.adjusted(pad,pad,-pad,-pad);
            const int h=large?21:17;
            const auto title=group?number(range.end-range.first)+" items":level.name(id);
            if (cell.width()>95 && cell.height()>44) {
                const int side=large?19:15;
                paintSymbol(p,group?Symbol::Layers:symbol(level,id),ink,int(text.left()),int(text.top())+1,side);
                text.setLeft(text.left()+side+6);
            }
            if (large && (folder || group))
                paintSymbol(p,Symbol::Chevron,ink,int(text.right())-14,int(text.top())+3,16);
            p.setPen(label);
            p.setFont(face(font(),large?16:13,QFont::DemiBold));
            p.drawText(QRectF(text.left(),text.top(),text.width(),h),Qt::AlignVCenter,
                p.fontMetrics().elidedText(title,Qt::ElideMiddle,qMax(0,int(text.width())-(large && (folder||group)?18:0))));
            if (!group && folder && cell.height()>=106)
                preview(p,id,cell.adjusted(7,pad+h+7,-7,-pad-24),label,detail);
            if (text.height()>=h+18) {
                if (skyline || developer) p.setPen(label);
                p.setFont(face(font(),large?14:12,QFont::Medium));
                const QString size=amount(range.bytes,view.format);
                const QString fraction=share(range.bytes,level.total);
                const auto box=QRectF(cell.left()+pad,text.bottom()-(large?20:17),cell.width()-pad*2,large?20:17);
                if (p.fontMetrics().horizontalAdvance(size)<=box.width())
                    p.drawText(box,Qt::AlignVCenter|Qt::AlignLeft,size);
                if (p.fontMetrics().horizontalAdvance(size+"    "+fraction)<box.width()) {
                    p.setPen(detail);
                    p.drawText(box,Qt::AlignVCenter|Qt::AlignRight,fraction);
                }
            }
        }
        p.restore();
    }
    // Reuse the unselected tiles and their labels across hover frames. Match
    // the native pixel grid even when the canvas starts between pixels.
    bool drawBackground(QPainter &p) {
        const auto dpr=devicePixelRatioF();
        const auto start=p.deviceTransform().map(QPointF{});
        const QPointF origin=(start-QPointF(start.toPoint()))/dpr;
        const auto pixels=size()*dpr+QSize(1,1);
        // Bound the extra surface to 32 MiB at 32 bits per pixel. A single
        // tile or a larger canvas can draw directly without a second copy.
        if (tiles.size()==1 || qint64(pixels.width())*pixels.height()>8*1024*1024) {
            background={};
            return false;
        }
        if (background.isNull() || cachedTheme!=theme::current() || cachedAccent!=colors.accent ||
            cachedFormat!=view.format || cachedFont!=font() || cachedOrigin!=origin ||
            background.size()!=pixels || background.devicePixelRatio()!=dpr) {
            background=QPixmap(pixels);
            if (background.isNull()) return false;
            background.setDevicePixelRatio(dpr);
            background.fill(colors.page);
            QPainter base(&background);
            base.translate(origin);
            base.setFont(font());
            base.setRenderHint(QPainter::Antialiasing);
            for (int i=0;i<int(tiles.size());++i) paintTile(base,i,false);
            cachedTheme=theme::current();
            cachedAccent=colors.accent;
            cachedFormat=view.format;
            cachedFont=font();
            cachedOrigin=origin;
        }
        p.drawPixmap(-origin,background);
        return true;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (tiles.empty()) {
            p.setPen(colors.border);
            p.setBrush(colors.panel);
            p.drawRoundedRect(rect().adjusted(1,1,-1,-1),theme::radius(12),theme::radius(12));
            p.setPen(colors.secondary);
            const auto r=view.level.report;
            auto msg=!r?QString("Start a scan to explore storage."):r->totalsOnly()?QString("Stopped · Only totals are available."):
                !view.level.measured?QString("No size measurements available. See Scan details."):
                view.model->rowCount()?QString("No allocated blocks. Entries are listed on the right."):
                QString("No entries to map here.");
            p.drawText(rect(),Qt::AlignCenter|Qt::TextWordWrap,msg);
            return;
        }
        int active=hover;
        if (active<0) {
            const auto row=view.currentRow();
            for (int i=0;i<int(tiles.size());++i)
                if (tiles[i].range.contains(row)) {active=i;break;}
        }
        if (!drawBackground(p)) {
            for (int i=0;i<int(tiles.size());++i) paintTile(p,i,i==active);
            return;
        }
        if (active>=0) {
            p.setRenderHint(QPainter::Antialiasing,false);
            p.fillRect(tiles[active].rect,colors.page);
            p.setRenderHint(QPainter::Antialiasing);
            paintTile(p,active,true);
        }
    }
public:
    explicit Canvas(StorageMap *map):view(*map) {
        setObjectName("mapCanvas");
        setAccessibleName("Storage map");
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setMinimumHeight(70);
    }
    void reset() {
        ranges={{0,int(view.level.rows.size()),view.level.total}};
        build();
    }
    bool zoomed() const {return ranges.size()>1;}
    void follow(int row) {
        if (zoomed() && !ranges.back().contains(row)) reset();
        preselect(-1);
        update();
    }
    void unzoom() {ranges.pop_back();build();}
    QString groupNote() const {
        if (hover<0 || !tiles[hover].range.group()) return {};
        const auto &group=tiles[hover].range;
        return number(group.end-group.first)+" smaller items  ·  "+number(group.bytes)+" bytes  ·  Click to zoom in";
    }
};

StorageMap::StorageMap() {
    setObjectName("storageMap");
    auto page=new QVBoxLayout(this);
    page->setContentsMargins(0,0,0,0);
    page->setSpacing(8);
    auto bar=new QHBoxLayout;
    bar->setSpacing(10);
    back=action({},"mapBack",Symbol::Back,&Palette::link);
    back->setAccessibleName("Up one level");
    back->setToolTip("Up one level (Backspace)");
    bar->addWidget(back);
    trail=caption("mapBreadcrumbs");
    trail->setTextFormat(Qt::RichText);
    trail->setTextInteractionFlags(Qt::LinksAccessibleByKeyboard|Qt::LinksAccessibleByMouse);
    trail->setOpenExternalLinks(false);
    bar->addWidget(trail,1);
    summary=caption("mapTotal");
    summary->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Preferred);
    bar->addWidget(summary);
    scope=new QTabBar;
    scope->setObjectName("mapScope");
    scope->setAccessibleName("Storage map scope");
    scope->setExpanding(false);
    scope->setDrawBase(false);
    scope->setUsesScrollButtons(false);
    scope->setCursor(Qt::PointingHandCursor);
    scope->addTab("Live");
    scope->addTab("Snapshots");
    bar->addWidget(scope);
    page->addLayout(bar);

    auto main=new QHBoxLayout;
    main->setSpacing(10);
    canvas=new Canvas(this);
    main->addWidget(canvas,1);
    auto side=new QFrame;
    side->setObjectName("mapSide");
    side->setMinimumWidth(218);
    side->setMaximumWidth(318);
    auto contents=new QVBoxLayout(side);
    contents->setContentsMargins(1,7,1,6);
    contents->setSpacing(6);
    count=caption("mapCount");
    count->setContentsMargins(10,0,8,0);
    contents->addWidget(count);
    list=new QListView;
    list->setObjectName("mapList");
    list->setAccessibleName("Map entries, including small and empty files");
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setUniformItemSizes(true);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setMouseTracking(true);
    list->installEventFilter(this);
    canvas->installEventFilter(this);
    list->setFrameShape(QFrame::NoFrame);
    list->setModel(model=new Model(this));
    list->setItemDelegate(new Delegate(this));
    contents->addWidget(list,1);
    main->addWidget(side);
    page->addLayout(main,1);

    auto footer=new QHBoxLayout;
    auto meta=new QVBoxLayout;
    meta->setSpacing(2);
    pathLabel=caption("mapPath");
    info=caption("mapDetails");
    meta->addWidget(pathLabel);
    meta->addWidget(info);
    footer->addLayout(meta,1);
    showTree=action("Show in tree","mapTree",Symbol::Layers,&Palette::drive);
    openLocation=action("Open location","mapOpen",Symbol::Folder,&Palette::folder);
    footer->addWidget(showTree);
    footer->addWidget(openLocation);
    page->addLayout(footer);
    hint=caption("mapNote");
    page->addWidget(hint);

    connect(scope,&QTabBar::currentChanged,this,[this](int index){
        const auto current=deferred?deferred:level.report;
        if (!current) return;
        const Position previous{parentId(),currentId()};
        const auto next=otherScope.value_or(Position{none,none});
        setReport(current,format,otherScope.has_value(),index==1,next.folder,next.selection,level.driveScope);
        otherScope=previous;
    });
    connect(back,&QPushButton::clicked,this,&StorageMap::goBack);
    connect(trail,&QLabel::linkActivated,this,[this](const QString &target){
        bool ok=false;
        const Id node=target.toUInt(&ok);
        if (ok && level.report) load(level.history,node);
    });
    for (auto key:{QKeySequence(Qt::Key_Backspace),QKeySequence(Qt::ALT|Qt::Key_Left)}) {
        auto up=new QShortcut(key,this);
        up->setContext(Qt::WidgetWithChildrenShortcut);
        connect(up,&QShortcut::activated,this,&StorageMap::goBack);
    }
    connect(showTree,&QPushButton::clicked,this,[this]{if (showInTree && currentId()!=none) showInTree(currentId());});
    connect(openLocation,&QPushButton::clicked,this,[this]{if (open && currentId()!=none) open(currentId());});
    connect(list->selectionModel(),&QItemSelectionModel::currentChanged,this,[this](const QModelIndex &i){
        canvas->follow(i.row());
        updateDetails();
    });
    connect(list,&QListView::activated,this,[this](const QModelIndex &i){activate(i.row());});
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list,&QListView::customContextMenuRequested,this,[this](QPoint point){
        const auto index=list->indexAt(point);
        if (index.isValid()) context(index.row(),list->viewport()->mapToGlobal(point));
    });
}

int StorageMap::currentRow() const {return list->currentIndex().row();}
Id StorageMap::currentId() const {
    if (deferred) return deferredSelection;
    int row=currentRow();
    return row>=0 && row<model->rowCount()?level.rows[row]:none;
}
void StorageMap::select(int row) {
    if (row<0 || row>=model->rowCount()) return;
    const auto index=model->index(row);
    list->setCurrentIndex(index);
    list->scrollTo(index);
}
void StorageMap::activate(int row) {
    if (row<0 || row>=model->rowCount()) return;
    const auto id=level.rows[row];
    if (level.branch(id)) load(level.history,id);
    else if (id!=none && showInTree) showInTree(id);
}
void StorageMap::context(int row,QPoint global) {
    if (row<0 || row>=model->rowCount() || level.rows[row]==none) return;
    select(row);
    if (menu) menu(level.rows[row],global);
}
void StorageMap::goBack() {
    if (canvas->zoomed()) canvas->unzoom();
    else if (level.parent!=none) load(level.history,level.up(level.parent),level.parent);
}

bool StorageMap::eventFilter(QObject *object,QEvent *event) {
    if (event->type()==QEvent::KeyPress && (object==canvas || object==list)) {
        auto *key=static_cast<QKeyEvent*>(event);
        if (key->key()==Qt::Key_Backspace ||
            (key->key()==Qt::Key_Left && key->modifiers().testFlag(Qt::AltModifier))) {
            goBack();
            return true;
        }
        if (key->key()==Qt::Key_Menu ||
            (key->key()==Qt::Key_F10 && key->modifiers().testFlag(Qt::ShiftModifier))) {
            auto rect=list->visualRect(list->currentIndex());
            context(currentRow(),list->viewport()->mapToGlobal(rect.center()));
            return true;
        }
    }
    return QWidget::eventFilter(object,event);
}

void StorageMap::setReport(const Report *report,SizeFormat sizes,bool restore,bool history,Id root,Id selected,
                           DriveFilter drives) {
    if (!report || report!=(deferred?deferred:level.report) || drives!=level.driveScope) otherScope.reset();
    level.driveScope=report?drives:nullptr;
    if (drives && report) {
        if (root!=none && !drives->contains(*report,root)) {
            root=selected=none;
            restore=false;
        }
        if (!drives->contains(*report,selected)) selected=none;
    }
    format=sizes;
    const bool hasSnapshots=report && (drives?drives->snapshots:std::any_of(report->perVolume.begin(),report->perVolume.end(),
        [](const MountTotals &m){return m.snapshotsIncluded>0 || m.snapshotBytes>0;}));
    if (history && !hasSnapshots) {
        // A rescan without snapshots cannot reuse a snapshot selection.
        history=false;
        root=selected=none;
        restore=false;
    }
    {
        QSignalBlocker block(scope);
        scope->setTabEnabled(1,hasSnapshots);
        scope->setCurrentIndex(history?1:0);
        scope->setTabToolTip(1,hasSnapshots?"Show separate snapshot trees. Shared blocks can repeat.":
            "No snapshot entries in this report. Include snapshots on the next scan to look for them.");
    }
    // A single filesystem would otherwise fill the whole map with one tile.
    if (report && !restore && !history && (drives?drives->mounts.size():report->volumes.size())==1) {
        const auto i=drives?drives->mounts.front():0;
        if (report->perVolume[i].visited && !report->perVolume[i].alias) root=Id(report->items.size()+i);
    }
    // Don't allocate a second list of a large folder's IDs for users who
    // never open the map. Always detach the previous model immediately.
    deferred=isVisible()?nullptr:report;
    deferredFolder=deferred?root:none;
    deferredSelection=deferred?selected:none;
    {
        QSignalBlocker block(list->selectionModel());
        model->replace(*this,deferred?nullptr:report,history,root);
    }
    canvas->reset();
    auto it=selected==none?level.rows.end():std::find(level.rows.begin(),level.rows.end(),selected);
    select(it==level.rows.end()?0:int(it-level.rows.begin()));
    updateDetails();
}
void StorageMap::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (deferred) setReport(deferred,format,true,level.history,deferredFolder,deferredSelection,level.driveScope);
}
void StorageMap::load(bool history,Id parent,Id selected) {
    setReport(level.report,format,true,history,parent,selected,level.driveScope);
}
void StorageMap::setFormat(SizeFormat sizes) {
    if (format==sizes) return;
    format=sizes;
    list->viewport()->update();
    canvas->update();
    breadcrumbs();
    updateDetails();
}

void StorageMap::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    // Rich text caches the link colour when it parses the breadcrumb.
    if (event->type()==QEvent::StyleChange && level.report) breadcrumbs();
}

void StorageMap::breadcrumbs() {
    const auto r=level.report;
    back->setEnabled(level.parent!=none || canvas->zoomed());
    if (!r) {
        for (auto label:{trail,summary,count,hint}) {
            label->clear();label->setToolTip({});label->setAccessibleName({});
        }
        return;
    }
    const bool unavailable=!r->totalsOnly() && !r->volumes.empty() && !level.measured;
    summary->setText(level.measured?amount(level.total,format)+(level.history?"  referenced":"  allocated"):
                     unavailable?QString("Size unavailable"):QString());
    summary->setToolTip(level.measured?number(level.total)+" bytes in this level":QString());
    count->setText("Contents  ·  "+number(level.rows.size()));
    const QString root=level.history?"Snapshots":level.driveScope?"Visible mounts":"All mounts";
    auto link=[](Id id,QString name){
        return "<a href=\""+QString::number(id)+"\" style=\"color:"+colors.link.name()+"\">"+
               name.toHtmlEscaped()+"</a>";
    };
    auto fm=trail->fontMetrics();
    const auto folder=level.parent;
    const QString title=folder==none?root:level.name(folder);
    const QString full=folder==none?root:level.path(folder);
    const QString suffix=canvas->zoomed()?"  ›  Group":QString();
    QStringList parts;
    int space=trail->width()-fm.horizontalAdvance(suffix)-10;
    if (folder!=none) space-=fm.horizontalAdvance(root+"  ›  ");
    const int titleWidth=qMin(fm.horizontalAdvance(title),qMax(56,space/2));
    for (auto node=level.up(folder);node!=none;node=level.up(node)) {
        auto part=level.name(node);
        int needed=fm.horizontalAdvance(part+"  ›  ");
        if (space-needed<titleWidth) {
            const int dots=fm.horizontalAdvance("…  ›  ");
            if (space>=titleWidth+dots) {
                parts.prepend(link(node,"…"));
                space-=dots;
            }
            break;
        }
        space-=needed;
        // Build the visible suffix in parent order. No raw path becomes a link URL.
        parts.prepend(link(node,part));
    }
    auto last=fm.elidedText(title,Qt::ElideMiddle,qMax(24,space));
    if (folder!=none) parts.prepend(link(none,root));
    parts.append(canvas->zoomed()?link(folder,last):last.toHtmlEscaped());
    trail->setText(parts.join("  ›  ")+suffix);
    trail->setAccessibleName(full);
    trail->setToolTip(full);
    QStringList notes;
    if (r->totalsOnly()) notes<<"Stopped · Totals only";
    else {
        if (r->snapshotInfoUnavailable) notes<<"Snapshots uncertain";
        if (r->stopped || (level.driveScope?level.driveScope->summary.counts.skipped:r->total.skipped)) notes<<"Partial results";
        if (level.driveScope?level.driveScope->condensed:r->condensed()) notes<<"Condensed list";
        notes<<(level.history?"Snapshot references can share blocks.":"Shared blocks can repeat.");
        notes<<"Select a folder to zoom in. Backspace goes up.";
    }
    hint->setText(notes.join("  ·  "));
    theme::tone(hint,(level.driveScope?level.driveScope->partial:r->partialTarget())?"warning":"");
    hint->setToolTip(hint->text());
}

void StorageMap::updateDetails() {
    const auto row=hovered<0?currentRow():hovered;
    const bool ok=level.report && row>=0 && row<model->rowCount();
    const auto id=ok?level.rows[row]:none;
    const auto group=canvas->groupNote();
    auto path=group.isEmpty()?(ok?level.path(id):QString()):group;
    auto note=group.isEmpty() && ok?detail(level,id,format):QString();
    if (ok && id==none && group.isEmpty()) note+="  ·  Included in the total";
    pathLabel->setText(pathLabel->fontMetrics().elidedText(path,Qt::ElideMiddle,pathLabel->width()));
    pathLabel->setToolTip(path);
    pathLabel->setAccessibleName(path);
    info->setText(note);
    info->setToolTip(note);
    canvas->setAccessibleDescription(path.isEmpty()?QString():path+"  "+note);
    showTree->setEnabled(currentId()!=none);
    openLocation->setEnabled(currentId()!=none);
}
void StorageMap::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    breadcrumbs();
    updateDetails();
}
}
