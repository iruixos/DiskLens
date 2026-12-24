#include "chooser.hpp"
#include "column_table.hpp"
#include "background.hpp"
#include "desktop.hpp"
#include "folders.hpp"
#include "theme.hpp"
#include "widgets.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace lens {
QString scopeName(const Selection &selection) {
    const auto &target=selection.target;
    if (target.all()) return selection.external?"Internal and external drives":"Internal drives only";
    if (!target.folder.empty()) return "Folder  ·  "+display(target.folder);
    QStringList mounts;
    for (const auto &mount:target.mounts) mounts<<display(mount.path);
    return (mounts.size()==1?"Mount  ·  ":QString("%1 mounts  ·  ").arg(mounts.size()))+mounts.join("   ");
}

namespace {
QLabel *note(const QString &text,const char *style="subtle") {
    auto label=new QLabel(text);
    label->setObjectName(style);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}
}

std::optional<Selection> chooseTarget(QWidget *parent,const std::function<Inventory()> &provider,
                                      const Selection &active,bool admin,std::shared_ptr<const Report> previous) {
    auto inventory=std::make_shared<Inventory>();
    auto &devices=*inventory;
    QDialog dialog(parent);
    dialog.setObjectName("targetDialog");
    dialog.setWindowTitle("Choose scan target");
    dialog.resize(670,540);
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(22,18,22,18);
    layout->setSpacing(12);
    layout->addWidget(note(admin?"Choose an administrator scan target":"What would you like to scan?","heading"));
    auto tabs=new QTabBar;
    tabs->setObjectName("targetTabs");
    tabs->setDrawBase(false);
    enum { All, Mounts, Home, Folder };
    tabs->addTab("All drives");
    tabs->addTab("Drives && mounts");
    tabs->addTab("Home");
    tabs->addTab("Folder");
    layout->addWidget(tabs);
    auto pages=new QStackedWidget;
    layout->addWidget(pages,1);
    auto panel=[&] {
        auto frame=new QFrame;
        frame->setObjectName("card");
        auto box=new QVBoxLayout(frame);
        box->setContentsMargins(16,14,16,14);
        box->setSpacing(10);
        pages->addWidget(frame);
        return box;
    };
    auto all=panel();
    all->addWidget(note("All mounted internal drives","heading"));
    all->addWidget(note("Scan each supported local mount. Enable external drives below to include removable storage."));
    all->addStretch();
    auto selected=panel();
    selected->addWidget(note("Check a drive to select its mounts, or pick individual mount points."));
    auto list=new ColumnTable;
    list->setObjectName("targetMounts");
    list->setHeaderLabels({"Drive / mount point","Format","Location"});
    list->header()->setSectionResizeMode(0,QHeaderView::Stretch);
    list->header()->setStretchLastSection(false);
    list->setColumnWidth(1,128);
    list->setColumnWidth(2,108);
    list->setUniformRowHeights(true);
    list->setTextElideMode(Qt::ElideMiddle);
    selected->addWidget(list);
    auto home=panel();
    home->addWidget(note("My home folder","heading"));
    const auto homePath=QString::fromStdString(Desktop::homePath());
    home->addWidget(note(homePath));
    home->addWidget(note("Scan the contents of your home folder on its own mount. Separately mounted folders stay outside this scan."));
    home->addStretch();
    auto folder=panel();
    folder->addWidget(note("Enter a path on a local mount. Symbolic links and nested mounts are excluded."));
    auto path=new QLineEdit(display(active.target.folder));
    path->setClearButtonEnabled(true);
    path->setPlaceholderText("Full path or ~/Games");
    path->setAccessibleName("Folder path");
    path->setObjectName("targetPath");
    folder->addWidget(path);
    std::optional<MountRef> pickedMount;
    std::string pickedPath=active.target.folder;
    if (!pickedPath.empty()) pickedMount=active.target.mounts.front();
    folder->addWidget(note("Expand a folder to browse. Clear the path to see all available mounts."));
    FolderBrowser *browser=nullptr;
    auto external=new QCheckBox("Include external drives");
    external->setObjectName("targetExternal");
    external->setChecked(active.external);
    layout->addWidget(external);
    auto status=note("Looking for mounted drives…");
    status->setObjectName("targetMessage");
    layout->addWidget(status);
    auto actions=new QHBoxLayout;
    actions->addStretch();
    auto cancel=new QPushButton("Cancel");
    cancel->setAutoDefault(false);
    actions->addWidget(cancel);
    auto run=new QPushButton(admin?"Scan as admin":"Start scan");
    run->setObjectName("startTarget");
    run->setDefault(true);
    run->setEnabled(false);
    actions->addWidget(run);
    layout->addLayout(actions);
    std::optional<Selection> result;
    std::vector<QTreeWidgetItem*> rows;
    auto notice=[&](QString text,bool warning=false){
        status->setText(text);
        status->setStyleSheet("color:"+(warning?colors.warning:colors.muted).name());
    };
    auto resetNotice=[&] {
        if (run->isEnabled())
            notice(admin?"Read-only. Each administrator scan needs fresh authorization.":
                         "Read-only. Your choice lasts for this session.");
    };
    auto refresh=[&] {
        for (size_t i=0;i<rows.size();++i) {
            auto row=rows[i];
            const bool disabled=devices.volumes[i].external && !external->isChecked();
            if (disabled) row->setCheckState(0,Qt::Unchecked);
            row->setDisabled(disabled);
        }
        for (int i=0;i<list->topLevelItemCount();++i) {
            auto group=list->topLevelItem(i);
            group->setDisabled(group->data(0,Qt::UserRole).toBool() && !external->isChecked());
        }
        resetNotice();
    };
    auto folderTarget=[&](bool myHome) {
        auto text=myHome?homePath:path->text();
        if (myHome || text=="~" || text.startsWith("~/")) {
            if (!homePath.startsWith('/') || homePath=="/") throw TargetError("Home is unavailable. Enter a folder path instead.");
            if (!myHome) text=homePath+text.mid(1);
        }
        const auto raw=(!myHome && pickedMount)?pickedPath:text.toUtf8().toStdString();
        if (raw.empty()) throw TargetError("Choose a folder or enter its full path.");
        auto target=ScanTarget::forFolder(devices,raw,external->isChecked());
        if (!myHome && pickedMount && *pickedMount!=target.mounts.front())
            throw TargetError("That mount changed. Choose a current path.");
        return target;
    };
    auto showLocation=[&](bool expand=false) {
        if (!browser || !run->isEnabled()) return;
        const bool include=external->isChecked();
        if (path->text().isEmpty()) return browser->browse(include);
        try {browser->browse(include,folderTarget(false),expand);}
        catch (const TargetError &e) {
            browser->browse(include);
            notice(display(e.what()),true);
        }
    };
    bool edited=false,selecting=false;
    QObject::connect(path,&QLineEdit::textChanged,&dialog,[&] {
        if (selecting) return;
        pickedMount.reset();
        pickedPath.clear();
        edited=!path->text().isEmpty();
        if (browser) browser->clearSelection();
        resetNotice();
        if (!edited) showLocation();
    });
    QObject::connect(path,&QLineEdit::editingFinished,&dialog,[&] {
        if (!edited || tabs->currentIndex()!=Folder) return;
        edited=false;
        showLocation(true);
    },Qt::QueuedConnection);
    QObject::connect(external,&QCheckBox::toggled,&dialog,[&] {
        refresh();
        showLocation();
    });
    QObject::connect(tabs,&QTabBar::currentChanged,&dialog,[&](int tab){
        pages->setCurrentIndex(tab);
        refresh();
        if (tab!=Folder) return;
        if (!browser) {
            browser=new FolderBrowser(inventory,admin?previous:nullptr);
            folder->addWidget(browser,1);
            // Tab can move the focus rectangle onto a row. Only an actual
            // selection should replace the path the user just edited.
            QObject::connect(browser,&QTreeWidget::itemSelectionChanged,&dialog,[&] {
                auto selected=browser->selectedItems();
                if (selected.isEmpty()) return;
                pickedPath=browser->pathOf(selected.front());
                pickedMount.emplace(browser->mountOf(selected.front()));
                edited=false;
                selecting=true;
                path->setText(display(pickedPath));
                selecting=false;
                resetNotice();
            });
            showLocation();
        }
        path->setFocus();
    });
    if (!active.target.all())
        tabs->setCurrentIndex(active.target.folder.empty()?Mounts:QString::fromUtf8(active.target.folder)==homePath?Home:Folder);
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(run,&QPushButton::clicked,&dialog,[&] {
        Selection next{{},external->isChecked()};
        try {
            if (tabs->currentIndex()==Mounts) {
                for (size_t i=0;i<rows.size();++i)
                    if (!rows[i]->isDisabled() && rows[i]->checkState(0)==Qt::Checked)
                        next.target.mounts.emplace_back(devices.volumes[i]);
                if (next.target.mounts.empty()) throw TargetError("Select at least one drive or mount point.");
            } else if (tabs->currentIndex()!=All) {
                next.target=folderTarget(tabs->currentIndex()==Home);
            }
            if (!next.target.all()) {
                const auto selected=next.target.select(devices,next.external);
                next.external=std::any_of(selected.volumes.begin(),selected.volumes.end(),
                                          [](const auto &m){return m.external;});
                if (admin) next.target.encode();
            }
        } catch (const TargetError &e) {
            notice(display(e.what()),true);
            return;
        }
        result=std::move(next);
        dialog.accept();
    });
    // Discovery lists the mounts. Only explicit browsing reads individual
    // directories. A confirmed scan always takes a fresh inventory.
    readAsync<ReadQueue::Storage>(&dialog,[provider] {
        Inventory found;
        QString error;
        try {found=provider();}
        catch (const std::exception &e) {error=display(e.what());}
        return std::make_pair(std::move(found),error);
    },[&](auto reply) {
        auto &[found,error]=reply;
        if (!error.isEmpty()) {notice(error,true);return;}
        devices=std::move(found);
        QMap<QPair<QString,bool>,QTreeWidgetItem*> groups;
        for (const auto &v:devices.volumes) {
            auto key=qMakePair(driveName(v),v.external);
            auto &group=groups[key];
            if (!group) {
                group=new ColumnItem(list,{key.first,{},v.external?"External":"Internal"});
                group->setData(0,Qt::UserRole,v.external);
                group->setIcon(0,icon(Symbol::Disk,driveTint(v)));
                group->setFlags(group->flags()|Qt::ItemIsAutoTristate|Qt::ItemIsUserCheckable);
                group->setExpanded(true);
            }
            auto row=new ColumnItem(group,{display(v.path),formatName(v)});
            row->setToolTip(0,mountInfo(v));
            const auto &refs=active.target.mounts;
            row->setCheckState(0,std::find(refs.begin(),refs.end(),MountRef(v))!=refs.end()?Qt::Checked:Qt::Unchecked);
            rows.push_back(row);
        }
        list->applyOrder();
        run->setEnabled(true);
        refresh();
        showLocation();
    });
    dialog.exec();
    return result;
}
}
