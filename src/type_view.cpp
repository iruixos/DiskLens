#include "type_view.hpp"
#include "column_table.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QContextMenuEvent>
#include <QDateTime>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lens {
namespace {
struct Category {const char *label,*examples;};
constexpr Category categories[]={
    {"Video",            ".mkv, .mp4, .webm"},
    {"Games",            ".pak, .vpk, .bundle"},
    {"AI models",        ".gguf, .safetensors, .onnx"},
    {"Archives",         ".zip, .7z, .tar.zst"},
    {"Virtual machines", ".qcow2, .vmdk, .vdi"},
    {"Disk images",      ".iso, .img, .img.xz"},
    {"Documents",        ".pdf, .odt, .docx"},
    {"Pictures",         ".jpg, .png, .webp"},
    {"Audio",            ".mp3, .flac, .wav"},
    {"Source code",      ".cpp, .py, .js"},
    {"Packages",         ".pkg.tar.zst, .deb, .AppImage"},
    {"Unclassified",     "Unknown, missing or ambiguous extensions, including .dat and .bin"}
};
static_assert(std::size(categories)==typeCount);
// The Skyline chart can use much brighter colours than the text inside it.
QColor chartFill(unsigned row) {
    if (theme::developer()) return colors.accent;
    if (theme::current()!=Theme::Skyline) return colors.categories[row];
    using namespace theme::skyline;
    static const QColor fills[]={
        "#0054e7","#940306",cyan,yellow,"#ff7100",blue,navy,green,red,"#008176","#c2e100","#3b4758"
    };
    static_assert(std::size(fills)==typeCount);
    return fills[row];
}
QColor colour(FileType type) {return chartFill(unsigned(type));}

QPen chartEdge(QColor fill) {
    if (theme::developer()) return QPen(axi::outline,axi::hairline);
    if (theme::current()!=Theme::Skyline) return Qt::NoPen;
    return QPen(theme::mix(fill,colors.ink,.55),1);
}

constexpr const char *ageNames[]={"Last 7 days","8–30 days","31–180 days","181–365 days",
                                  "Over 365 days","Future dates","Unknown date"};
static_assert(std::size(ageNames)==ageCount);
QString ageName(AgeBand band) {return QString::fromUtf8(ageNames[unsigned(band)]);}
QColor ageColour(unsigned row) {
    if (row==unsigned(AgeBand::Future)) return colors.warning;
    if (row==unsigned(AgeBand::Unknown)) return colors.muted;
    return chartFill(row);
}
QString measured(const AgeTotal &t,SizeFormat format) {
    if (t.bytes==unknownSize || (t.files && t.missing==t.files)) return "—";
    return (t.missing?"≥ ":"")+amount(t.bytes,format);
}

QString share(uint64_t bytes,uint64_t total) {
    if (!total) return "—";
    if (!bytes) return "0%";
    if (bytes==total) return "100%";
    const double percent=100.*bytes/total;
    if (percent<.1) return "<0.1%";
    if (percent>99.9) return ">99.9%";
    return QString::number(percent,'f',1)+"%";
}

QString fileCount(uint64_t n) {return number(n)+(n==1?" file":" files");}

QIcon swatch(QColor ink) {
    if (theme::developer()) {
        QIcon icon;
        for (auto mode:{QIcon::Normal,QIcon::Selected}) {
            QPixmap dot(24,24);
            dot.fill(Qt::transparent);
            QPainter p(&dot);
            axi::diamond(p,{12,12},10,mode==QIcon::Selected?ink:axi::comparison());
            p.end();
            icon.addPixmap(dot,mode);
        }
        return icon;
    }
    QPixmap dot(24,24);
    dot.fill(Qt::transparent);
    QPainter p(&dot);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(chartEdge(ink));
    p.setBrush(ink);
    p.drawRoundedRect(QRectF(1,1,22,22),theme::radius(6),theme::radius(6));
    p.end();
    QIcon icon(dot);
    icon.addPixmap(dot,QIcon::Selected);
    return icon;
}

// Keep the share as real table text for keyboard and screen reader users.
class ShareBar final : public QStyledItemDelegate {
    QTreeWidget *chart;
public:
    explicit ShareBar(QTreeWidget *owner,bool large=false):QStyledItemDelegate(owner),chart(large?owner:nullptr) {}
    QSize sizeHint(const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        auto size=QStyledItemDelegate::sizeHint(option,index);
        if (chart && chart->topLevelItemCount())
            size.setHeight(std::max(38,chart->viewport()->height()/chart->topLevelItemCount()));
        return size;
    }
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        QStyledItemDelegate::paint(p,option,index);
        if (index.column()!=3) return;
        const int width=option.rect.width()-option.fontMetrics.horizontalAdvance(">99.9%")-30;
        if (width<24) return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        const auto h=chart?std::clamp(option.rect.height()/3,10,22):5;
        QRectF bar(option.rect.left()+10,option.rect.center().y()-h/2,width,h);
        const auto radius=theme::radius(h*.5);
        p->setBrush(theme::track());
        p->drawRoundedRect(bar,radius,radius);
        bar.setWidth(width*index.data(Qt::UserRole).toDouble());
        const auto fill=theme::developer() && !option.state.testFlag(QStyle::State_Selected)?
                        axi::comparison():index.data(Qt::UserRole+1).value<QColor>();
        p->setBrush(fill);
        if (bar.width()>=1 && (!theme::developer() || h>=10)) p->setPen(chartEdge(fill));
        p->drawRoundedRect(bar,radius,radius);
        p->restore();
    }
};

