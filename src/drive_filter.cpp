#include "window.hpp"
#include "column_table.hpp"
#include "dashboard.hpp"
#include "navigation.hpp"
#include <QDialog>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace lens {
namespace {
// Toggle once for a click anywhere on the row. Keep Qt's Space key
// handling and native check state for assistive technology.
class DriveDelegate final: public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    bool editorEvent(QEvent *event,QAbstractItemModel *model,const QStyleOptionViewItem &opt,
                     const QModelIndex &index) override {
        return event->type()==QEvent::KeyPress && QStyledItemDelegate::editorEvent(event,model,opt,index);
    }
};

// A row always addresses original report indices. A single-mount drive
// needs just one row. Multi-mount drives also have one child per mount.
class DriveRow final: public ColumnItem {
public:
    const std::vector<Id> mounts;
    const QString name;

    DriveRow(std::vector<Id> ids,QString title,const QString &type,const QIcon &image)
        :mounts(std::move(ids)),name(std::move(title)) {
        setText(0,name);
        setIcon(0,image);
        setText(1,type);
        setTextAlignment(2,Qt::AlignRight|Qt::AlignVCenter);
    }

    void refresh(const Report &r,SizeFormat format,const DriveFilter &scope) {
        // Each leaf keeps its scanned size for reference. On an expanded
        // or collapsed drive show just the sum of its checked children.
        unsigned shown=0;
        uint64_t bytes=0;
        bool measured=false,partial=false;
        for (Id i:mounts) {
            if (!scope || scope->includes(i)) ++shown;
            else if (childCount()) continue;
            const auto &m=r.perVolume[i];
            if (m.alias) continue;
            const bool interrupted=r.stopped && r.lastMount==i;
            measured|=m.hasUsage(interrupted);
            partial|=m.skipped || !m.visited || interrupted;
            bytes+=m.liveBytes();
        }
        setCheckState(0,!shown?Qt::Unchecked:shown==mounts.size()?Qt::Checked:Qt::PartiallyChecked);
        // A leaf's measurement and description don't depend on its checkbox.
        if (!childCount() && !text(2).isEmpty()) return;
        auto size=measured?(partial?"≥ ":"")+amount(bytes,format):QStringLiteral("—");
        if (childCount()) {
            setText(0,name+QString("  ·  %1 of %2 mounts").arg(shown).arg(mounts.size()));
            if (measured) size+=" shown";
            for (int i=0;i<childCount();++i)
                static_cast<DriveRow*>(child(i))->refresh(r,format,scope);
        } else if (r.perVolume[mounts.front()].alias) size="Already counted";
        setText(2,size);
        measurement(2,measured?bytes:unknownSize);
        QString info=childCount()?text(0)+"  ·  "+text(1):mountInfo(r.volumes[mounts.front()]);
        info+="\nLive files and folders  ·  "+size;
        if (childCount()) info+="\nOnly checked mounts contribute to this subtotal.";
        if (partial) info+="\nSome entries could not be counted.";
        auto tip="<qt>"+info.toHtmlEscaped().replace("\n","<br>")+"</qt>";
        for (int i=0;i<3;++i) setToolTip(i,tip);
    }
};
}

