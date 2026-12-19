#include "window.hpp"
#include "storage_map.hpp"
#include "dashboard.hpp"
#include "navigation.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeWidget>
#include <cassert>

using namespace lens;
void fixtureChanges(int);
void fixtureRankingSizes(bool);
void fixtureSubvolumes(const char *,const char *);

namespace {
void singleDisk() {
    // Eight mounts on one NVMe. The first Btrfs mount owns the one shared
    // capacity measurement. The EFI partition has independent capacity.
    Report r;
    for (std::string path:{"/boot","/","/srv","/var/tmp","/var/log","/root","/home","/var/cache"}) {
        const Id i=r.volumes.size();
        r.volumes.push_back({50+i,path,i?"/dev/nvme0n1p2":"/dev/nvme0n1p1",i?"btrfs":"vfat",
                             "/@"+path,false,true,i?"Btrfs":"FAT32","nvme0n1"});
        auto &m=r.perVolume.emplace_back();
        m.filesystem=i?1:0;
        m.capacity=i==0?100:i==1?2000:0;
        m.used=i==0?50:i==1?1500:0;
        m.visited=true;
        m.files=i+1;
        m.bytes=100+i;
    }
    r.perVolume[1].skipped=5;
    r.perVolume[6].snapshotBytes=9;
    auto scope=DriveScope::select(r,{0,1,2,3,4,5});
    assert(scope && scope->drives==1 && scope->visibleDrives==1 && scope->splitDrive);
    assert(!scope->partial && scope->snapshots && scope->summary.counts.files==15);
    assert(scope->summary.used==106+107-9 && !scope->summary.capacity);
    auto cards=groupDrives(r,scope.get());
    assert(cards.size()==1 && cards[0].mounts==std::vector<Id>({6,7}));
    assert(cards[0].capacity==2000 && cards[0].used==1500 && cards[0].filtered);
    DriveDashboard dashboard;
    dashboard.setReport(&r,{},"nvme0n1",scope);
    auto rows=dashboard.findChild<QTreeWidget*>("driveMounts");
    assert(rows->topLevelItemCount()==2 && rows->topLevelItem(0)->text(2)=="/home");
    assert(rows->topLevelItem(0)->text(4)==amount(1500)+" / "+amount(2000));
    assert(rows->topLevelItem(1)->text(4)=="Shared with /home");
    auto home=rows->topLevelItem(0);
    rows->header()->sectionClicked(2);
    rows->header()->sectionClicked(2);
    dashboard.setFormat({true});
    assert(home->text(2)=="/home" && home->text(4)==amount(1500,{true})+" / "+amount(2000,{true}));
    rows->header()->sectionClicked(4);
    rows->header()->sectionClicked(4);
    assert(rows->topLevelItem(0)==home && rows->topLevelItem(1)->text(4)=="Shared with /home");
    auto both=DriveScope::select(r,{1,2,3,4,5,6});
    assert(!both->snapshots && groupDrives(r,both.get())[0].capacity==2100);
    r.perVolume[3].alias=true;
    assert(!DriveScope::select(r,{0,1,2,4,5,6,7})->summary.hasUsage());
    assert(!DriveScope::select(r,{none}));
    // A new subvolume can share the old disk, filesystem, path and even ID.
    // Do not silently hide it. Keep the other exclusions after reordering.
    std::swap(r.volumes[2],r.volumes[7]);
    r.volumes[4].root="/@new-log";
    auto next=scope->restored(r);
    assert(next && next->mounts==std::vector<Id>({2,4,6}));
    // If all remaining mounts were hidden, fall back to the full report.
    r.volumes.resize(2);
    r.perVolume.resize(2);
    assert(!scope->restored(r));
}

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
    auto two=DriveScope::select(r,{1});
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
    auto one=DriveScope::select(r,{0,2,3,4});
    assert(one && one->mounts==std::vector<Id>({1}) && one->summary.counts.skipped==6 && one->partial);
    assert(!DriveScope::select(r,{0,1,2,3,4}) && !DriveScope::select(r,{}));
    auto rows=ItemModel::collect(r,"record",ItemModel::Files,-1,{},two);
    assert(rows.roots.size()==120 && rows.apparentRoots.size()==120);
    const auto bytes=4U*435+30*(200+300+400);
    assert(rows.totals.allocated==bytes && rows.totals.apparent==bytes*2);
    assert(ItemModel::collect(r,{},ItemModel::All,-1,{},two).totals.allocated==bytes);
    assert(ItemModel::collect(r,{},ItemModel::All,-1,{},one).totals.allocated==300435);
    assert(ItemModel::collect(r,{},ItemModel::All,1,{},two).roots.empty());
    TreeModel tree(nullptr);
    tree.setReport(&r,SizeMetric::Apparent,true,two);
    assert(tree.rowCount()==4 && !tree.forNode(r.live.files.front()).isValid());
    assert(tree.forNode(r.items.size()+4).row()==3);
    auto index=tree.forNode(two->stats.live.files.front());
    assert(index.isValid() && index.parent().parent().row()==3);
    const QPersistentModelIndex file=index;
    for (int col=0;col<TreeModel::Columns;++col) {
        tree.sortBy(col);
        assert(file.isValid() && file==tree.forNode(index.internalId()));
        for (int row=0;row<tree.rowCount();++row) {
            auto node=tree.index(row,0);
            assert(tree.forNode(node.internalId())==node && two->includes(node.internalId()-r.items.size()));
        }
    }
    MapLevel map;
    map.driveScope=two;
    map.load(&r,false,r.items.size()+1);
    assert(map.parent==none && map.rows.size()==4 && map.total==two->summary.counts.bytes);
    r.targeted=true;
    auto target=DriveScope::select(r,{1});
    assert(!target->summary.capacity && target->summary.used==map.total);
    r.targeted=false;
    // Device names can be reused. Never silently hide a new disk.
    ++r.volumes[1].id;
    assert(!two->restored(r));
    r.volumes[2].drive="sdd";
    auto oneMember=DriveScope::select(r,{0,1,3,4});
    const auto shared=groupDrives(r,oneMember.get());
    assert(shared.size()==1 && shared[0].shared && shared[0].key=="sda + sdd");
    assert(shared[0].used==70 && shared[0].capacity==100 && shared[0].mounts==std::vector<Id>{2});
    auto pool=DriveScope::select(r,{0,2});
    assert(pool && !pool->includes(0) && !pool->includes(2) && pool->includes(3));
    r.perVolume[1].filesystem=none;
    auto incomplete=DriveScope::select(r,{4});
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
    for (Id key:{1,0}) {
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
    singleDisk();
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
    assert(net.contains("visible mounts"));
    preview(w);
    auto comparisonTab=w.findChild<QTabBar*>("changeKind");
    auto driveChart=w.findChild<QTreeWidget*>("summaryDrives");
    auto ageScope=w.findChild<QTabBar*>("fileBreakdown");
    auto ages=w.findChild<QTreeWidget*>("ageChart");
    comparisonTab->setCurrentIndex(2);
    assert(driveChart->topLevelItemCount()==2);
    assert(!button("summaryAdded")->isEnabled() && button("summaryGone")->isEnabled());
    for (int i=0;i<2;++i) assert(!driveChart->topLevelItem(i)->text(0).contains("sdb"));
    tabs->setCurrentIndex(4);
    ageScope->setCurrentIndex(1);
    const int visibleFiles=ages->topLevelItem(0)->text(1).toInt();
    assert(visibleFiles>0 && label("typeTotal")->text().contains(number(visibleFiles)+" files"));
    tabs->setCurrentIndex(5);
    picker=open();
    picker->findChild<QPushButton*>("showAllDrives")->click();
    assert(comparisonTab->currentIndex()==2 && driveChart->topLevelItemCount()==3);
    assert(button("summaryAdded")->isEnabled() && button("summaryGone")->isEnabled());
    assert(!ages->isHidden() && ages->topLevelItem(0)->text(1).toInt()==visibleFiles+2);
    picker->accept();
    preview(w);
    comparisonTab->setCurrentIndex(1);
    ageScope->setCurrentIndex(0);
    assert(changes->rowCount()==6 && label("changeTotal")->toolTip()!=net);
    assert(scans==2 && volumes->currentIndex()==2);

    // Use only the fixture directories. Give eight subvolumes one drive and
    // one filesystem. Both snapshots of Changes must use the same selection.
    inventory.volumes.clear();
    // The temporary test filesystem can update access times on readdir.
    // Let the scanner use O_NOATIME just as on a normal relatime mount.
    for (std::string path:{"Work","Studio","Vault","Backup","Library","Travel","Mount1","Mount2"})
        inventory.volumes.push_back({id,path,"/dev/nvme0n1p2","btrfs","/@"+path,false,false,"Btrfs","nvme0n1"});
    tabs->setCurrentIndex(0);
    w.resize(840,680);
    run(1);
    assert(scans==3 && filter->isVisible() && tree->rowCount()==8);
    auto full=summary->accessibleName();
    auto card=w.findChild<QAbstractButton*>("driveCard0");
    if (!card->isChecked()) card->click();
    auto details=w.findChild<QTreeWidget*>("driveMounts");
    assert(details->topLevelItemCount()==8);
    tabs->setCurrentIndex(3);
    assert(map->model()->rowCount()==8);
    picker=open();
    list=picker->findChild<QTreeWidget*>("visibleDrives");
    auto parent=list->topLevelItem(0);
    auto only=picker->findChild<QPushButton*>("showOnlyDrive");
    auto invert=picker->findChild<QPushButton*>("invertDrives");
    all=picker->findChild<QPushButton*>("showAllDrives");
    assert(list->topLevelItemCount()==1 && parent->isExpanded() && parent->childCount()==8);
    assert(!all->isEnabled() && !invert->isEnabled() && !only->isEnabled());
    assert(!list->horizontalScrollBar()->maximum());
    QTest::keyClick(list,Qt::Key_Down);
    QTest::keyClick(list,Qt::Key_Down);
    assert(list->currentItem()==parent->child(1) && only->isEnabled());
    only->click();
    assert(tree->rowCount()==1 && volumes->count()==2 && filter->text().contains("1/8"));
    assert(parent->checkState(0)==Qt::PartiallyChecked && parent->child(1)->checkState(0)==Qt::Checked);
    assert(!only->isEnabled() && all->isEnabled() && invert->isEnabled());
    assert(summary->accessibleName().contains("Live files and folders") && label("typeTotal")->text().contains("3 files"));
    assert(details->topLevelItemCount()==1 && details->topLevelItem(0)->text(2)=="Studio");
    assert(!details->topLevelItem(0)->text(4).contains("Work"));
    assert(label("mapBreadcrumbs")->accessibleName()=="Studio" && map->model()->rowCount()==3);
    QTest::keyClick(list,Qt::Key_Space);
    assert(tree->rowCount()==1 && parent->child(1)->checkState(0)==Qt::Checked);
    invert->click();
    assert(tree->rowCount()==7 && parent->child(1)->checkState(0)==Qt::Unchecked);
    assert(label("mapBreadcrumbs")->accessibleName()=="Visible mounts" && map->model()->rowCount()==7);
    invert->click();
    assert(tree->rowCount()==1 && parent->child(1)->checkState(0)==Qt::Checked);
    auto childRect=list->visualItemRect(parent->child(0));
    QTest::mouseClick(list->viewport(),Qt::LeftButton,{},childRect.center());
    assert(tree->rowCount()==2 && details->topLevelItemCount()==2 && parent->checkState(0)==Qt::PartiallyChecked);
    assert(label("status")->text().contains("2 of 8 mounts") && filter->toolTip().contains("2 of 8 mounts"));
    assert(parent->text(2)=="121.5 GiB shown" && parent->child(2)->text(2)=="312.8 GiB");
    preview(*picker);
    // A partial parent toggles to all. Hiding the last full group is rejected.
    list->setCurrentItem(parent,0);
    QTest::keyClick(list,Qt::Key_Space);
    assert(tree->rowCount()==8 && summary->accessibleName()==full && !invert->isEnabled());
    toggle(0);
    assert(tree->rowCount()==8 && parent->checkState(0)==Qt::Checked);
    list->setCurrentItem(parent->child(1));
    only->click();
    picker->accept();
    assert(scans==3 && tree->rowCount()==1);
    std::reverse(inventory.volumes.begin(),inventory.volumes.end());
    w.resize(1260,860);
    run(2);
    assert(scans==4 && tree->rowCount()==1 && volumes->itemData(1,Qt::UserRole+1).toInt()==6);
    tabs->setCurrentIndex(5);
    w.findChild<QTabBar*>("changeKind")->setCurrentIndex(1);
    assert(changes->rowCount()==2 && label("changeTotal")->toolTip().contains("visible mounts"));
    for (int i=0;i<changes->rowCount();++i) assert(changes->index(i,0).data(Qt::ToolTipRole).toString().contains("Studio"));
    picker=open();
    picker->findChild<QPushButton*>("invertDrives")->click();
    assert(changes->rowCount()==4);
    picker->findChild<QPushButton*>("showAllDrives")->click();
    assert(scans==4 && changes->rowCount()==6 && tree->rowCount()==8);
    picker->accept();
    inventory.volumes.resize(1);
    run(1);
    assert(filter->isHidden());
    // A partial drive and a second drive. Invert works on individual
    // mounts and a parent shortcut includes every child, even if folded.
    inventory.volumes.push_back({id,"Work","/dev/nvme0n1p2","btrfs","/@Work",false,false,"Btrfs","nvme0n1"});
    inventory.volumes.push_back({id,"Vault","/dev/sdb1","btrfs","/",true,false,"Btrfs","sdb"});
    run(1);
    picker=open();
    list=picker->findChild<QTreeWidget*>("visibleDrives");
    parent=list->topLevelItem(0);
    assert(list->topLevelItemCount()==2 && parent->childCount()==2 && parent->isExpanded());
    auto work=parent->child(1);
    list->setCurrentItem(work);
    auto headings=list->header();
    for (int col:{0,0,1,2}) {
        QTest::mouseClick(headings->viewport(),Qt::LeftButton,{},
                          {headings->sectionViewportPosition(col)+10,headings->height()/2});
        assert(list->currentItem()==work && work->parent()==parent && parent->isExpanded());
        assert(tree->rowCount()==3 && work->checkState(0)==Qt::Checked);
    }
    QTest::keyClick(list,Qt::Key_Space);
    assert(tree->rowCount()==2 && parent->checkState(0)==Qt::PartiallyChecked && work->checkState(0)==Qt::Unchecked);
    list->setCurrentItem(parent);
    QTest::keyClick(list,Qt::Key_Left);
    assert(!parent->isExpanded() && tree->rowCount()==2);
    picker->findChild<QPushButton*>("showOnlyDrive")->click();
    assert(tree->rowCount()==2 && parent->checkState(0)==Qt::Checked && filter->text().contains("1/2"));
    picker->findChild<QPushButton*>("invertDrives")->click();
    assert(tree->rowCount()==1 && parent->checkState(0)==Qt::Unchecked && scans==6);
    picker->accept();
    // A new member of a hidden group starts visible.
    inventory.volumes.push_back({id,"Studio","/dev/nvme0n1p2","btrfs","/@Studio",false,false,"Btrfs","nvme0n1"});
    run(2);
    assert(scans==7 && tree->rowCount()==2 && volumes->count()==3);
    assert(volumes->itemData(1,Qt::UserRole+1).toInt()==2 && volumes->itemData(2,Qt::UserRole+1).toInt()==3);
    fixtureChanges(0);
}