class AgeChart final : public ColumnTable {
    void resizeEvent(QResizeEvent *event) override {
        QTreeWidget::resizeEvent(event);
        doItemsLayout();
    }
public:
    AgeChart():ColumnTable(0) {
        setObjectName("ageChart");
        setAccessibleName("File age by last modification time");
        setAccessibleDescription("Click a range or press Enter to open its files in All items.");
        setRootIsDecorated(false);
        setEditTriggers(NoEditTriggers);
        setSelectionBehavior(SelectRows);
        setSelectionMode(SingleSelection);
        setAlternatingRowColors(true);
        setVerticalScrollMode(ScrollPerPixel);
        setIconSize({14,14});
        setHeaderLabels({"Last modified","Files","Allocated","Share of measured space"});
        header()->setSectionsMovable(false);
        header()->setSectionResizeMode(QHeaderView::Fixed);
        setColumnWidth(0,195);
        setColumnWidth(1,125);
        setColumnWidth(2,150);
        for (int i=1;i<4;++i) headerItem()->setTextAlignment(i,Qt::AlignRight|Qt::AlignVCenter);
        setItemDelegate(new ShareBar(this,true));
        setMouseTracking(true);
        connect(this,&QTreeWidget::itemEntered,this,[this](QTreeWidgetItem *item) {
            viewport()->setCursor(item->isDisabled()?Qt::ArrowCursor:Qt::PointingHandCursor);
        });
    }
};
}

QString typeName(FileType type) {
    return type==FileType::Count?QString():QString::fromLatin1(categories[unsigned(type)].label);
}

QString FileSelection::label() const {
    return (byAge()?ageName(age):typeName(type))+(history?" · Snapshots":" · Live");
}

