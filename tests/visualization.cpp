// Exercise both views using the same reports and filesystem fixtures as the UI tests.
#include "dashboard.hpp"
#include "storage_map.hpp"
#include "window.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDBusMessage>
#include <QDir>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeWidget>
#include <QUrl>
#include <cassert>
#include <set>

using namespace lens;

void verifyMapTotals(const Report &r) {
    // Walk every level. Each accessible branch appears once, including
    // independent snapshots nested in other snapshots and compacted folders.
    std::set<Id> emitted;
    for (bool history:{false,true}) {
        std::vector<Id> stack{none};
        uint64_t leaves=0;
        const uint64_t expected=history?r.total.bytes-r.liveBytes():r.liveBytes();
        MapLevel level;
        while (!stack.empty()) {
            auto current=stack.back();
            stack.pop_back();
            level.load(&r,history,current);
            assert(level.total==(current==none?expected:level.size(current)));
            uint64_t sum=0,previous=UINT64_MAX;
            for (auto id:level.rows) {
                const auto bytes=level.size(id);
                assert(bytes<=previous);
                previous=bytes;
                sum+=bytes;
                if (id!=none) {
                    assert(emitted.insert(id).second);
                    assert(level.up(id)==current);
                    if (id<r.items.size()) {
                        const auto &e=r.items[id];
                        assert(e.has(InSnapshot)==history && !e.has(Duplicate));
                    }
                }
                if (level.branch(id)) stack.push_back(id);
                else leaves+=bytes;
            }
            assert(sum==level.total);
        }
        assert(leaves==expected);
    }
    for (auto id:r.order) if (!r.items[id].has(Duplicate)) assert(emitted.contains(id));
}

