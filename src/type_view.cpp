#include "type_view.hpp"
#include "theme.hpp"
#include <QHeaderView>
#include <QLabel>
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
QColor colour(FileType type) {return colors.categories[unsigned(type)];}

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

QIcon swatch(FileType type) {
    QPixmap dot(24,24);
    dot.fill(Qt::transparent);
    QPainter p(&dot);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(colour(type));
    p.drawRoundedRect(QRectF(1,1,22,22),6,6);
    p.end();
    QIcon icon(dot);
    icon.addPixmap(dot,QIcon::Selected);
    return icon;
}

// Keep the share as real table text for keyboard and screen reader users.
class ShareBar final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        QStyledItemDelegate::paint(p,option,index);
        const int width=option.rect.width()-option.fontMetrics.horizontalAdvance(">99.9%")-30;
        if (width<24) return;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        QRectF bar(option.rect.left()+10,option.rect.center().y()-2,width,5);
        p->setBrush(theme::track());
        p->drawRoundedRect(bar,2.5,2.5);
        bar.setWidth(width*index.data(Qt::UserRole).toDouble());
        p->setBrush(index.data(Qt::UserRole+1).value<QColor>());
        p->drawRoundedRect(bar,2.5,2.5);
        p->restore();
    }
};
}

QString typeName(FileType type) {
    return type==FileType::Count?QString():QString::fromLatin1(categories[unsigned(type)].label);
}

class TypeView::Ring final : public QWidget {
    TypeView &view;
    int hover=-1;
    double radius() const {return std::min(width(),height())*.45;}
    // Use the same angles for painting and hit testing. Zero-byte categories
    // remain in the table and receive no artificial area on the ring.
    double fraction(int row) const {
        if (!view.sum.bytes) return 0;
        const auto current=view.selection();
        auto &scope=view.stats().fileTypes.scopes[current.history];
        return double(scope[unsigned(view.order[row])].bytes)/view.sum.bytes;
    }
    int hit(QPointF pos) const {
        const auto delta=pos-QPointF(width()*.5,height()*.5);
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
    void mousePressEvent(QMouseEvent *e) override {
        const auto row=hit(e->position());
        if (row<0 || e->button()!=Qt::LeftButton) return;
        auto item=view.table->topLevelItem(row);
        view.table->setCurrentItem(item);
        view.table->scrollToItem(item);
        view.table->setFocus(Qt::MouseFocusReason);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(colors.panel);
        p.setPen(colors.border);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),10,10);
        if (!view.report) return;
        p.translate(width()*.5,height()*.5);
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
            p.fillPath(segment,colour(type));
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
        text(typeName(focus),-gap,15,colour(focus),QFont::DemiBold);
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
    auto page=new QVBoxLayout(this);
    page->setContentsMargins(0,0,0,0);
    page->setSpacing(8);
    auto bar=new QHBoxLayout;
    auto title=new QLabel("Files by extension");
    title->setObjectName("heading");
    bar->addWidget(title);
    bar->addStretch();
    total=new QLabel;
    total->setObjectName("typeTotal");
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
    page->addLayout(bar);

    auto body=new QHBoxLayout;
    body->setSpacing(12);
    ring=new Ring(this);
    body->addWidget(ring,35);
    table=new QTreeWidget;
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
    note=new QLabel;
    note->setObjectName("typeNote");
    note->setWordWrap(true);
    page->addWidget(note);

    connect(scope,&QTabBar::currentChanged,this,[this]{populate();});
    connect(table,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem *item) {
        const auto row=table->indexOfTopLevelItem(item);
        if (row<0) return;
        selected[scope->currentIndex()]=order[row];
        ring->reset();
        updateDetails();
    });
    connect(showButton,&QPushButton::clicked,this,[this]{
        if (showFiles && selection().active()) showFiles(selection());
    });
    connect(table,&QTreeWidget::itemActivated,this,[this]{showButton->click();});
    setReport(nullptr,{});
}

void TypeView::resizeEvent(QResizeEvent *event) {
    table->setColumnWidth(1,width()<900?106:120);
    table->setColumnWidth(2,width()<900?110:135);
    table->setColumnWidth(3,std::clamp(int(.2*width())-45,112,230));
    QWidget::resizeEvent(event);
}

FileSelection TypeView::selection() const {
    const bool history=scope->currentIndex()==1;
    return {selected[history],history};
}

void TypeView::setReport(const Report *r,SizeFormat sizes,FileSelection restore,DriveFilter drives) {
    report=r;
    driveScope=std::move(drives);
    format=sizes;
    selected.fill(FileType::Count);
    const bool snapshots=r && (driveScope?driveScope->snapshots:
        std::ranges::any_of(r->perVolume,[](const auto &v){return v.snapshotsIncluded;}));
    QSignalBlocker block(scope);
    scope->setTabEnabled(1,snapshots);
    scope->setTabToolTip(1,snapshots?"File references in snapshots":"No snapshots in this report");
    scope->setCurrentIndex(restore.history && snapshots?1:0);
    if (report && restore.history==selection().history) selected[restore.history]=restore.type;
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
        item->setIcon(0,swatch(order[row]));
        item->setData(3,Qt::UserRole+1,colour(order[row]));
    }
}

void TypeView::populate() {
    QSignalBlocker block(table);
    ring->reset();
    table->clear();
    order.clear();
    sum={};
    const auto [wanted,history]=selection();
    table->headerItem()->setText(2,history?"Referenced":"Allocated");
    if (!report) {
        for (auto label:{total,details,examples,note}) {label->clear();label->setToolTip({});}
        ring->setAccessibleName({});
        showButton->setEnabled(false);
        showButton->setToolTip({});
        showButton->setText("Show files");
        return;
    }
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
        auto item=new QTreeWidgetItem(table,{typeName(type),number(t.files),amount(t.bytes,format),share(t.bytes,sum.bytes)});
        item->setIcon(0,swatch(type));
        for (int i=1;i<4;++i) item->setTextAlignment(i,Qt::AlignRight|Qt::AlignVCenter);
        item->setData(3,Qt::UserRole,sum.bytes?double(t.bytes)/sum.bytes:0.);
        item->setData(3,Qt::UserRole+1,colour(type));
        const auto text=typeName(type)+"  ·  "+fileCount(t.files)+"  ·  "+number(t.bytes)+" bytes";
        for (int i=0;i<4;++i) item->setToolTip(i,text);
        item->setData(2,Qt::AccessibleTextRole,number(t.bytes)+" bytes");
        if (type==wanted) table->setCurrentItem(item);
    }
    if (!table->currentItem() && !order.empty()) table->setCurrentItem(table->topLevelItem(0));
    if (auto current=table->currentItem()) {
        selected[history]=order[table->indexOfTopLevelItem(current)];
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