class TypeView::Ring final : public QWidget {
    TypeView &view;
    int hover=-1;
    QRectF chartArea() const {
        const int shadow=theme::developer()?axi::panelOffset:0;
        return QRectF(rect()).adjusted(0,0,-shadow,-shadow);
    }
    double radius() const {
        const auto area=chartArea();
        return std::min(area.width(),area.height())*.45;
    }
    // Use the same angles for painting and hit testing. Zero-byte categories
    // remain in the table and receive no artificial area on the ring.
    double fraction(int row) const {
        if (!view.sum.bytes) return 0;
        const auto current=view.selection();
        auto &scope=view.stats().fileTypes.scopes[current.history];
        return double(scope[unsigned(view.order[row])].bytes)/view.sum.bytes;
    }
    int hit(QPointF pos) const {
        const auto delta=pos-chartArea().center();
        const double length=std::hypot(delta.x(),delta.y());
        if (length<radius()*.69 || length>radius()+5) return -1;
        double angle=std::atan2(delta.x(),-delta.y())/(2*std::numbers::pi);
        if (angle<0) angle+=1;
        for (int i=0;i<int(view.order.size());++i)
            if ((angle-=fraction(i))<0) return i;
        return -1;
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        const auto row=hit(e->position());
        if (row==hover) return;
        hover=row;
        setCursor(row<0?Qt::ArrowCursor:Qt::PointingHandCursor);
        update();
    }
    void leaveEvent(QEvent *) override {reset();}
    bool selectAt(QPointF point) {
        const auto row=hit(point);
        if (row<0) return false;
        // The ring stays in size order even when the table is alphabetical.
        for (int i=0;i<view.table->topLevelItemCount();++i) {
            auto item=view.table->topLevelItem(i);
            if (item->data(0,Qt::UserRole).toUInt()!=unsigned(view.order[row])) continue;
            view.table->setCurrentItem(item);
            view.table->scrollToItem(item);
            view.table->setFocus(Qt::MouseFocusReason);
            return true;
        }
        return false;
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button()==Qt::LeftButton) selectAt(e->position());
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        if (selectAt(e->pos())) view.fileMenu(e->globalPos());
        else e->ignore();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (theme::developer()) axi::panel(p,rect());
        else {
            p.setBrush(colors.panel);
            p.setPen(colors.border);
            p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),theme::radius(10),theme::radius(10));
        }
        if (!view.report) return;
        p.translate(chartArea().center());
        const double r=radius(),inner=.69*r;
        auto circle=[](double radius){return QRectF(-radius,-radius,2*radius,2*radius);};
        const auto chosen=view.selection();
        const auto focus=hover>=0?view.order[hover]:chosen.type;
        double start=90;
        p.setPen(Qt::NoPen);
        if (!view.sum.bytes) {
            p.setBrush(colors.raised);
            p.drawEllipse(circle(r));
            p.setBrush(colors.panel);
            p.drawEllipse(circle(inner));
        }
        for (int i=0;i<int(view.order.size());++i) {
            const auto type=view.order[i];
            const double sweep=360*fraction(i);
            if (!sweep) continue;
            const double gap=sweep>=360?0:std::min(1.15,sweep*.08);
            const double outer=type==focus?r+5:r;
            QPainterPath segment;
            segment.arcMoveTo(circle(outer),start-gap/2);
            segment.arcTo(circle(outer),start-gap/2,gap-sweep);
            segment.arcTo(circle(inner),start-sweep+gap/2,sweep-gap);
            segment.closeSubpath();
            // The slice length carries the quantity. Only the active type
            // takes the accent, even when the table has been re-sorted.
            const auto fill=theme::developer() && type!=focus?axi::comparison():colour(type);
            p.fillPath(segment,fill);
            if (theme::developer() || theme::current()==Theme::Skyline) p.strokePath(segment,chartEdge(fill));
            start-=sweep;
        }
        auto text=[&](QString value,double y,int size,QColor ink,QFont::Weight weight) {
            auto f=font();
            f.setWeight(weight);
            do {f.setPixelSize(size--);} while (size>=10 && QFontMetrics(f).horizontalAdvance(value)>inner*1.8);
            p.setFont(f);
            p.setPen(ink);
            p.drawText(QRectF(-inner,y-18,2*inner,36),Qt::AlignCenter,value);
        };
        if (focus==FileType::Count) {
            text(view.stats().fileTypes.indexedOnly?"No indexed files":"No files",0,15,colors.secondary,QFont::Medium);
            return;
        }
        const auto &t=view.stats().fileTypes.scopes[chosen.history][unsigned(focus)];
        const double gap=std::clamp(r*.21,21.,32.);
        text(typeName(focus),-gap,15,colors.categories[unsigned(focus)],QFont::DemiBold);
        text(amount(t.bytes,view.format),0,std::clamp(int(r*.19),18,30),colors.ink,QFont::DemiBold);
        text(share(t.bytes,view.sum.bytes),gap,15,colors.secondary,QFont::Medium);
    }
