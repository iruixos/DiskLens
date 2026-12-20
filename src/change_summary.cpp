#include "change_summary.hpp"
#include "dashboard.hpp"
#include "type_view.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace lens {
namespace {
using Values=Comparison::Values;
struct Movement {
    QString name;
    std::optional<Values> sizes;
    QString detail;
    Id id=none;
    uint64_t magnitude() const {return sizes?sizes->magnitude():0;}
};

// The native model holds the name and signed change for screen readers.
// A separate bar underneath each row compares magnitudes in this column.
class Bar final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &opt,const QModelIndex &) const override {
        return {0,std::max(45,opt.fontMetrics.height()+27)};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override {
        QStyleOptionViewItem base=opt;
        initStyleOption(&base,index);
        base.text.clear();
        base.widget->style()->drawControl(QStyle::CE_ItemViewItem,&base,p,base.widget);
        const auto bounds=opt.rect.adjusted(10,3,-10,-4);
        const auto text=bounds.adjusted(0,0,0,-9);
        const auto size=index.data(Qt::UserRole+1).toString();
        const double fraction=index.data(Qt::UserRole+2).toDouble();
        const auto colour=fraction>0?colors.folder:fraction<0 && !theme::developer()?colors.good:colors.secondary;
        const int length=opt.fontMetrics.horizontalAdvance(size);
        p->save();
        p->setClipRect(bounds);
        p->setPen(colors.ink);
        const auto name=opt.fontMetrics.elidedText(index.data().toString(),Qt::ElideMiddle,
                                                   std::max(0,text.width()-length-10));
        p->drawText(text,Qt::AlignLeft|Qt::AlignVCenter|Qt::TextSingleLine,name);
        p->setPen(colour);
        p->drawText(text,Qt::AlignRight|Qt::AlignVCenter,size);
        if (!size.isEmpty() && size!="—") {
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(Qt::NoPen);
            QRectF line(bounds.x(),bounds.bottom()-6,bounds.width(),5);
            const auto radius=theme::radius(2.5);
            p->setBrush(theme::track());
            p->drawRoundedRect(line,radius,radius);
            line.setWidth(bounds.width()*std::abs(fraction));
            p->setBrush(theme::developer()?(fraction>0?colors.accent:axi::comparison()):colour);
            p->drawRoundedRect(line,radius,radius);
        }
        p->restore();
    }
};

QTreeWidget *panel(QHBoxLayout *layout,const char *name,const char *title,Symbol symbol,Tint ink) {
    auto card=new QFrame;
    card->setObjectName("card");
    layout->addWidget(card,1);
    auto column=new QVBoxLayout(card);
    column->setContentsMargins(10,10,10,10);
    auto heading=new QHBoxLayout;
    heading->addWidget(picture(icon(symbol,ink),18));
    auto caption=new QLabel(title);
    caption->setObjectName("changeCaption");
    heading->addWidget(caption,1);
    column->addLayout(heading);
    auto list=new QTreeWidget;
    list->setObjectName(name);
    list->setAccessibleName(title);
    list->setHeaderHidden(true);
    list->setRootIsDecorated(false);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setSelectionMode(QAbstractItemView::NoSelection);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setItemDelegate(new Bar(list));
    column->addWidget(list,1);
    return list;
}

QString signedSize(const Values &v,SizeFormat format) {
    return (v.now==v.before?QString():v.now>v.before?QString("+"):QString("−"))+amount(v.magnitude(),format);
}

void renderRows(QTreeWidget *list,std::vector<Movement> rows,SizeFormat format,const QString &empty) {
    list->clear();
    if (rows.empty()) {
        auto item=new QTreeWidgetItem(list,{empty});
        item->setDisabled(true);
        return;
    }
    std::stable_sort(rows.begin(),rows.end(),[](const auto &a,const auto &b){
        if (a.sizes.has_value()!=b.sizes.has_value()) return a.sizes.has_value();
        return a.magnitude()>b.magnitude();
    });
    const auto max=rows.front().magnitude();
    for (const auto &entry:rows) {
        auto item=new QTreeWidgetItem(list,{entry.name});
        const auto value=entry.sizes?signedSize(*entry.sizes,format):QString("—");
        const auto scale=max && entry.sizes?(entry.sizes->now>entry.sizes->before?1.:-1.)*entry.magnitude()/max:0.;
        item->setData(0,Qt::UserRole,entry.id);
        item->setData(0,Qt::UserRole+1,value);
        item->setData(0,Qt::UserRole+2,scale);
        item->setData(0,Qt::AccessibleTextRole,entry.name+"  "+value);
        const auto description=entry.sizes?value:"Complete total unavailable";
        item->setToolTip(0,entry.detail.toHtmlEscaped()+"  ·  "+description);
    }
    list->scrollToTop();
}