namespace {
void allocations() {
    Report r;
    r.volumes={{1,"/","/dev/sda1","btrfs","/"}};
    r.perVolume.resize(1);
    auto &mount=r.perVolume.front();
    mount.visited=true;
    mount.bytes=r.total.bytes=198;
    mount.snapshotBytes=108;
    mount.snapshotsIncluded=3;
    mount.hiddenFiles=1;
    r.includeSnapshots=true;
    const Id root=r.add("/",none,0,0,Root|Directory);
    auto folder=r.add("<Media> & notes",root,0,30,Directory|Condensed);
    r.add("Live",folder,0,60,0);
    r.add("Second reference",folder,0,60,Duplicate);
    auto one=r.add("old1",folder,0,0,SnapshotRoot|InSnapshot|Directory);
    r.add("older",one,0,65,InSnapshot);
    auto two=r.add("old2",one,0,1,SnapshotRoot|InSnapshot|Directory);
    r.add("older",two,0,36,InSnapshot);
    Progress p;
    rankMetadata(r,p,{});
    verifyMapTotals(r);
    MapLevel level;
    level.load(&r,true,none);
    assert(level.rows==std::vector<Id>({one,two,none}) && level.remainder==6);
    level.load(&r,false,folder);
    assert(level.total==90 && level.remainder==30 && level.rows.size()==2);
    assert(level.name(none).contains("Unlisted"));
    level.load(&r,true,two);
    assert(level.remainder==1 && level.name(none)=="Directory blocks");
    StorageMap map;
    map.resize(800,330);
    map.setReport(&r,{},true,false,folder);
    auto list=map.findChild<QListView*>("mapList");
    assert(!list->model()->rowCount()); // An unopened tab has no extra rows.
    map.setReport(nullptr,{});
    map.show();
    QApplication::processEvents();
    assert(!list->model()->rowCount() && map.parentId()==none);
    map.setReport(&r,{},true,false,folder);
    auto trail=map.findChild<QLabel*>("mapBreadcrumbs");
    assert(trail->text().contains("&lt;Media&gt; &amp; notes") && !trail->text().contains("<Media>"));
    list->setCurrentIndex(list->model()->index(1,0));
    assert(!map.findChild<QPushButton*>("mapOpen")->isEnabled());
    assert(!map.findChild<QPushButton*>("mapTree")->isEnabled());
    map.setReport(nullptr,{});
    r.total.files=4;
    r.discardIndex();
    level.load(&r,false,none);
    assert(level.rows.empty() && !level.total && r.snapshotRoots.empty());
    map.setReport(&r,{});
    assert(!list->model()->rowCount() && map.findChild<QLabel*>("mapTotal")->text().isEmpty());
}

void missingAllocations() {
    // Tree and map must distinguish a measured empty mount from one skipped
    // before any entries were counted.
    Report r;
    r.volumes={{1,"/private","/dev/sda1","ext4","/"}};
    r.perVolume.resize(1);
    r.perVolume[0].visited=true;
    r.perVolume[0].skipped=r.total.skipped=1;
    StorageMap map;
    map.resize(800,340);
    map.show();
    auto list=map.findChild<QListView*>("mapList");
    auto details=map.findChild<QLabel*>("mapDetails");
    auto total=map.findChild<QLabel*>("mapTotal");
    auto up=map.findChild<QPushButton*>("mapBack");
    auto compare=[&]{
        TreeModel tree(nullptr);
        tree.setReport(&r);
        assert(tree.index(0,TreeModel::Size).data()=="—");
        map.setReport(&r,{});
        QApplication::processEvents();
        assert(!list->model()->rowCount() && total->text()=="Size unavailable");
        up->click();
        assert(list->currentIndex().data()=="/private");
        assert(!list->currentIndex().data(Qt::UserRole+1).isValid());
        assert(details->text()=="Size unavailable");
    };
    compare();
    r.perVolume[0].skipped=r.total.skipped=0;
    r.stopped=true;
    r.lastMount=0;
    compare();
    r.stopped=false;
    r.perVolume[0].skipped=r.total.skipped=1;
    r.volumes.push_back({2,"/empty","/dev/sdb1","ext4","/"});
    r.perVolume.emplace_back().visited=true;
    map.setReport(&r,{});
    assert(total->text().simplified()=="0 B allocated");
    assert(details->text()=="Size unavailable");
    list->setCurrentIndex(list->model()->index(1,0));
    assert(list->currentIndex().data(Qt::UserRole+1).isValid());
    assert(details->text().contains("0 bytes"));
    map.setReport(nullptr,{});
}

void capacity() {
    Report r;
    r.volumes={{10,"/","/dev/sda1","btrfs","/",false,true,"Btrfs","sda"},
               {11,"/home","/dev/sda1","btrfs","/@home",false,true,"Btrfs","sda"},
               {12,"/boot","/dev/sda2","vfat","/",false,true,"FAT32","sda"},
               {13,"/media/backup","/dev/sdb1","ext4","/",true,true,"ext4","sdb"}};
    r.perVolume.resize(4);
    auto setup=[&](int i,int fs,uint64_t used,uint64_t total){
        auto &v=r.perVolume[i];
        v.filesystem=fs;v.used=used;v.capacity=total;
    };
    setup(0,0,78,100);setup(1,0,0,0);setup(2,2,2,12);
    auto groups=groupDrives(r);
    assert(groups.size()==2 && groups[0].mounts.size()==3);
    assert(groups[0].used==80 && groups[0].capacity==112 && !groups[0].partial);
    assert(groups[1].external && groups[1].partial && !groups[1].capacity);
    DriveDashboard drives;
    drives.resize(805,58);
    drives.setReport(&r,{});
    auto card=drives.findChild<QAbstractButton*>("driveCard0");
    card->click();
    auto rows=drives.findChild<QTreeWidget*>("driveMounts");
    assert(rows->topLevelItemCount()==3);
    assert(rows->topLevelItem(1)->text(4)=="Shared with /");
    assert(rows->topLevelItem(1)->text(3)=="Unknown");
    drives.show();
    QApplication::processEvents();
    rows->setCurrentItem(rows->topLevelItem(2));
    drives.resize(1100,drives.height());
    QApplication::processEvents();
    assert(rows->currentItem()==rows->topLevelItem(2));
    drives.resize(805,drives.height());
    QApplication::processEvents();
    SizeFormat decimal;
    decimal.decimal=true;
    drives.setFormat(decimal);
    assert(rows->currentItem()==rows->topLevelItem(2));
    for (auto pager:drives.findChildren<QPushButton*>("drivePager")) if (pager->isEnabled()) {
        pager->click();break;
    }
    assert(card->accessibleName().contains("Capacity unavailable"));
    assert(rows->topLevelItemCount()==0 && !card->isChecked());
    r.volumes[1].drive="sdc";
    groups=groupDrives(r);
    assert(groups.size()==3 && groups[0].shared && groups[0].capacity==100);
    assert(!groups[1].shared && groups[1].capacity==12);
    assert(groups[0].used+groups[1].used==r.space().used);
}

void manyEntries() {
    Report r;
    r.volumes={{1,"/","/dev/test","ext4","/"}};
    r.perVolume.resize(1);
    auto &m=r.perVolume[0];
    m.visited=true;
    const auto root=r.add("/",none,0,0,Root|Directory);
    for (int i=0;i<10000;++i) r.add("file"+std::to_string(i),root,0,512,0);
    const Id zero=r.add("empty",root,0,0,0);
    m.bytes=r.total.bytes=10000*512;
    Progress p;
    rankMetadata(r,p,{});
    StorageMap map;
    map.resize(800,340);
    map.setReport(&r,{});
    map.show();
    QApplication::processEvents();
    auto list=map.findChild<QListView*>("mapList");
    auto canvas=map.findChild<QWidget*>("mapCanvas");
    auto trail=map.findChild<QLabel*>("mapBreadcrumbs");
    assert(list->model()->rowCount()==10001 && map.currentId()==1);
    QTest::mouseClick(canvas,Qt::LeftButton,{},QPoint(7,7));
    assert(trail->text().contains("Group"));
    map.findChild<QPushButton*>("mapBack")->click();
    assert(!trail->text().contains("Group"));
    QTest::keyClick(canvas,Qt::Key_End);
    assert(map.currentId()==zero);
    assert(map.findChild<QLabel*>("mapDetails")->text().contains("0 bytes"));
    map.setReport(nullptr,{});
    assert(!list->model()->rowCount() && trail->accessibleName().isEmpty());
    assert(!canvas->accessibleDescription().contains("empty"));
}
}