public:
    explicit Ring(TypeView *parent):view(*parent) {
        setObjectName("typeRing");
        setMouseTracking(true);
        setMinimumSize(185,150);
    }
    void reset() {hover=-1;unsetCursor();update();}
};

TypeView::TypeView() {
    setObjectName("typeView");
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(8);
    auto bar=new QHBoxLayout;
    breakdown=new QTabBar;
    breakdown->setObjectName("fileBreakdown");
    breakdown->setAccessibleName("Group files by");
    breakdown->setProperty("changes",true);
    breakdown->setExpanding(false);
    breakdown->setDrawBase(false);
    breakdown->setCursor(Qt::PointingHandCursor);
    breakdown->addTab("By extension");
    breakdown->addTab("File age");
    bar->addWidget(breakdown);
    bar->addStretch();
    total=new QLabel;
    total->setObjectName("typeTotal");
    total->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    bar->addWidget(total);
    scope=new QTabBar;
    scope->setObjectName("typeScope");
    scope->setAccessibleName("File type scope");
    scope->setExpanding(false);
    scope->setDrawBase(false);
    scope->setUsesScrollButtons(false);
    scope->addTab("Live");
    scope->addTab("Snapshots");
    scope->setCursor(Qt::PointingHandCursor);
    bar->addSpacing(6);
    bar->addWidget(scope);
    layout->addLayout(bar);

    byType=new QWidget;
    layout->addWidget(byType,1);
    auto page=new QVBoxLayout(byType);
    page->setContentsMargins(0,0,0,0);
    page->setSpacing(8);

    auto body=new QHBoxLayout;
    body->setSpacing(12);
    ring=new Ring(this);
    body->addWidget(ring,35);
    table=new ColumnTable(1);
    table->setObjectName("typeTable");
    table->setAccessibleName("File types ranked by size");
    table->setAccessibleDescription("Use the arrow keys to select a category. Press Enter to show its files in All items.");
    table->setRootIsDecorated(false);
    table->setUniformRowHeights(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->setIconSize({13,13});
    table->setHeaderLabels({"Category","Files","Allocated","Share"});
    table->header()->setStretchLastSection(false);
    table->header()->setSectionsMovable(false);
    table->header()->setSectionResizeMode(QHeaderView::Fixed);
    table->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    for (int col=1;col<4;++col) table->headerItem()->setTextAlignment(col,Qt::AlignRight|Qt::AlignVCenter);
    table->setItemDelegateForColumn(3,new ShareBar(table));
    body->addWidget(table,65);
    page->addLayout(body,1);

    auto footer=new QHBoxLayout;
    auto meta=new QVBoxLayout;
    meta->setSpacing(2);
    details=new QLabel;
    details->setObjectName("typeDetails");
    examples=new QLabel;
    examples->setObjectName("typeExamples");
    for (auto label:{details,examples}) {
        label->setTextFormat(Qt::PlainText);
        label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        meta->addWidget(label);
    }
    footer->addLayout(meta,1);
    showButton=new QPushButton(icon(Symbol::Search,&Palette::folder),"Show files");
    showButton->setObjectName("showTypeFiles");
    showButton->setCursor(Qt::PointingHandCursor);
    footer->addWidget(showButton);
    page->addLayout(footer);
    ages=new AgeChart;
    layout->addWidget(ages,1);
    note=new QLabel;
    note->setObjectName("typeNote");
    note->setWordWrap(true);
    layout->addWidget(note);

    connect(breakdown,&QTabBar::currentChanged,this,[this]{populate();});
    connect(ages,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem *item){
        if (item) selectedAge[scope->currentIndex()]=AgeBand(item->data(0,Qt::UserRole).toUInt());
    });
    auto openAge=[this](QTreeWidgetItem *item) {
        if (!item || item->isDisabled() || !ages->isVisible() || !showFiles) return;
        showFiles({FileType::Count,scope->currentIndex()==1,AgeBand(item->data(0,Qt::UserRole).toUInt())});
    };
    connect(ages,&QTreeWidget::itemClicked,this,openAge);
    connect(ages,&QTreeWidget::itemActivated,this,openAge);
    connect(scope,&QTabBar::currentChanged,this,[this]{populate();});
    connect(table,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem *item) {
        if (!item) return;
        selected[scope->currentIndex()]=FileType(item->data(0,Qt::UserRole).toUInt());
        ring->reset();
        updateDetails();
    });
    connect(showButton,&QPushButton::clicked,this,[this]{
        if (showFiles && selection().active()) showFiles(selection());
    });
    connect(table,&QTreeWidget::itemActivated,this,[this]{showButton->click();});
    for (auto list:{table,ages}) {
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list,&QWidget::customContextMenuRequested,this,[this,list](QPoint pos) {
            auto item=list->itemAt(pos);
            if (!item || item->isDisabled()) return;
            list->setCurrentItem(item);
            fileMenu(list->viewport()->mapToGlobal(pos));
        });
    }
    setReport(nullptr,{});
}