void fileButton(QPushButton *button,TypeTotal total,bool added,SizeFormat format) {
    const auto label=number(total.files)+(total.files==1?" file":" files")+(added?" added":" gone");
    const auto size=total.bytes==unknownSize?QString("—"):amount(total.bytes,format);
    button->setText(label+"  ·  "+size+"  ›");
    button->setAccessibleName("Show "+label+", "+size);
    button->setToolTip(added?"Show files found only in the latest scan.":"Show files found only in the earlier scan.");
    button->setEnabled(total.files>0);
}
}

ChangeSummary::ChangeSummary() {
    setObjectName("changeSummary");
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(10);
    auto top=new QHBoxLayout;
    auto frame=new QFrame;
    frame->setObjectName("card");
    auto line=new QHBoxLayout(frame);
    line->addWidget(picture(icon(Symbol::Changes,&Palette::link),20));
    net=new QLabel;
    net->setObjectName("summaryNet");
    line->addWidget(net,1);
    top->addWidget(frame,1);
    added=new QPushButton;
    added->setObjectName("summaryAdded");
    gone=new QPushButton;
    gone->setObjectName("summaryGone");
    for (auto button:{added,gone}) {
        button->setCursor(Qt::PointingHandCursor);
        button->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Minimum);
        top->addWidget(button,1);
    }
    connect(added,&QPushButton::clicked,this,[this]{if (showFiles) showFiles(Comparison::Added);});
    connect(gone,&QPushButton::clicked,this,[this]{if (showFiles) showFiles(Comparison::Gone);});
    layout->addLayout(top);
    auto body=new QHBoxLayout;
    folders=panel(body,"summaryFolders","Folders that grew",Symbol::Folder,&Palette::folder);
    types=panel(body,"summaryTypes","Net by file type",Symbol::Types,&Palette::link);
    drives=panel(body,"summaryDrives","Net by drive",Symbol::Disk,&Palette::drive);
    layout->addLayout(body,1);
    folders->setSelectionMode(QAbstractItemView::SingleSelection);
    folders->setAccessibleDescription("Select a growing folder and press Enter to open it in Drive tree.");
    auto open=[this](QTreeWidgetItem *item){
        if (item && !item->isDisabled() && isVisible() && showFolder) showFolder(item->data(0,Qt::UserRole).toUInt());
    };
    connect(folders,&QTreeWidget::itemClicked,this,open);
    connect(folders,&QTreeWidget::itemActivated,this,open);
}

void ChangeSummary::clear() {
    for (auto list:{folders,types,drives}) list->clear();
    net->clear();
    net->setToolTip({});
    for (auto button:{added,gone}) {
        button->setText({});
        button->setAccessibleName({});
        button->setToolTip({});
    }
}

void ChangeSummary::populate(const Report &r,const Comparison &comparison,const DriveFilter &scope,
                             ChangeSelection selection,SizeFormat format) {
    const auto history=selection.history;
    const auto metric=selection.metric;
    const auto total=comparison.totals(history,metric,scope);
    net->setText(total?"Net change   "+signedSize(*total,format):QString("Total unavailable"));
    net->setToolTip(total?number(total->before)+" bytes → "+number(total->now)+" bytes":
                          "A complete total couldn’t be measured for both scans.");
    const auto files=comparison.fileChanges(history,metric,scope);
    fileButton(added,files.added,true,format);
    fileButton(gone,files.gone,false,format);
    std::vector<Movement> growth,byType,byDrive;
    const auto &group=comparison.group(history,false,metric);
    for (auto position:group.growing) {
        const auto row=group.rows[position];
        if (scope && !comparison.includes(r,row,*scope)) continue;
        growth.push_back({display(comparison.name(r,row)),comparison.values(r,row,metric),
                          display(comparison.path(r,row)),row.now});
        if (growth.size()==5) break;
    }
    folders->viewport()->setCursor(growth.empty()?Qt::ArrowCursor:Qt::PointingHandCursor);
    for (unsigned i=0;i<typeCount;++i) {
        const auto v=files.types[i];
        const auto name=typeName(FileType(i));
        if (v.now==unknownSize || v.before==unknownSize) byType.push_back({name,{},name});
        else if (v.now!=v.before) byType.push_back({name,v,name+" files by extension"});
    }
    const auto mounts=comparison.mountTotals(history,metric);
    for (const auto &drive:groupDrives(r,scope.get())) {
        Values sum{};
        bool complete=true;
        for (auto i:drive.mounts) {
            if (!mounts[i]) {complete=false;break;}
            sum.before=addLength(sum.before,mounts[i]->before);
            sum.now=addLength(sum.now,mounts[i]->now);
        }
        auto name=display(drive.key);
        if (drive.filtered) name+=" (filtered)";
        const auto available=complete && sum.before!=unknownSize && sum.now!=unknownSize;
        byDrive.push_back({name,available?std::optional(sum):std::nullopt,
                           name+(drive.shared?"  ·  Shared pool":"")});
    }
    renderRows(folders,std::move(growth),format,"No folder growth");
    renderRows(types,std::move(byType),format,"No net change by type");
    renderRows(drives,std::move(byDrive),format,"No drives to compare");
}
}