void checkVisualization(const Inventory &drives,void (*preview)(QWidget &)) {
    allocations();
    missingAllocations();
    capacity();
    manyEntries();
    std::atomic<unsigned> scans=0;
    QVector<QDBusMessage> requests;
    auto send=[&](QWidget *,const QDBusMessage &msg,std::function<void()>){requests.push_back(msg);};
    auto inventory=drives;
    Window window(nullptr,[&]{++scans;return inventory;},send);
    window.resize(1120,820);
    window.show();
    auto *tabs=window.findChild<QTabBar*>("tabs");
    auto *list=window.findChild<QListView*>("mapList");
    auto *canvas=window.findChild<QWidget*>("mapCanvas");
    auto *path=window.findChild<QLabel*>("mapPath");
    auto *detail=window.findChild<QLabel*>("mapDetails");
    auto *trail=window.findChild<QLabel*>("mapBreadcrumbs");
    auto *scope=window.findChild<QTabBar*>("mapScope");
    auto *back=window.findChild<QPushButton*>("mapBack");
    auto *scan=window.findChild<QPushButton*>("scan");
    auto *done=window.findChild<QPushButton*>("details");
    auto *settings=window.findChild<QPushButton*>("settings");
    QAbstractItemModelTester tester(list->model(),QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto waitForReport=[&]{
        QElapsedTimer t;t.start();
        while (!done->isEnabled()) {QTest::qWait(3);assert(t.elapsed()<6000);}
        QApplication::processEvents();
    };
    auto run=[&]{scan->click();waitForReport();};
    QTimer::singleShot(0,&window,[&]{
        auto dialog=window.findChild<QDialog*>("settingsDialog");
        auto choice=dialog->findChild<QComboBox*>("landingTab");
        assert(choice->itemText(3)=="Storage map");
        choice->setCurrentIndex(3);
        dialog->findChild<QPushButton*>("saveSettings")->click();
    });
    settings->click();
    window.findChild<QCheckBox*>("snapshots")->click();
    run();
    const auto model=list->model();
    assert(tabs->count()==6 && tabs->currentIndex()==3 && list->isVisible() && canvas->isVisible());
    assert(scope->isTabEnabled(1) && !scope->currentIndex() && trail->accessibleName()=="Storage");
    assert(model->rowCount()==7 && list->currentIndex().data()=="Movies");
    assert(path->accessibleName()=="Storage/Movies" && detail->text().contains("bytes") && detail->text().contains("%"));
    preview(window);
    // Hover is transient. Keyboard selection and the open action remain stable.
    QTest::mouseMove(canvas,{canvas->width()/2,12});
    assert(path->accessibleName()!="Storage/Movies" && list->currentIndex().data()=="Movies");
    QTest::mouseMove(canvas,{12,12});
    assert(path->accessibleName()=="Storage/Movies");
    QTest::mouseClick(canvas,Qt::LeftButton,{},QPoint(22,22));
    assert(trail->accessibleName()=="Storage/Movies" && model->rowCount()>=2);
    assert(list->currentIndex().data()=="Aurora.mkv");
    preview(window);
    window.findChild<QPushButton*>("mapOpen")->click();
    assert(requests.size()==1 && requests.back().member()=="ShowItems");
    assert(requests.back().arguments().front().toStringList().front().endsWith("/Movies/Aurora.mkv"));
    QTimer::singleShot(0,&window,[]{
        auto popup=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        assert(popup && popup->actions().first()->text()=="Open file location");
        popup->setActiveAction(popup->actions().first());
        QTest::keyClick(popup,Qt::Key_Return);
    });
    QTest::keyClick(list,Qt::Key_F10,Qt::ShiftModifier);
    assert(requests.size()==2 && requests.last().member()=="ShowItems");
    window.findChild<QPushButton*>("mapTree")->click();
    assert(tabs->currentIndex()==1 && window.findChild<QTreeView*>("tree")->currentIndex().data()=="Aurora.mkv");
    tabs->setCurrentIndex(3);
    list->setFocus();
    QTest::keyClick(list,Qt::Key_Backspace);
    assert(trail->accessibleName()=="Storage" && list->currentIndex().data()=="Movies");
    QTest::keyClick(list,Qt::Key_Down);
    assert(list->currentIndex().data()=="Projects");
    QTest::keyClick(list,Qt::Key_Return);
    assert(trail->accessibleName()=="Storage/Projects" && list->currentIndex().data()=="Design");
    QTest::keyClick(canvas,Qt::Key_Return);
    assert(trail->accessibleName()=="Storage/Projects/Design");
    window.findChild<QPushButton*>("home")->click();
    window.findChild<QPushButton*>("backToResults")->click();
    assert(tabs->currentIndex()==3 && trail->accessibleName()=="Storage/Projects/Design" && scans==1);
    run();
    assert(scans==2 && tabs->currentIndex()==3 && trail->accessibleName()=="Storage/Projects/Design");
    assert(list->currentIndex().data()=="Atlas.psd");
    scope->setCurrentIndex(1);
    assert(model->rowCount()==1 && list->currentIndex().data()=="Storage/Historical");
    QTest::keyClick(canvas,Qt::Key_Return);
    assert(list->currentIndex().data()=="old.bin");
    assert(window.findChild<QLabel*>("mapNote")->text().contains("share blocks"));
    preview(window);
    scope->setCurrentIndex(0);
    assert(trail->accessibleName()=="Storage/Projects/Design" && list->currentIndex().data()=="Atlas.psd");
    scope->setCurrentIndex(1);
    assert(trail->accessibleName()=="Storage/Historical" && list->currentIndex().data()=="old.bin");
    back->click();
    assert(!back->isEnabled());
    scope->setCurrentIndex(0);
    back->click();
    back->click();
    assert(list->currentIndex().data()=="Projects");
    assert(model->rowCount()==7 && scans==2);
    scope->setCurrentIndex(1);
    assert(!back->isEnabled());
    window.findChild<QCheckBox*>("snapshots")->click();
    run();
    assert(!scope->isTabEnabled(1) && !scope->currentIndex());
    assert(trail->accessibleName()=="Storage" && model->rowCount()==7);
    window.findChild<QCheckBox*>("snapshots")->click();
    window.findChild<QCheckBox*>("external")->click();
    run();
    assert(trail->accessibleName()=="All mounts" && model->rowCount()==2);
    assert(model->index(1,0).data()=="Travel");
    QTest::keyClick(canvas,Qt::Key_Return);
    assert(trail->accessibleName()=="Storage");
    tabs->setCurrentIndex(0);
    auto card=window.findChild<QAbstractButton*>("driveCard0");
    auto external=window.findChild<QAbstractButton*>("driveCard1");
    auto table=window.findChild<QTreeWidget*>("driveMounts");
    assert(card->isVisible() && external->isVisible());
    assert(card->accessibleName().contains("62.5%") && external->accessibleName().contains("External"));
    assert(card->accessibleName().contains("48.0 MiB free"));
    card->click();
    assert(table->isVisible() && table->topLevelItemCount()==1 && table->topLevelItem(0)->text(3)=="dm-crypt");
    preview(window);
    external->click();
    assert(table->topLevelItem(0)->text(2)=="Travel" && table->topLevelItem(0)->text(3)=="Unknown");
    window.resize(840,680);
    QApplication::processEvents();
    assert(window.size()==QSize(840,680) && tabs->rect().contains(tabs->tabRect(5)));
    assert(!external->isVisible() && card->accessibleName().contains("External"));
    tabs->setCurrentIndex(3);
    preview(window);
    tabs->setCurrentIndex(0);
    preview(window);
    assert(scans==4 && requests.size()==2);
    window.findChild<QCheckBox*>("snapshots")->click();
    run();
    assert(!scope->isTabEnabled(1) && scope->currentIndex()==0);
    tabs->setCurrentIndex(3);
    assert(trail->accessibleName()=="Storage");
    back->click();
    assert(trail->accessibleName()=="All mounts");
    window.findChild<QCheckBox*>("external")->click();
    run();
    assert(trail->accessibleName()=="Storage" && list->currentIndex().data()=="Movies");
    // Many subvolumes must share capacity and scroll inside the table even
    // when a mount or mapper path is longer than its column.
    inventory.volumes[0].source="/dev/mapper/long-encrypted-device-alias";
    for (auto name:{"Library","Backup","Archive","Mount1","Mount2","Mount3","Mount4",
                   "Library/Games/Adventure/drive_c/Program Files/Adventure"}) {
        auto v=inventory.volumes[0];
        v.path=name;
        v.root="/@"+v.path;
        inventory.volumes.push_back(v);
    }
    run();
    tabs->setCurrentIndex(0);
    if (!card->isChecked()) card->click();
    QApplication::processEvents();
    assert(window.size()==QSize(840,680) && table->isVisible());
    assert(card->accessibleName().contains("9 mounts") && card->accessibleName().contains("62.5%"));
    assert(table->topLevelItemCount()==9 && table->verticalScrollBar()->maximum()>0);
    assert(table->horizontalScrollBar()->maximum()==0);
    auto limit=window.findChild<QTabBar*>("rankLimit");
    auto checkSpacing=[&]{
        assert(table->mapTo(&window,QPoint(0,table->height())).y() < limit->mapTo(&window,QPoint()).y());
    };
    checkSpacing();
    auto last=table->topLevelItem(8);
    assert(last->text(0)=="nvme0n1p2" && last->text(4)=="Shared with Storage");
    assert(last->toolTip(0).contains("long-encrypted-device-alias") && last->toolTip(2).contains(last->text(2)));
    preview(window);
    table->setCurrentItem(last);
    table->scrollToItem(last);
    QApplication::processEvents();
    const auto scroll=table->verticalScrollBar()->value();
    assert(scroll>0 && table->topLevelItem(0)->text(4).contains("MiB"));
    QTimer::singleShot(0,&window,[&]{
        auto dialog=window.findChild<QDialog*>("settingsDialog");
        dialog->findChild<QComboBox*>("sizeUnits")->setCurrentIndex(1);
        dialog->findChild<QPushButton*>("saveSettings")->click();
    });
    settings->click();
    QApplication::processEvents();
    assert(table->currentItem()==last && scroll==table->verticalScrollBar()->value());
    assert(table->topLevelItem(0)->text(4).contains("MB") && table->topLevelItem(0)->toolTip(4).contains("MB"));
    assert(card->accessibleName().contains("MB") && scans==7);
    window.resize(1120,820);
    QApplication::processEvents();
    checkSpacing();
    assert(table->currentItem()==last && table->viewport()->rect().intersects(table->visualItemRect(last)));

    // The existing location menu must operate on the raw path even when
    // long names have been shortened for the breadcrumb and preview.
    inventory.volumes.resize(1);
    const auto base=QDir::currentPath()+"/Map fixture";
    inventory.volumes[0].path=base.toStdString();
    const auto name=QString("Folder-").repeated(24)+"<b> & more";
    run();
    tabs->setCurrentIndex(3);
    assert(list->currentIndex().data()==name);
    QTest::keyClick(list,Qt::Key_Return);
    assert(trail->accessibleName()==base+"/"+name && !trail->text().contains("<b>"));
    const auto file=base+"/"+name+"/100% #1.txt";
    assert(path->accessibleName()==file && path->toolTip()==file);
    window.findChild<QPushButton*>("mapOpen")->click();
    assert(requests.size()==3 && requests.last().member()=="ShowItems");
    assert(QUrl(requests.last().arguments().first().toStringList().first()).toLocalFile()==file);
    QTest::keyClick(list,Qt::Key_Left,Qt::AltModifier);
    assert(list->currentIndex().data()==name);
    auto ranking=window.findChild<QComboBox*>("directoryMode");
    assert(ranking->isEnabled());
    ranking->setCurrentIndex(2);
    QTimer::singleShot(0,&window,[]{
        auto menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        assert(menu);
        auto focus=menu->findChild<QAction*>("focusFolder");
        assert(focus && focus->isEnabled());
        menu->setActiveAction(focus);
        QTest::keyClick(menu,Qt::Key_Return);
    });
    QTest::keyClick(canvas,Qt::Key_Menu);
    waitForReport();
    assert(scans==9 && tabs->currentIndex()==3 && trail->accessibleName()==base+"/"+name);
    assert(ranking->currentText()=="Largest overall");
    assert(path->accessibleName()==file && card->toolTip().contains("selected target"));
}
