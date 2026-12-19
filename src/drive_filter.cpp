#include "window.hpp"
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
}

void Window::chooseDrives() {
    if (progress || authorizing || atHome || !report || driveCount<2 || report->totalsOnly()) return;
    const auto groups=groupDrives(*report);
    auto dialog=new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("driveFilterDialog");
    dialog->setWindowTitle("DiskLens · Visible drives");
    auto layout=new QVBoxLayout(dialog);
    layout->setContentsMargins(20,18,20,18);
    layout->setSpacing(12);
    auto top=new QHBoxLayout;
    auto heading=new QLabel("Drives in results");
    heading->setObjectName("heading");
    top->addWidget(heading);
    top->addStretch();
    auto count=new QLabel;
    count->setObjectName("visibleDriveCount");
    top->addWidget(count);
    layout->addLayout(top);
    auto help=new QLabel("Select a drive to show or hide it across all results tabs. Rescan still uses the full scan target.");
    help->setObjectName("subtle");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto list=new QTreeWidget;
    list->setObjectName("visibleDrives");
    list->setAccessibleName("Drives shown in results");
    list->setAccessibleDescription("Use the arrow keys to move and Space to toggle a drive. Keep at least one drive visible.");
    list->setColumnCount(3);
    list->setHeaderLabels({"Drive","Connection","Mount points"});
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setAlternatingRowColors(true);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setItemDelegate(new DriveDelegate(list));
    list->setTextElideMode(Qt::ElideMiddle);
    list->setCursor(Qt::PointingHandCursor);
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(QHeaderView::Stretch);
    list->header()->setSectionResizeMode(1,QHeaderView::ResizeToContents);
    for (const auto &g:groups) {
        auto item=new QTreeWidgetItem(list);
        const auto &first=report->volumes[g.mounts.front()];
        auto name=display(g.key);
        if (!g.shared && !first.hardware.model.empty()) name+="  ·  "+display(first.hardware.model);
        const auto connection=g.shared?"Shared pool":g.external && g.internal?"Mixed":g.external?"External":"Internal";
        QStringList mounts;
        for (Id m:g.mounts) mounts<<display(report->scanRoot(m));
        item->setText(0,name);
        item->setIcon(0,icon(Symbol::Disk,g.external?&Palette::snapshot:&Palette::drive));
        item->setData(0,Qt::UserRole,QByteArray::fromStdString(g.key));
        item->setCheckState(0,driveScope && driveScope->hidden.contains(g.key)?Qt::Unchecked:Qt::Checked);
        item->setText(1,connection);
        item->setText(2,mounts.size()>1?mounts.front()+"  + "+number(mounts.size()-1):mounts.front());
        auto info=name+"  ·  "+connection+"\n"+mounts.join("\n");
        if (g.shared) info+="\nThis shared filesystem is counted once. Its member devices stay together.";
        auto tip="<qt>"+info.toHtmlEscaped().replace("\n","<br>")+"</qt>";
        for (int i=0;i<3;++i) item->setToolTip(i,tip);
    }
    list->setCurrentItem(list->topLevelItem(0));
    layout->addWidget(list,1);
    auto actions=new QHBoxLayout;
    auto all=new QPushButton("Show all");
    all->setObjectName("showAllDrives");
    all->setAutoDefault(false);
    actions->addWidget(all);
    actions->addStretch();
    auto note=new QLabel;
    note->setObjectName("subtle");
    actions->addWidget(note);
    auto done=new QPushButton("Done");
    done->setObjectName("driveFilterDone");
    done->setDefault(true);
    actions->addWidget(done);
    layout->addLayout(actions);

    auto refresh=[=,this]{
        const auto visible=driveCount-(driveScope?driveScope->hidden.size():0);
        count->setText(QString("%1 of %2 visible").arg(visible).arg(driveCount));
        note->setText(visible==1?"Keep one drive visible.":"");
        all->setEnabled(bool(driveScope));
    };
    refresh();
    connect(list,&QTreeWidget::itemClicked,dialog,[list](QTreeWidgetItem *item){
        // Keep Space working after a click in either descriptive column.
        list->setCurrentItem(item,0);
        item->setCheckState(0,item->checkState(0)==Qt::Checked?Qt::Unchecked:Qt::Checked);
    });
    connect(list,&QTreeWidget::itemChanged,dialog,[=,this](QTreeWidgetItem *item){
        auto hidden=driveScope?driveScope->hidden:std::set<std::string>{};
        const auto key=item->data(0,Qt::UserRole).toByteArray().toStdString();
        if (item->checkState(0)==Qt::Checked) hidden.erase(key);
        else hidden.insert(key);
        if (hidden.size()==driveCount) {
            QSignalBlocker block(list);
            item->setCheckState(0,Qt::Checked);
            return;
        }
        showDrives(hidden);
        refresh();
    });
    connect(all,&QPushButton::clicked,dialog,[=,this]{
        QSignalBlocker block(list);
        for (int i=0;i<list->topLevelItemCount();++i) list->topLevelItem(i)->setCheckState(0,Qt::Checked);
        showDrives({});
        refresh();
    });
    connect(done,&QPushButton::clicked,dialog,&QDialog::accept);
    dialog->resize(qMin(680,width()-48),qMin(212+44*qMin(8,int(groups.size())),height()-48));
    dialog->open();
    list->setFocus();
}

void Window::showDrives(const std::set<std::string> &hidden) {
    if (!report || progress || authorizing || atHome) return;
    cancelSearch();
    auto view=std::make_shared<Navigation>();
    rememberView(*view,true);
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
