#include "window.hpp"
#include "storage_map.hpp"
#include "dashboard.hpp"
#include "navigation.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QTabBar>
#include <QTest>
#include <QTreeWidget>
#include <cassert>

using namespace lens;
void fixtureChanges(int);
void fixtureRankingSizes(bool);
void fixtureSubvolumes(const char *,const char *);

namespace {
void sharedDrives() {
    Report r;
    r.volumes={{1,"/","/dev/sda1","btrfs","/",false,true,"Btrfs","sda"},
               {2,"/media","/dev/sdb1","ext4","/",true,true,"ext4","sdb"},
               {3,"/home","/dev/sda1","btrfs","/@home",false,true,"Btrfs","sda"},
               {4,"/boot","/dev/sda2","vfat","/",false,true,"FAT32","sda"},
               {5,"/work","/dev/sdc1","ext4","/",false,true,"ext4","sdc"}};
    r.perVolume.resize(5);
    for (Id i=0;i<5;++i) {
        auto &v=r.perVolume[i];
        v.visited=true;
        v.filesystem=i==2?0:i;
        v.used=i==2?0:70;
        v.capacity=i==2?0:100;
        auto root=r.add(r.volumes[i].path,none,i,0,Root|Directory,0,0);
        auto dir=r.add("Docs",root,i,0,Directory,0,0);
        for (Id j=0;j<30;++j) {
            const auto size=i==1?10000+j:100*i+j;
            r.add("record-"+std::to_string(j)+".pdf",dir,i,size,0,0,size*2);
            v.bytes+=size;
            ++v.files;
        }
        v.dirs=1;
    }
    r.perVolume[1].skipped=6;
    Progress p;
    rankMetadata(r,p,{});
    for (auto id:r.live.files) assert(r.items[id].volume==1);
    auto two=DriveScope::select(r,{"sdb"});
    assert(two && two->drives==3 && two->mounts==std::vector<Id>({0,2,3,4}));
    assert(two->summary.counts.files==120 && two->summary.counts.dirs==4 && !two->summary.counts.skipped);
    assert(two->summary.capacity==300 && two->summary.used==210);
    assert(two->stats.fileTypes.scopes[0][unsigned(FileType::Documents)].files==120);
    for (auto by:{SizeMetric::Allocated,SizeMetric::Apparent}) {
        const auto &leaders=two->stats.ranking(false,by);
        assert(leaders.files.size()==maxRanks && leaders.direct.size()==4 && leaders.dirs.size()==4);
        assert(leaders.independent.size()==4);
        for (auto id:leaders.files) assert(r.items[id].volume==4);
        for (auto folder:leaders.direct) assert(r.items[folder.id].volume!=1);
    }
    auto one=DriveScope::select(r,{"sda","sdc"});
    assert(one && one->mounts==std::vector<Id>({1}) && one->summary.counts.skipped==6 && one->partial);
    assert(!DriveScope::select(r,{"sda","sdb","sdc"}) && !DriveScope::select(r,{}));
    auto rows=ItemModel::collect(r,"record",ItemModel::Files,-1,{},two);
    assert(rows.roots.size()==120 && rows.apparentRoots.size()==120);
    assert(ItemModel::collect(r,{},ItemModel::All,1,{},two).roots.empty());
    TreeModel tree(nullptr);
    tree.setReport(&r,SizeMetric::Apparent,true,two);
    assert(tree.rowCount()==4 && !tree.forNode(r.live.files.front()).isValid());
    assert(tree.forNode(r.items.size()+4).row()==3);
    auto index=tree.forNode(two->stats.live.files.front());
    assert(index.isValid() && index.parent().parent().row()==3);
    MapLevel map;
    map.driveScope=two;
    map.load(&r,false,r.items.size()+1);
    assert(map.parent==none && map.rows.size()==4 && map.total==two->summary.counts.bytes);
    r.targeted=true;
    auto target=DriveScope::select(r,{"sdb"});
    assert(!target->summary.capacity && target->summary.used==map.total);
    r.targeted=false;
    // Device names can be reused. Never silently hide a new disk.
    ++r.volumes[1].id;
    assert(!DriveScope::select(r,two->hidden,two.get()));
    r.volumes[2].drive="sdd";
    auto pool=DriveScope::select(r,{"sda + sdd"});
    assert(pool && !pool->includes(0) && !pool->includes(2) && pool->includes(3));
    r.perVolume[1].filesystem=none;
    auto incomplete=DriveScope::select(r,{"sdc"});
    assert(incomplete->summary.partialUsage && incomplete->summary.capacity==200);
}

void condensed(Inventory inventory) {
    inventory.volumes[0].path="Rank stress";
    inventory.volumes[1].path="Rankings";
    fixtureSubvolumes("Rank stress/History","Rank stress/Collection");
    fixtureRankingSizes(true);
    Progress full,small;
    full.includeSnapshots=small.includeSnapshots=true;
    small.budget=8192;
    auto expected=scan(inventory,true,full,{});
    auto compact=scan(inventory,true,small,{});
    fixtureRankingSizes(false);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
    assert(compact.condensed() && compact.collectedByMount);
    for (auto key:{"sdb","nvme0n1"}) {
        auto all=DriveScope::select(expected,{key}),some=DriveScope::select(compact,{key});
        assert(some && all && some->mounts.size()==1 && !some->limitedDirect);
        assert(some->stats.fileTypes.scopes==all->stats.fileTypes.scopes);
        assert(some->snapshots==(some->mounts.front()==0));
        MapLevel level;
        level.driveScope=some;
        level.load(&compact,true,none);
        assert(level.total==compact.perVolume[some->mounts.front()].snapshotBytes);
        for (auto root:level.rows) if (root!=none) assert(some->contains(compact,root));
        for (auto by:{SizeMetric::Allocated,SizeMetric::Apparent}) for (bool history:{false,true}) {
            auto &want=all->stats.ranking(history,by);
            auto &got=some->stats.ranking(history,by);
            for (auto lists:{std::pair(&want.files,&got.files),std::pair(&want.dirs,&got.dirs),
                             std::pair(&want.independent,&got.independent)}) {
                assert(lists.first->size()==lists.second->size());
                for (size_t n=0;n<lists.first->size();++n)
                    assert(expected.path(lists.first->at(n))==compact.path(lists.second->at(n)));
            }
            assert(want.direct.size()==got.direct.size());
            for (size_t n=0;n<want.direct.size();++n) {
                assert(expected.path(want.direct[n].id)==compact.path(got.direct[n].id));
                assert(want.direct[n].bytes==got.direct[n].bytes);
            }
        }
    }
}
}