void Window::chooseDrives() {
    if (progress || authorizing || atHome || !report || report->volumes.size()<2 || report->totalsOnly()) return;
    const auto groups=groupDrives(*report);
    const auto total=report->volumes.size();
    auto dialog=new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("driveFilterDialog");
    dialog->setWindowTitle("DiskLens · Drives and mounts");
    auto layout=new QVBoxLayout(dialog);
    layout->setContentsMargins(20,18,20,18);
    layout->setSpacing(12);
    auto top=new QHBoxLayout;
    auto heading=new QLabel("Drives and mounts in results");
    heading->setObjectName("heading");
    top->addWidget(heading);
    top->addStretch();
    auto count=new QLabel;
    count->setObjectName("visibleDriveCount");
    top->addWidget(count);
    layout->addLayout(top);
    auto help=new QLabel("Click a drive or mount to show or hide it across all tabs. Rescan keeps your original scan target.");
    help->setObjectName("subtle");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto list=new ColumnTable(2);
    list->setObjectName("visibleDrives");
    list->setAccessibleName("Drives and mounts shown in results");
    list->setAccessibleDescription("Use the arrow keys to move or expand a drive and Space to toggle a row. Keep at least one mount visible.");
    list->setHeaderLabels({"Drive / mount","Type","Live size"});
    list->headerItem()->setTextAlignment(2,Qt::AlignRight|Qt::AlignVCenter);
    list->headerItem()->setToolTip(2,"Live files and folders. Drive subtotals include checked mounts only. Shared blocks can repeat.");
    list->setRootIsDecorated(total>groups.size());
    list->setExpandsOnDoubleClick(false);
    list->setUniformRowHeights(true);
    list->setAlternatingRowColors(true);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setItemDelegate(new DriveDelegate(list));
    list->setTextElideMode(Qt::ElideMiddle);
    list->setCursor(Qt::PointingHandCursor);
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    int rows=0;
    for (const auto &g:groups) {
        const auto first=g.mounts.front();
        const bool single=g.mounts.size()==1;
        auto name=display(g.key);
        const auto &modelName=report->volumes[first].hardware.model;
        if (!g.shared && !modelName.empty() && (!single || modelName!=report->scanRoot(first)))
            name+="  ·  "+display(modelName);
        if (single) name+="  ·  "+display(report->scanRoot(first));
        const QString connection=g.shared?"Shared pool":g.external && g.internal?"Mixed":g.external?"External":"Internal";
        auto item=new DriveRow(g.mounts,name,connection,icon(Symbol::Disk,g.external?&Palette::snapshot:&Palette::drive));
        list->addTopLevelItem(item);
        ++rows;
        if (single) continue;
        for (Id i:g.mounts)
            item->addChild(new DriveRow({i},display(report->scanRoot(i)),formatName(report->volumes[i]),
                                        icon(Symbol::Folder,&Palette::folder)));
        item->refresh(*report,choices.sizes,driveScope);
        if (rows==1 || total+groups.size()<=12 || item->checkState(0)==Qt::PartiallyChecked) {
            item->setExpanded(true);
            rows+=item->childCount();
        }
    }
    list->setCurrentItem(list->topLevelItem(0));
    layout->addWidget(list,1);
    auto actions=new QHBoxLayout;
    auto action=[&](const char *text,const char *name) {
        auto b=new QPushButton(text);
        b->setObjectName(name);
        b->setAutoDefault(false);
        actions->addWidget(b);
        return b;
    };
    auto only=action("Show only this","showOnlyDrive");
    auto invert=action("Invert selection","invertDrives");
    auto all=action("Show all","showAllDrives");
    actions->addStretch();
    auto done=action("Done","driveFilterDone");
    done->setDefault(true);
    layout->addLayout(actions);

    auto updateOnly=[=,this]{
        auto current=static_cast<DriveRow*>(list->currentItem());
        const auto shown=driveScope?driveScope->mounts.size():total;
        only->setEnabled(current && (current->checkState(0)!=Qt::Checked || current->mounts.size()!=shown));
        if (current) only->setToolTip("<qt>Hide everything except "+current->name.toHtmlEscaped()+"</qt>");
    };
    auto refresh=[=,this]{
        // Update parents and children together. Each gesture triggers at
        // most one result refresh, including for drives with many mounts.
        QSignalBlocker block(list);
        for (int i=0;i<list->topLevelItemCount();++i)
            static_cast<DriveRow*>(list->topLevelItem(i))->refresh(*report,choices.sizes,driveScope);
        list->applyOrder();
        const auto shown=driveScope?driveScope->mounts.size():total;
        count->setText(QString("%1 of %2 mounts visible").arg(shown).arg(total));
        all->setEnabled(bool(driveScope));
        invert->setEnabled(bool(driveScope));
        invert->setToolTip(driveScope?"Exchange visible and hidden mounts.":"Hide a mount first to keep at least one visible.");
        updateOnly();
    };
    refresh();
    connect(list,&QTreeWidget::currentItemChanged,dialog,updateOnly);
    connect(list,&QTreeWidget::itemClicked,dialog,[list](QTreeWidgetItem *item){
        // Keep Space working after a click in either descriptive column.
        list->setCurrentItem(item,0);
        item->setCheckState(0,item->checkState(0)==Qt::Checked?Qt::Unchecked:Qt::Checked);
    });
    connect(list,&QTreeWidget::itemChanged,dialog,[=,this](QTreeWidgetItem *item){
        auto row=static_cast<DriveRow*>(item);
        std::set<Id> hidden;
        for (Id i=0;i<total;++i) if (driveScope && !driveScope->includes(i)) hidden.insert(i);
        for (Id i:row->mounts) {
            if (row->checkState(0)==Qt::Checked) hidden.erase(i);
            else hidden.insert(i);
        }
        if (hidden.size()!=total) showDrives(hidden);
        refresh();
        if (hidden.size()==total) count->setText("Keep at least one mount visible.");
    });
    connect(only,&QPushButton::clicked,dialog,[=,this]{
        auto row=static_cast<DriveRow*>(list->currentItem());
        if (!row) return;
        std::set<Id> hidden;
        for (Id i=0;i<total;++i) hidden.insert(i);
        for (Id i:row->mounts) hidden.erase(i);
        showDrives(hidden);
        refresh();
    });
    connect(invert,&QPushButton::clicked,dialog,[=,this]{
        if (!driveScope) return;
        showDrives({driveScope->mounts.begin(),driveScope->mounts.end()});
        refresh();
    });
    connect(all,&QPushButton::clicked,dialog,[=,this]{
        showDrives({});
        refresh();
    });
    connect(done,&QPushButton::clicked,dialog,&QDialog::accept);
    dialog->resize(qMin(730,width()-48),qMin(212+44*qMin(10,rows),height()-48));
    dialog->open();
    list->setFocus();
}

void Window::showDrives(const std::set<Id> &hidden) {
    if (!report || progress || authorizing || atHome) return;
    cancelSearch();
    auto view=std::make_shared<Navigation>();
    rememberView(*view,true);
    // Follow the map's normal starting level when the number of mounts
    // changes. Keep a folder the user entered if it is still visible.
    if (!view->mapHistory && (!view->mapFolder || (driveScope && driveScope->mounts.size()==1 &&
            view->mapFolder->id==report->items.size()+driveScope->mounts.front()))) {
        view->mapOverview=true;
        view->mapFolder.reset();
    }
    view->driveScope=DriveScope::select(*report,hidden);
    if (view->driveScope && view->volume>=0 && !view->driveScope->includes(view->volume)) view->volume=-1;
    // Drop the old item model immediately. Restore the remaining selection
    // once a potentially large text search finishes on the search worker.
    const bool background=report->items.size()>=8192 || !view->query.isEmpty();
    Navigation::View pending;
    if (background) {
        pending=std::move(view->all);
        view->all={};
        view->rows.driveScope=view->driveScope;
    } else {
        view->rows=ItemModel::collect(*report,view->query,view->filter,view->volume,{},view->driveScope);
    }
    displayReport(*view);
    if (background) {
        view->all=std::move(pending);
        filterItems(std::move(view));
    }
}
}