void TypeView::fileMenu(QPoint global) {
    const auto choice=selection();
    if (!report || !choice.active() || !showFiles) return;
    QMenu menu(this);
    auto action=menu.addAction(showButton->icon(),choice.byAge()?"Show files":showButton->text());
    action->setEnabled(choice.byAge() || showButton->isEnabled());
    if (menu.exec(global)==action && report && isVisible()) showFiles(choice);
}

void TypeView::resizeEvent(QResizeEvent *event) {
    table->setColumnWidth(1,width()<900?106:120);
    table->setColumnWidth(2,width()<900?110:135);
    table->setColumnWidth(3,std::clamp(int(.2*width())-45,112,230));
    QWidget::resizeEvent(event);
}

FileSelection TypeView::selection() const {
    const bool history=scope->currentIndex()==1;
    if (breakdown->currentIndex()==1) return {FileType::Count,history,selectedAge[history]};
    return {selected[history],history};
}

void TypeView::setReport(const Report *r,SizeFormat sizes,FileSelection restore,DriveFilter drives) {
    report=r;
    driveScope=std::move(drives);
    format=sizes;
    selected.fill(FileType::Count);
    selectedAge.fill(AgeBand::Week);
    const bool snapshots=r && (driveScope?driveScope->snapshots:
        std::ranges::any_of(r->perVolume,[](const auto &v){return v.snapshotsIncluded;}));
    QSignalBlocker block(scope);
    QSignalBlocker mode(breakdown);
    breakdown->setCurrentIndex(restore.byAge()?1:0);
    scope->setTabEnabled(1,snapshots);
    scope->setTabToolTip(1,snapshots?"File references in snapshots":"No snapshots in this report");
    scope->setCurrentIndex(restore.history && snapshots?1:0);
    if (report && restore.history==selection().history) {
        selected[restore.history]=restore.type;
        if (restore.byAge()) selectedAge[restore.history]=restore.age;
    }
    populate();
}

void TypeView::setFormat(SizeFormat sizes) {
    if (format==sizes) return;
    format=sizes;
    if (report) populate();
}

void TypeView::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type()!=QEvent::StyleChange || !report) return;
    for (int row=0;row<table->topLevelItemCount();++row) {
        auto item=table->topLevelItem(row);
        const auto type=FileType(item->data(0,Qt::UserRole).toUInt());
        item->setIcon(0,swatch(colour(type)));
        item->setData(3,Qt::UserRole+1,colour(type));
    }
    for (int row=0;row<ages->topLevelItemCount();++row) {
        auto item=ages->topLevelItem(row);
        const auto ink=ageColour(item->data(0,Qt::UserRole).toUInt());
        item->setIcon(0,swatch(ink));
        item->setData(3,Qt::UserRole+1,ink);
    }
}