void testDrives(const Inventory &drives,void (*preview)(QWidget &)) {
    sharedDrives();
    condensed(drives);
    const auto id=drives.volumes[0].id;
    Inventory inventory{{
        {id,"Work","/dev/nvme0n1p1","btrfs","/",false,false,"Btrfs","nvme0n1"},
        {id,"Studio","/dev/nvme1n1p1","btrfs","/",false,false,"Btrfs","nvme1n1"},
        {id,"Vault","/dev/sdb1","btrfs","/",true,false,"Btrfs","sdb"}}};
    inventory.volumes[0].hardware={"Work","NVMe SSD","nvme0n1p1"};
    inventory.volumes[1].hardware={"Studio","NVMe SSD","nvme1n1p1"};
    inventory.volumes[2].hardware={"Vault","USB SSD","sdb1"};
    std::atomic<unsigned> scans=0;
    Window w(nullptr,[&]{++scans;return inventory;});
    w.resize(1440,930);
    w.show();
    auto button=[&](const char *name){return w.findChild<QPushButton*>(name);};
    auto label=[&](const char *name){return w.findChild<QLabel*>(name);};
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto tree=w.findChild<QTreeView*>("tree")->model();
    auto items=w.findChild<QTreeView*>("items")->model();
    auto volumes=w.findChild<QComboBox*>("volumes");
    auto map=w.findChild<QListView*>("mapList");
    auto search=w.findChild<QLineEdit*>("search");
    auto summary=w.findChild<QWidget*>("summary");
    auto filter=button("driveFilter");
    QAbstractItemModelTester trees(tree,QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester allItems(items,QAbstractItemModelTester::FailureReportingMode::Fatal);
    assert(filter->isHidden());
    w.findChild<QCheckBox*>("external")->setChecked(true);
    auto run=[&](int pass){
        fixtureChanges(pass);
        button("scan")->click();
        assert(filter->isHidden());
        assert(QTest::qWaitFor([&]{return button("details")->isEnabled();},6000));
        QApplication::processEvents();
    };
    run(1);
    assert(scans==1 && filter->isVisible() && tree->rowCount()==3 && volumes->count()==4);
    auto original=summary->accessibleName();
    assert(original.contains("7 files") && label("typeTotal")->text().contains("7 files"));
    assert(w.findChild<QWidget*>("file1")->accessibleName().contains("Game library.dat"));
    tabs->setCurrentIndex(3);
    assert(map->model()->rowCount()==3 && map->currentIndex().data()=="Vault");
    QTest::keyClick(map,Qt::Key_Return);
    assert(label("mapBreadcrumbs")->accessibleName()=="Vault");
    volumes->setCurrentIndex(3);
    auto open=[&]{
        filter->click();
        QApplication::processEvents();
        auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->objectName()=="driveFilterDialog");
        assert(dialog->width()<w.width() && dialog->height()<w.height());
        return dialog;
    };
    auto picker=open();
    auto list=picker->findChild<QTreeWidget*>("visibleDrives");
    auto toggle=[&](int i){
        auto rect=list->visualItemRect(list->topLevelItem(i));
        QTest::mouseClick(list->viewport(),Qt::LeftButton,{},rect.center());
        QApplication::processEvents();
    };
    assert(list->topLevelItemCount()==3);
    toggle(2);
    assert(list->topLevelItem(2)->checkState(0)==Qt::Unchecked);
    QTest::keyClick(list,Qt::Key_Space);
    assert(list->topLevelItem(2)->checkState(0)==Qt::Checked && tree->rowCount()==3);
    QTest::keyClick(list,Qt::Key_Space);
    assert(scans==1 && filter->text().contains("2/3") && label("status")->text().contains("2 of 3"));
    assert(map->model()->rowCount()==2 && label("mapBreadcrumbs")->accessibleName()=="Visible mounts");
    assert(volumes->currentIndex()==0 && volumes->count()==3);
    assert(tree->rowCount()==2 && items->rowCount()==6);
    assert(summary->accessibleName().contains("6 files") && label("typeTotal")->text().contains("6 files"));
    assert(!w.findChild<QWidget*>("file1")->accessibleName().contains("Vault"));
    preview(*picker);
    picker->findChild<QPushButton*>("driveFilterDone")->click();
    tabs->setCurrentIndex(0);
    preview(w);
    w.resize(840,680);
    QApplication::processEvents();
    assert(w.width()==840 && filter->isVisible() && filter->text().contains("2/3"));
    assert(tabs->rect().contains(tabs->tabRect(5)));
    assert(!w.findChild<QCheckBox*>("external")->text().isEmpty());
    assert(button("settings")->geometry().right()<w.width());
    tabs->setCurrentIndex(1);
    preview(w);
    w.resize(1260,860);
    button("home")->click();
    assert(filter->isHidden());
    button("backToResults")->click();
    assert(filter->isVisible() && tree->rowCount()==2);
    tabs->setCurrentIndex(2);
    search->setText("library");
    assert(QTest::qWaitFor([&]{return !label("matches")->text().contains("Searching") && !items->rowCount();}));
    picker=open();
    list=picker->findChild<QTreeWidget*>("visibleDrives");
    auto all=picker->findChild<QPushButton*>("showAllDrives");
    all->click();
    assert(summary->accessibleName()==original && tree->rowCount()==3);
    assert(QTest::qWaitFor([&]{return items->rowCount()==1;}));
    assert(search->text()=="library" && scans==1);
    list->setCurrentItem(list->topLevelItem(0),0);
    QTest::keyClick(list,Qt::Key_Space);
    assert(tree->rowCount()==2 && volumes->itemData(1,Qt::UserRole+1).toInt()==1);
    toggle(1);
    toggle(2);
    assert(tree->rowCount()==1 && list->topLevelItem(2)->checkState(0)==Qt::Checked);
    all->click();
    toggle(2);
    QTest::keyClick(picker,Qt::Key_Escape);
    assert(scans==1 && QTest::qWaitFor([&]{return !items->rowCount() && label("matches")->text().contains("0 results");}));
    search->clear();
    std::reverse(inventory.volumes.begin(),inventory.volumes.end());
    run(2);
    assert(scans==2 && tree->rowCount()==2 && volumes->count()==3);
    assert(volumes->itemData(1,Qt::UserRole+1).toInt()==1 && volumes->itemData(2,Qt::UserRole+1).toInt()==2);
    volumes->setCurrentIndex(1);
    assert(items->rowCount()==3 && items->index(0,ItemModel::Drive).data().toString().contains("Studio"));
    tabs->setCurrentIndex(5);
    w.findChild<QTabBar*>("changeKind")->setCurrentIndex(1);
    auto changes=w.findChild<QTreeView*>("changeTable")->model();
    assert(changes->rowCount()==4);
    for (int i=0;i<changes->rowCount();++i) assert(!changes->index(i,0).data(Qt::ToolTipRole).toString().contains("Vault"));
    auto net=label("changeTotal")->toolTip();
    assert(net.contains("visible drives"));
    preview(w);
    picker=open();
    picker->findChild<QPushButton*>("showAllDrives")->click();
    assert(changes->rowCount()==6 && label("changeTotal")->toolTip()!=net);
    assert(scans==2 && volumes->currentIndex()==2);
    picker->accept();
    fixtureChanges(0);
}