void TypeView::populate() {
    QSignalBlocker block(table);
    QSignalBlocker ageBlock(ages);
    ages->clear();
    ring->reset();
    table->clear();
    order.clear();
    sum={};
    const auto [wanted,history,age]=selection();
    byType->setVisible(age==AgeBand::Count);
    ages->setVisible(age!=AgeBand::Count);
    table->headerItem()->setText(2,history?"Referenced":"Allocated");
    if (!report) {
        for (auto label:{total,details,examples,note}) {label->clear();label->setToolTip({});}
        ring->setAccessibleName({});
        showButton->setEnabled(false);
        showButton->setToolTip({});
        showButton->setText("Show files");
        return;
    }
    if (age!=AgeBand::Count) return populateAges(history);
    const auto &types=stats().fileTypes.scopes[history];
    for (unsigned i=0;i<types.size();++i) if (types[i].files) {
        order.push_back(FileType(i));
        sum.bytes+=types[i].bytes;
        sum.files+=types[i].files;
    }
    std::ranges::sort(order,[&](FileType a,FileType b) {
        auto x=types[unsigned(a)],y=types[unsigned(b)];
        if (x.bytes!=y.bytes) return x.bytes>y.bytes;
        if (x.files!=y.files) return x.files>y.files;
        return typeName(a)<typeName(b);
    });
    const bool limited=stats().fileTypes.indexedOnly;
    const auto qualifier=limited?"Indexed only  ·  ":(driveScope?driveScope->partial:report->partialTarget())?"Partial  ·  ":"";
    total->setText(qualifier+fileCount(sum.files)+"  ·  "+amount(sum.bytes,format)+(history?" referenced":" allocated"));
    total->setToolTip(number(sum.bytes)+" file bytes. Directory blocks are excluded.");
    ring->setAccessibleName(QString(history?"Snapshot":"Live")+" file sizes, "+total->text());
    for (auto type:order) {
        const auto &t=types[unsigned(type)];
        auto item=new ColumnItem(table,{typeName(type),number(t.files),amount(t.bytes,format),share(t.bytes,sum.bytes)});
        item->setData(0,Qt::UserRole,unsigned(type));
        item->measurement(1,t.files);
        item->measurement(2,t.bytes);
        item->measurement(3,t.bytes);
        item->setIcon(0,swatch(colour(type)));
        for (int i=1;i<4;++i) item->setTextAlignment(i,Qt::AlignRight|Qt::AlignVCenter);
        item->setData(3,Qt::UserRole,sum.bytes?double(t.bytes)/sum.bytes:0.);
        item->setData(3,Qt::UserRole+1,colour(type));
        const auto text=typeName(type)+"  ·  "+fileCount(t.files)+"  ·  "+number(t.bytes)+" bytes";
        for (int i=0;i<4;++i) item->setToolTip(i,text);
        item->setData(2,Qt::AccessibleTextRole,number(t.bytes)+" bytes");
        if (type==wanted) table->setCurrentItem(item);
    }
    table->applyOrder();
    if (!table->currentItem() && !order.empty()) table->setCurrentItem(table->topLevelItem(0));
    if (auto current=table->currentItem()) {
        selected[history]=FileType(current->data(0,Qt::UserRole).toUInt());
        table->scrollToItem(current);
    } else selected[history]=FileType::Count;
    QStringList notes;
    if (report->snapshotInfoUnavailable) notes<<"Some snapshots may be included in live totals.";
    if (limited) notes<<"Update the admin helper in Settings → About for full totals on the next scan.";
    else if (report->totalsOnly()) notes<<"Scan stopped before the file list was ready.";
    else if (condensed()) notes<<"Totals include files omitted from the condensed list.";
    if (history) notes<<"Snapshot references can share blocks. Their sizes do not indicate recoverable space.";
    else if (notes.isEmpty()) notes<<"Based on file names only. Hard links count once. Directory blocks are excluded.";
    theme::tone(note,limited || report->snapshotInfoUnavailable?"warning":"");
    note->setText(notes.join("  "));
    updateDetails();
}

void TypeView::populateAges(bool history) {
    const auto &bands=stats().ages[history];
    AgeTotal all;
    for (const auto &t:bands) all.include(t);
    const bool limited=condensed();
    const bool partial=driveScope?driveScope->partial:report->partialTarget();
    const auto qualifier=limited?"Indexed only  ·  ":partial?"Partial  ·  ":"";
    total->setText(qualifier+fileCount(all.files)+"  ·  "+measured(all,format)+(history?" referenced":" allocated"));
    total->setToolTip(all.missing?fileCount(all.missing)+" without a measured size.":"Directory blocks are excluded.");
    ages->headerItem()->setText(2,history?"Referenced":"Allocated");
    QTreeWidgetItem *choice=nullptr;
    for (unsigned i=0;i<ageCount;++i) {
        const auto &t=bands[i];
        if (i>=unsigned(AgeBand::Future) && !t.files) continue;
        const bool known=all.bytes!=unknownSize && all.bytes && t.files>t.missing;
        auto item=new ColumnItem(ages,{ageName(AgeBand(i)),number(t.files),measured(t,format),
                                           known?share(t.bytes,all.bytes):QString("—")});
        item->measurement(0,i==unsigned(AgeBand::Unknown)?unknownSize:
                            i==unsigned(AgeBand::Future)?ageCount:ageCount-1-i);
        item->measurement(1,t.files);
        item->measurement(2,t.files && t.files==t.missing?unknownSize:t.bytes);
        item->measurement(3,known?t.bytes:unknownSize);
        item->setIcon(0,swatch(ageColour(i)));
        item->setData(0,Qt::UserRole,i);
        item->setData(3,Qt::UserRole,known?double(t.bytes)/all.bytes:0.);
        item->setData(3,Qt::UserRole+1,ageColour(i));
        for (int col=1;col<4;++col) item->setTextAlignment(col,Qt::AlignRight|Qt::AlignVCenter);
        QString hint=ageName(AgeBand(i))+"  ·  "+fileCount(t.files);
        if (t.missing) hint+="  ·  "+number(t.missing)+" without a measured size";
        if (t.files) hint+="\nOpen in All items and clear previous filters.";
        for (int col=0;col<4;++col) item->setToolTip(col,hint);
        item->setDisabled(!t.files);
        if (t.files && (!choice || selectedAge[history]==AgeBand(i))) choice=item;
    }
    ages->applyOrder();
    if (choice) {
        selectedAge[history]=AgeBand(choice->data(0,Qt::UserRole).toUInt());
        ages->setCurrentItem(choice);
    }
    QStringList notes;
    if (report->totalsOnly()) notes<<"Scan stopped before the file list was ready.";
    else if (!all.files) notes<<"No indexed files in this view.";
    else {
        const auto when=QDateTime::fromSecsSinceEpoch(report->ageReference).toString("d MMM yyyy, HH:mm");
        notes<<"Select a range to see files in All items."<<"Age is based on the last modification time as of "+when+".";
    }
    if (limited) notes<<"Only individually indexed files are included.";
    if (all.missing) notes<<"Shares use measured sizes only.";
    if (report->snapshotInfoUnavailable) notes<<"Some snapshots may be included in live totals.";
    if (history) notes<<"Snapshot references can share blocks.";
    theme::tone(note,limited || all.missing || report->snapshotInfoUnavailable?"warning":"");
    note->setText(notes.join("  "));
}

void TypeView::updateDetails() {
    const auto current=selection();
    const auto type=current.type;
    const bool condensed=this->condensed();
    showButton->setText(condensed?"Show indexed files":"Show files");
    if (!current.active()) {
        details->setText(stats().fileTypes.indexedOnly?"No file names available in this index.":"No files counted in this view.");
        examples->setText("Review the scan target and Scan details.");
        showButton->setEnabled(false);
        showButton->setToolTip({});
        return;
    }
    const auto index=unsigned(type);
    const auto &t=stats().fileTypes.scopes[current.history][index];
    const auto count=condensed?stats().indexedFiles[current.history][index]:t.files;
    QString text=typeName(type)+"  ·  "+fileCount(t.files)+"  ·  "+number(t.bytes)+" bytes";
    if (count!=t.files) text+="  ·  "+number(count)+" indexed";
    details->setText(text);
    examples->setText((type==FileType::Unclassified?QString():"Examples include ")+categories[index].examples);
    showButton->setEnabled(count>0);
    showButton->setToolTip(count?"Open this category in All items and clear previous filters.":"No individual files retained for this category.");
}
}
