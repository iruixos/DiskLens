#include "guard.hpp"
#include "preference.hpp"
#include "profile.hpp"
#include "window.hpp"
#include "header.hpp"
#include "theme.hpp"
#include "activity.hpp"
#include "storage_map.hpp"
#include "dashboard.hpp"
#include <QApplication>
#include <QAccessible>
#include <QAbstractItemModelTester>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QEnterEvent>
#include <QMessageBox>
#include <QMenu>
#include <QTreeView>
#include <QTreeWidget>
#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHeaderView>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScrollArea>
#include <QPushButton>
#include <QSlider>
#include <QTabBar>
#include <QTest>
#include <QToolButton>
#include <QLabel>
#include <algorithm>
#include <cassert>
#include <fcntl.h>
#include <iostream>
#include <semaphore>
#include <string_view>
#include <unordered_map>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>

using namespace lens;
void checkVisualization(const Inventory &,void (*)(QWidget &));
void checkFileTypes(const Inventory &,void (*)(QWidget &));
void testRanks(const Inventory &,void (*)(QWidget &));
void testFilters(const Inventory &,void (*)(QWidget &));
void testSizes(const Inventory &,void (*)(QWidget &));
void testSorting();
void testTerminal(void (*)(QWidget &));
void testHelperPackages(void (*)(QWidget &));
void testChanges(const Inventory &,void (*)(QWidget &));
void testThemes(const Inventory &,void (*)(QWidget &));
void testDrives(const Inventory &,void (*)(QWidget &));
void verifyMapTotals(const Report &);
void fixtureSubvolumes(const char *,const char *);
void fixtureSecondSnapshot(const char *);
void fixtureUnknownSnapshot(const char *);
void slowFixture(bool);
extern thread_local std::function<void(std::string_view)> storageRequest;

static void checkDiscovery() {
    auto inv=discover("mountinfo","sys","udev");
    assert(inv.volumes.size()==3 && inv.unidentified==1);
    auto &v=inv.volumes;
    assert(v[0].path=="/" && !v[0].external && v[0].preservesAtime);
    assert(v[1].path=="/media/Travel disk" && v[1].external && !v[1].preservesAtime);
    assert(v[2].path=="/home" && v[2].source=="/dev/mapper/storage" && !v[2].external);
    assert(v[2].drive=="nvme0n1" && v[2].label=="System Disk" && v[1].drive=="sdb");
    assert(v[0].blockDevice=="dm-0" && v[2].blockDevice==v[0].blockDevice);
    assert(v[0].hardware.encrypted && v[2].hardware.encrypted && !v[1].hardware.encrypted);
    assert(v[0].hardware.model=="Example NVMe" && v[0].hardware.medium=="NVMe SSD");
    assert(v[0].hardware.partitions=="nvme0n1p3");
    assert(v[1].hardware.medium=="HDD");
    assert(inv.excluded.size()==2 && inv.excluded[0].mount.path=="/cloud");
    assert(inv.excluded[0].mount.source.empty() && inv.excluded[0].mount.drive=="Network");
    auto mixed=discover("mirror-mounts","mixed","udev");
    assert(mixed.volumes.size()==3 && !mixed.unidentified);
    assert(ScanTarget{}.needsPoolAwareHelper(mixed,false) && !ScanTarget{}.needsPoolAwareHelper(mixed,true));
    assert(!ScanTarget{}.needsPoolAwareHelper(inv,false));
    assert(!ScanTarget::forFolder(mixed,"/other",false).needsPoolAwareHelper(mixed,false));
    for (auto &m:mixed.volumes) {
        if (m.path=="/other") {assert(!m.external && m.drive=="nvme0n1"); continue;}
        assert(m.external && m.hardware.encrypted && m.drive=="nvme0n1 + sdb");
        assert(m.hardware.model.empty() && m.blockDevice=="dm-0");
    }
    for (auto path:{"/","/home","/home/docs"}) {
        auto target=ScanTarget::forFolder(mixed,path,true);
        assert(target.select(mixed,true).volumes.size()==1);
        try {ScanTarget::forFolder(mixed,path,false); assert(false);} catch (const TargetError &) {}
        try {target.select(mixed,false); assert(false);} catch (const TargetError &) {}
    }
    for (auto tree:{"degraded","incomplete","ambiguous","unlisted"}) {
        auto missing=discover("mountinfo",tree,"udev");
        assert(missing.unidentified==3 && missing.volumes.size()==1 && missing.volumes[0].fs=="exfat");
        assert(missing.excluded[0].reason=="Btrfs members unavailable");
        assert(ScanTarget{}.needsPoolAwareHelper(missing,true) && ScanTarget{}.needsPoolAwareHelper(missing,false));
        try {ScanTarget::forFolder(missing,"/home",true); assert(false);} catch (const TargetError &) {}
    }
    auto formats=discover("formats","sys","udev");
    assert(formats.volumes.size()==16 && !formats.unidentified);
    for (auto &m:formats.volumes) {
        assert(!m.format.empty());
        assert(m.external==(m.id>=200));
        if (m.id==200) assert(m.format=="FAT32");
        if (m.id==201) assert(m.format=="NTFS (FUSE)");
        if (m.fs=="ntfs3") assert(m.format=="NTFS (ntfs3)");
        if (m.path=="/vfat") assert(m.format=="FAT (vfat)");
    }
}

static void checkScan(const Inventory &drives) {
    Progress p;
    auto r=scan(drives,false,p,{});
    assert(!r.stopped && r.volumes.size()==1);
    assert(r.excluded.size()==1 && r.excluded.front().mount.path=="Travel");
    assert(r.special==3 && r.links==1 && r.total.skipped==0);
    assert(r.total.files==12 && r.total.dirs==8);
    assert(p.activity().volumes==1 && p.activity().position==1 && p.activity().completed==1);
    assert(p.activity().mount.empty() && p.activity().folder.empty());
    assert(p.snapshot().counts.bytes==r.total.bytes);
    assert(r.times.query!=noTime && r.times.files!=noTime && r.times.dirs!=noTime && r.times.skipped==noTime);
    assert(p.snapshot().times.files==r.times.files && p.snapshot().times.query==r.times.query);
    constexpr uint64_t MiB=1024*1024;
    assert(r.perVolume[0].snapshotsExcluded==1 && !r.includeSnapshots);
    assert(r.space().used==80*MiB && r.space().capacity==128*MiB && p.snapshot().used==80*MiB);
    Progress all;
    all.includeSnapshots=true;
    auto history=scan(drives,false,all,{});
    assert(history.perVolume[0].snapshotsExcluded==0 && history.total.files==13);
    assert(history.total.bytes>r.total.bytes && history.space().used==r.space().used);
    assert(history.perVolume[0].snapshotsIncluded==1);
    assert(history.perVolume[0].liveBytes()==r.total.bytes);
    assert(history.items.front().bytes==r.total.bytes && history.items.front().has(ContainsSnapshots));
    assert(history.history.files.size()==1 && history.history.dirs.size()==1);
    assert(history.items[history.history.dirs[0]].has(SnapshotRoot));
    assert(history.items[history.history.files[0]].has(InSnapshot));
    verifyMapTotals(history);
    assert(history.path(history.live.files.front())=="Storage/Movies/Aurora.mkv");
    auto active=drives;
    active.volumes[0].path="Storage/Historical";
    auto rollback=scan(active,false,p,{});
    assert(rollback.total.files==1 && !rollback.perVolume[0].snapshotsExcluded);
    auto pool=active;
    pool.volumes.push_back(pool.volumes[0]);
    pool.volumes.back().path="Storage/Projects";
    pool.volumes.back().source="/dev/another-member";
    pool.volumes.back().drive="sda";
    auto poolReport=scan(pool,false,p,{});
    assert(poolReport.space().used==80*MiB);
    auto cards=groupDrives(poolReport);
    assert(cards.size()==1 && cards[0].shared && cards[0].capacity==128*MiB);
    assert(cards[0].mounts.size()==2 && cards[0].used==80*MiB);
    active.volumes[0].path="Ordinary";
    assert(scan(active,false,p,{}).total.files==1);
    assert(r.order.size()==20 && r.order.size()==r.total.files+r.total.dirs);
    uint64_t prev=UINT64_MAX,total=0;
    for (Id id:r.order) {
        const auto &entry=r.items[id];
        const auto path=r.path(id);
        assert(entry.bytes<=prev);
        prev=entry.bytes;
        struct stat st{};
        assert(lstat(path.c_str(),&st)==0);
        if (!entry.has(Duplicate)) total+=st.st_blocks*512;
        if (path=="Storage/Projects/Design") assert(entry.bytes>=2*1024*1024);
        if (path=="Storage/.cache/sparse") assert(entry.bytes==0);
        if (!entry.has(Directory)) assert(entry.bytes==uint64_t(st.st_blocks)*512);
    }
    assert(total==r.total.bytes && total==r.items[0].bytes);
    assert(r.path(r.order[0])=="Storage/Movies");
    auto both=scan(drives,true,p,{});
    assert(both.volumes.size()==2 && both.total.files==13);
    assert(p.activity().volumes==2 && p.activity().position==2 && p.activity().completed==2);
    assert(both.space().used==160*MiB && both.space().capacity==256*MiB);
    assert(both.total.bytes>total);
    auto duplicate=drives;
    duplicate.volumes.push_back(drives.volumes[0]);
    auto alias=scan(duplicate,false,p,{});
    assert(p.activity().volumes==2 && p.activity().completed==2);
    assert(alias.aliases==1 && alias.total.bytes==total && alias.order.size()==r.order.size());
    assert(alias.perVolume[1].alias);
    assert(alias.space().used==r.space().used && alias.perVolume[1].filesystem==0);
    duplicate.volumes.back().path="Storage/Projects";
    auto nested=scan(duplicate,false,p,{});
    assert(nested.perVolume[1].alias && nested.total.bytes==r.total.bytes);
    std::swap(duplicate.volumes.front(),duplicate.volumes.back());
    auto childFirst=scan(duplicate,false,p,{});
    assert(childFirst.aliases==1 && childFirst.total.files==r.total.files);
    std::stop_source stop;
    stop.request_stop();
    auto stopped=scan(drives,true,p,stop.get_token());
    assert(stopped.stopped && stopped.order.empty());
    assert(p.activity().volumes==2 && !p.activity().position && !p.activity().completed);
    assert(scan({},false,p,{}).volumes.empty() && !p.activity().volumes && !p.activity().position);
    Progress tiny;
    tiny.budget=600;
    auto limited=scan(drives,true,tiny,{});
    assert(limited.total.files==both.total.files && limited.total.bytes==both.total.bytes);
    assert(limited.perVolume[1].visited);
    auto inaccessible=drives;
    ++inaccessible.volumes.front().id;
    auto partial=scan(inaccessible,false,p,{});
    assert(partial.space().unavailable==1 && !partial.space().capacity && p.snapshot().used==UINT64_MAX);
    assert(!partial.summary().partialUsage);
    auto mixed=scan(inaccessible,true,p,{});
    assert(p.activity().volumes==2 && p.activity().completed==2 && p.snapshot().counts.skipped);
    assert(mixed.summary().partialUsage && p.snapshot().partialUsage);
    assert(mixed.summary().used==80*MiB && mixed.summary().capacity==128*MiB);
    pool.volumes.push_back(inaccessible.volumes[0]);
    const auto shared=scan(pool,false,p,{}).summary();
    assert(shared.partialUsage && shared.used==80*MiB && shared.capacity==128*MiB);
    assert(partial.times.query==noTime && partial.times.skipped!=noTime && partial.times.files==noTime);
    assert(partial.total.skipped==1 && partial.total.files==0 && partial.issues.size()==1);
    inaccessible.volumes.front().path="Storage/shortcut";
    auto link=scan(inaccessible,false,p,{});
    assert(link.total.skipped && link.order.empty());
}

static void checkSnapshotContainer(const Inventory &drives) {
    fixtureSubvolumes("History/.snapshots/41/snapshot","History/.snapshots");
    fixtureSecondSnapshot("History/.snapshots/42/snapshot");
    auto source=drives;
    source.volumes[0].path="History";
    Progress plain;
    auto live=scan(source,false,plain,{});
    assert(live.perVolume[0].snapshotsExcluded==2);
    std::string folder="History/.snapshots";
    auto findContainer=[&](const Report &r){
        for (Id id:r.order) if (r.path(id)==folder) return id;
        return none;
    };
    auto container=live.items.at(findContainer(live)).bytes;
    fixtureUnknownSnapshot("History/Documents");
    std::vector<std::pair<std::string,uint64_t>> reference;
    for (bool compact:{false,true}) {
        Progress all;
        if (compact) all.budget=8192;
        all.includeSnapshots=true;
        auto r=scan(source,false,all,{});
        assert(r.snapshotInfoUnavailable);
        assert(r.condensed()==compact && r.perVolume[0].snapshotsIncluded==2);
        assert(r.perVolume[0].snapshotBytes>r.space().used);
        assert(r.space().used==live.space().used && r.perVolume[0].liveBytes()==live.total.bytes);
        verifyMapTotals(r);
        assert(r.items[0].bytes==live.total.bytes);
        auto id=findContainer(r);
        assert(id!=none && r.items[id].has(ContainsSnapshots) && r.items[id].bytes==container);
        assert(r.path(r.live.files.at(0))=="History/Documents/live.txt");
        std::vector<std::pair<std::string,uint64_t>> ranks;
        for (auto list:{&r.live.files,&r.live.dirs,&r.history.files,&r.history.dirs}) {
            assert(list->size()==20);
            for (auto id:*list) ranks.emplace_back(r.path(id),r.items[id].bytes);
        }
        if (!compact) reference=std::move(ranks);
        else assert(ranks==reference);
        TreeModel model(nullptr);
        model.setReport(&r);
        assert(model.forNode(id,TreeModel::Type).data()=="Live only");
        assert(model.index(0,TreeModel::Size).data()==amount(live.total.bytes));
        for (int i:{0,1}) {
            auto root=r.history.dirs.at(i);
            assert(r.items[root].has(SnapshotRoot));
            auto share=model.forNode(root,TreeModel::Share);
            assert(share.data()=="—" && !share.data(Qt::UserRole).isValid());
        }
    }
    fixtureUnknownSnapshot(nullptr);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}

static void checkCondensed(const Inventory &drives) {
    Inventory mounts;
    for (int n=0;n<8;++n) {
        auto path="Mount"+std::to_string(n);
        mounts.volumes.push_back({drives.volumes[0].id,path,"/dev/test","btrfs","/@"+path});
    }
    Progress full,small;
    for (auto &m:mounts.volumes) m.blockDevice="dm-0";
    mounts.volumes[2].source="/dev/mapper/alias";
    small.budget=8192;
    std::stop_source cancel;
    Progress interrupted;
    interrupted.budget=small.budget;
    interrupted.onStage=[&](Progress::Stage stage){
        if (stage==Progress::Compacting) cancel.request_stop();
    };
    auto partial=scan(mounts,false,interrupted,cancel.get_token());
    assert(partial.totalsOnly() && partial.order.empty() && partial.lastMount==0);
    assert(partial.total.files && !partial.perVolume[1].visited);
    auto a=scan(mounts,false,full,{});
    auto b=scan(mounts,false,small,{});
    assert(!a.condensed() && b.condensed() && !b.stopped);
    assert(b.total.skipped==0 && b.links==1 && b.lastMount==7 && b.total.bytes==a.total.bytes);
    assert(b.space().used==80*1024*1024 && b.space().capacity==128*1024*1024);
    // Two selected subvolumes share one filesystem and a hard link. Their
    // live subtotal includes both mounts even if most rows were condensed.
    auto devices=mounts;
    for (auto &v:devices.volumes) v.path=QDir::currentPath().toStdString()+"/"+v.path;
    Progress pair;
    pair.budget=small.budget;
    pair.target.mounts={MountRef(devices.volumes[0]),MountRef(devices.volumes[7])};
    auto two=scan(devices,false,pair,{});
    const auto expected=a.perVolume[0].liveBytes()+a.perVolume[7].liveBytes();
    assert(two.perVolume.size()==2 && two.condensed() && two.links==1);
    assert(two.space().used==b.space().used && two.perVolume.back().filesystem==0);
    assert(two.summary().used==expected && pair.snapshot().used==expected && !two.summary().capacity);
    mounts.volumes[0].fs="vfat";
    auto separateBoot=scan(mounts,false,full,{});
    assert(separateBoot.space().used==2*b.space().used && separateBoot.perVolume.back().filesystem==1);
    assert(b.perVolume[0].hiddenFiles && b.perVolume[0].hiddenDirs);
    verifyMapTotals(a);
    verifyMapTotals(b);
    verifyMapTotals(two);
    uint64_t hidden=0;
    for (size_t i=0;i<8;++i) {
        const auto &v=b.perVolume[i], &ref=a.perVolume[i];
        assert(v.visited && v.files==ref.files && v.dirs==ref.dirs && v.bytes==ref.bytes);
        hidden+=v.hiddenFiles+v.hiddenDirs;
    }
    assert(b.order.size()+hidden==a.order.size());
    std::unordered_map<std::string,uint64_t> sizes;
    for (Id id=0;id<a.items.size();++id) sizes[a.path(id)]=a.items[id].bytes;
    for (Id id=0;id<b.items.size();++id) assert(sizes.at(b.path(id))==b.items[id].bytes);
    for (bool dirs:{false,true}) {
        auto top=[dirs](const Report &r) {
            std::vector<std::string> paths;
            for (Id id:r.order) {
                if (r.items[id].has(Directory)!=dirs || r.items[id].has(Duplicate)) continue;
                paths.push_back(r.path(id));
                if (paths.size()==maxRanks) break;
            }
            return paths;
        };
        assert(top(a).size()==maxRanks && top(a)==top(b));
    }
}

static void checkTimings(Inventory drives) {
    assert(elapsedText(0)=="0.0 s" && elapsedText(59999)=="59.9 s");
    assert(elapsedText(60000)=="1m 0s" && elapsedText(923123)=="15m 23s");
    assert(elapsedText(3599999)=="59m 59s" && elapsedText(3600000)=="1h 0m 0s");
    assert(elapsedText(3723000)=="1h 2m 3s");
    // The first mount fails. The second has nested folders. The final one
    // contains only a file, so all three times must be distinct and ordered.
    auto missing=drives.volumes.front();
    ++missing.id;
    drives.volumes.insert(drives.volumes.begin(),missing);
    Progress progress;
    const auto r=scan(drives,true,progress,{});
    assert(r.total.skipped==1 && r.times.skipped<r.times.dirs && r.times.dirs<r.times.files);
    assert(r.times.files!=noTime && progress.snapshot().times.skipped==r.times.skipped);

    using namespace std::chrono;
    progress.setPaused(true);
    Pacer pacer(progress,{});
    std::jthread resume([&]{std::this_thread::sleep_for(milliseconds(80));progress.setPaused(false);});
    const auto start=steady_clock::now();
    pacer.startWalk();
    pacer.checkpoint();
    assert(steady_clock::now()-start > nanoseconds(pacer.elapsedNs())+milliseconds(40));
}

// Send previews through the test runner's pipe. No filesystem exception in the app.
static void preview(QWidget &widget) {
    QApplication::processEvents();
    QBuffer png;
    assert(png.open(QIODevice::WriteOnly));
    assert(widget.grab().save(&png,"PNG"));
    std::cout<<png.data().size()<<'\n';
    std::cout.write(png.data().constData(),png.data().size());
}

template<class Predicate> static void waitFor(Predicate done) {
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        assert(clock.elapsed()<8000);
        // In the nested picker loop Qt 6.8 can keep the inventory reply
        // queued behind the very test callback waiting for it.
        QApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        QApplication::processEvents();
        usleep(1000);
    }
    QApplication::processEvents();
}
static void checkFooter(Window &w) {
    auto *credit=w.findChild<QAbstractButton*>("brandCredit");
    auto *release=w.findChild<QAbstractButton*>("disklensVersion");
    assert(release && release->text()=="DiskLens "+QString(version));
    assert(credit && release);
    assert(release->isEnabled() && release->accessibleName().contains("Check for updates"));
    assert(w.findChild<QPushButton*>("admin")->isHidden());
    for (auto *part:QList<QWidget*>{release,w.findChild<QLabel*>("safe"),
             w.findChild<QLabel*>("status"),w.findChild<QPushButton*>("details")}) {
        assert(part && part->font().pixelSize()==credit->font().pixelSize());
        assert(part->geometry().top()==credit->geometry().top());
        assert(part->height()==credit->height());
    }
}

// The branch can still respond to clicks when a stylesheet has hidden
// its arrow. Compare just the painted indicator on the selected row.
static void checkBranchArrow(QTreeView *view,const QModelIndex &folder) {
    const auto previous=view->currentIndex();
    const bool expanded=view->isExpanded(folder);
    view->setCurrentIndex(folder);
    view->scrollTo(folder);
    QApplication::processEvents();
    auto centre=[&] {
        const auto rect=view->visualRect(folder);
        return QPoint(rect.left()-view->indentation()/2,rect.center().y());
    };
    auto arrow=[&] {
        assert(view->selectionModel()->isSelected(folder));
        QRect region(0,0,13,13);
        region.moveCenter(centre());
        assert(view->viewport()->rect().contains(region));
        return view->viewport()->grab(region).toImage();
    };
    auto before=arrow();
    QTest::mouseClick(view->viewport(),Qt::LeftButton,{},centre());
    QApplication::processEvents();
    assert(view->isExpanded(folder)!=expanded && arrow()!=before);
    view->setExpanded(folder,expanded);
    view->setCurrentIndex(previous);
}

static void checkUI(const Inventory &drives) {
    QVector<QDBusMessage> calls;
    bool fallback=false;
    auto sender=[&](QWidget *,const QDBusMessage &message,std::function<void()> failed) {
        calls.push_back(message);
        if (fallback && message.member()=="ShowItems") failed();
    };
    std::atomic<unsigned> scans=0;
    // Keep Home previews independent of the build host's package version.
    auto setup=HelperSetup::local();
    setup.inspect=[] {return HelperSetup::Status{};};
    Window w(nullptr,[&]{++scans;return drives;},sender,{},setup);
    w.resize(1120,820);
    w.show();
    auto *details=w.findChild<QPushButton*>("details");
    auto *items=w.findChild<QTreeView*>("items");
    auto *tree=w.findChild<QTreeView*>("tree");
    auto *treeModel=static_cast<TreeModel*>(tree->model());
    QAbstractItemModelTester tester(treeModel,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto *tabs=w.findChild<QTabBar*>("tabs");
    auto *model=static_cast<ItemModel*>(items->model());
    QAbstractItemModelTester itemTester(model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto *external=w.findChild<QCheckBox*>("external");
    auto *rescan=w.findChild<QPushButton*>("scan");
    auto *snapshots=w.findChild<QCheckBox*>("snapshots");
    auto *summary=w.findChild<QWidget*>("summary");
    auto *notice=w.findChild<QLabel*>("scanNotice");
    auto *home=w.findChild<QPushButton*>("home");
    auto *back=w.findChild<QPushButton*>("backToResults");
    QTest::qWait(35);
    assert(!home->isVisible() && !back->isVisible());
    assert(!details->isEnabled() && !tabs->isEnabled() && !summary->isVisible());
    assert(scans==0 && treeModel->rowCount()==0 && model->rowCount()==0);
    assert(rescan->text()=="Start scan" && rescan->isVisible() && w.findChild<QPushButton*>("target")->isVisible());
    assert(external->isVisible() && snapshots->isVisible() && !notice->isVisible());
    assert(!w.findChild<QPushButton*>("reviewHelperUpdate")->isVisible());
    preview(w);
    w.resize(840,680);
    QApplication::processEvents();
    assert(w.size()==QSize(840,680) && w.findChild<QPushButton*>("target")->text()=="Scan target");
    snapshots->click();
    assert(notice->isVisible() && notice->text().contains("Start scan to include snapshots"));
    assert(notice->testAttribute(Qt::WA_TransparentForMouseEvents));
    snapshots->click();
    external->click();
    assert(w.findChild<QLabel*>("readyScope")->text().contains("external"));
    external->click();
    assert(scans==0 && !details->isEnabled());
    w.resize(1120,820);
    rescan->click();
    assert(!notice->isVisible() && rescan->text()=="Stop");
    assert(!home->isEnabled() && !back->isEnabled());
    waitFor([&]{ return details->isEnabled(); });
    assert(scans==1 && model->rowCount()==7 && !external->isChecked());
    assert(snapshots && snapshots->isVisible() && !snapshots->isChecked());
    assert(summary->accessibleName().contains("80.0 MiB of 128.0 MiB"));
    assert(summary->accessibleName().contains("Queried via fstatvfs() · "));
    assert(summary->accessibleName().count("Last at ")==2);
    assert(tabs->currentIndex()==0);
    assert(w.windowTitle()=="iruixos DiskLens  ·  "+QString(version));
    assert(w.palette().color(QPalette::Window)==colors.page);
    assert(w.findChild<QLabel*>("safe")->palette().color(QPalette::WindowText)==colors.good);
    checkFooter(w);
    assert(treeModel->rowCount()==2);
    assert(treeModel->index(1,TreeModel::Type).data().toString().contains("External off"));
    assert(treeModel->rowCount(treeModel->index(1,0))==0);
    assert(treeModel->index(0,TreeModel::Drive).data().toString().contains("nvme0n1"));
    for (QString prefix:{"file","directory"}) {
        for (int i=1;i<=5;++i) assert(w.findChild<QAbstractButton*>(prefix+QString::number(i))->isEnabled());
        // All five rows fit in each card on the first results frame at 1120×820.
        auto last=w.findChild<QAbstractButton*>(prefix+"5");
        auto viewport=last->parentWidget()->parentWidget();
        assert(last->mapTo(viewport,last->rect().bottomLeft()).y()<viewport->height());
    }
    preview(w);
    assert(home->isVisible() && home->isEnabled() && home->text()=="Home");
    const auto firstSummary=summary->accessibleName();
    const auto firstStatus=w.findChild<QLabel*>("status")->text();
    QTest::mouseClick(home,Qt::LeftButton);
    assert(!home->isVisible() && !summary->isVisible() && !tabs->isVisible());
    assert(!details->isEnabled() && rescan->text()=="Start scan" && scans==1);
    assert(back->isVisible() && back->isEnabled() && w.findChild<QPushButton*>("profile")->isVisible());
    assert(model->rowCount()==7);
    preview(w);
    snapshots->click();
    assert(notice->isVisible() && snapshots->isChecked());
    QTest::mouseClick(back,Qt::LeftButton);
    assert(!back->isVisible() && !notice->isVisible() && home->isVisible() && snapshots->isChecked());
    assert(scans==1 && details->isEnabled() && tabs->currentIndex()==0 && model->rowCount()==7);
    assert(firstSummary==summary->accessibleName() && firstStatus==w.findChild<QLabel*>("status")->text());
    assert(rescan->toolTip().contains("displayed results are unchanged"));
    snapshots->click();
    home->click();
    back->click();
    auto *limit=w.findChild<QTabBar*>("rankLimit");
    auto *tenth=w.findChild<QAbstractButton*>("file10");
    assert(limit && limit->currentIndex()==0 && tenth->isHidden());
    QTest::mouseClick(limit,Qt::LeftButton,{},limit->tabRect(1).center());
    QApplication::processEvents();
    assert(tenth->isVisible() && tenth->isEnabled());
    assert(w.findChild<QAbstractButton*>("directory8")->isVisible());
    assert(w.findChild<QAbstractButton*>("directory9")->isHidden());
    preview(w);
    tenth->click();
    assert(tabs->currentIndex()==1 && tenth->accessibleName().contains(tree->currentIndex().data().toString()));
    tabs->setCurrentIndex(0);
    QTest::mouseClick(limit,Qt::LeftButton,{},limit->tabRect(0).center());
    assert(tenth->isHidden() && w.findChild<QAbstractButton*>("directory6")->isHidden());
    auto *credit=w.findChild<QAbstractButton*>("brandCredit");
    assert(credit && credit->accessibleName()=="by iruixos");
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(credit,&leave);
    auto closed=credit->grab(QRect(0,0,32,credit->height())).toImage();
    QEnterEvent enter(QPointF(8,8),QPointF(8,8),QPointF(8,8));
    QApplication::sendEvent(credit,&enter);
    QTest::qWait(360);
    auto opened=credit->grab(QRect(0,0,32,credit->height())).toImage();
    assert(opened!=closed);
    QTest::mouseClick(credit,Qt::LeftButton);
    assert(calls.size()==1 && calls.last().member()=="OpenURI");
    assert(calls.last().arguments()[1].toString()=="https://iruixos.com");
    QTest::keyClick(credit,Qt::Key_Return);
    assert(calls.size()==2);
    auto *top=w.findChild<QAbstractButton*>("directory1");
    assert(top->accessibleName().contains("Movies"));
    assert(w.findChild<QAbstractButton*>("file1")->accessibleName().contains("Aurora"));
    QTest::mouseClick(top,Qt::LeftButton);
    QApplication::processEvents();
    assert(tabs->currentIndex()==1 && tree->currentIndex().data().toString()=="Movies");
    auto *openTree=w.findChild<QPushButton*>("openTree");
    assert(openTree->isEnabled() && openTree->text()=="Open folder location");
    openTree->click();
    assert(calls.last().member()=="ShowFolders" && calls.last().arguments()[0].toStringList()[0].endsWith("/Storage/Movies"));
    auto root=treeModel->index(0,0);
    assert(treeModel->rowCount(root)==7);
    assert(tree->currentIndex().parent()==root);
    checkBranchArrow(tree,root);
    checkBranchArrow(tree,tree->currentIndex());
    tree->expand(tree->currentIndex());
    tabs->setCurrentIndex(0);
    QTest::mouseClick(w.findChild<QAbstractButton*>("file3"),Qt::LeftButton);
    const auto item=tree->currentIndex();
    assert(item.data().toString()=="Atlas.psd" && item.parent().data().toString()=="Design");
    for (const auto &node:{item,item.parent()}) {
        const auto size=node.siblingAtColumn(TreeModel::Size).data(Qt::ForegroundRole);
        assert(size.value<QColor>()==(node==item?colors.link:colors.folder));
        assert(node.siblingAtColumn(TreeModel::Share).data(Qt::ForegroundRole)==size);
    }
    assert(item.parent().parent().data().toString()=="Projects" && tree->isExpanded(item.parent()));
    assert(tree->isExpanded(item.parent().parent()) && item.parent().parent().parent()==root);
    auto fraction=item.parent().siblingAtColumn(TreeModel::Share).data(Qt::UserRole).toDouble();
    assert(fraction>.83 && fraction<.87);
    assert(openTree->text()=="Open file location");
    openTree->click();
    assert(calls.last().member()=="ShowItems" && calls.last().arguments()[0].toStringList()[0].endsWith("/Storage/Projects/Design/Atlas.psd"));
    tree->scrollToTop();
    preview(w);
    tabs->setCurrentIndex(2);
    QApplication::processEvents();
    QPersistentModelIndex movies=model->index(0,0);
    QPersistentModelIndex projects=model->index(1,0);
    assert(movies.data()=="Movies" && projects.data()=="Projects");
    assert(!items->isExpanded(movies) && !items->isExpanded(projects));
    checkBranchArrow(items,movies);
    assert(items->indexBelow(movies)==projects);
    assert(model->index(0,ItemModel::Drive).data().toString()=="nvme0n1  ·  Storage");
    auto *openItem=w.findChild<QPushButton*>("openItem");
    auto *collapse=w.findChild<QPushButton*>("collapseItems");
    auto *header=items->header();
    auto sortBySize=[&]{
        QTest::mouseClick(header->viewport(),Qt::LeftButton,{},QPoint(header->sectionViewportPosition(ItemModel::Size)+20,10));
        QApplication::processEvents();
    };
    auto arrow=[&](const QModelIndex &index) {
        items->scrollTo(index);
        QApplication::processEvents();
        auto rect=items->visualRect(index);
        QTest::mouseClick(items->viewport(),Qt::LeftButton,{},QPoint(rect.left()-items->indentation()/2,rect.center().y()));
    };
    arrow(movies);
    assert(items->isExpanded(movies) && !items->isExpanded(projects));
    QPersistentModelIndex aurora=model->index(0,0,movies);
    assert(model->rowCount(movies)==2 && aurora.data()=="Aurora.mkv" && aurora.parent()==movies);
    assert(items->indexBelow(movies)==aurora);
    items->setCurrentIndex(aurora);
    assert(openItem->isEnabled() && openItem->text()=="Open file location");
    assert(model->index(0,ItemModel::Size).data(Qt::ForegroundRole).value<QColor>()==colors.folder);
    assert(model->index(0,ItemModel::Size,movies).data(Qt::ForegroundRole).value<QColor>()==colors.link);
    assert(model->index(1,ItemModel::Drive).data(Qt::ForegroundRole).value<QColor>()==colors.drive);
    preview(w);
    sortBySize();
    assert(movies.row()==6 && projects.row()==5 && aurora.row()==1 && aurora.parent()==movies);
    assert(items->isExpanded(movies) && items->currentIndex()==aurora);
    openItem->click();
    assert(calls.last().member()=="ShowItems" && calls.last().arguments()[0].toStringList()[0].endsWith("/Storage/Movies/Aurora.mkv"));
    sortBySize();
    assert(movies.row()==0 && aurora.row()==0);
    arrow(movies);
    assert(!items->isExpanded(movies) && items->currentIndex()==movies);
    openItem->click();
    assert(calls.last().member()=="ShowFolders" && calls.last().arguments()[0].toStringList()[0].endsWith("/Storage/Movies"));

    // A collapsed folder must not leave a hidden child in a multi-selection.
    arrow(movies);
    items->setCurrentIndex(movies);
    auto selection=items->selectionModel();
    auto selected=w.findChild<QLabel*>("selectionTotal");
    const auto folderTotal=selected->text().section("selected",1);
    selection->select(aurora,QItemSelectionModel::Select|QItemSelectionModel::Rows);
    assert(selected->text().startsWith("2 selected") && selected->text().section("selected",1)==folderTotal);
    assert(selected->toolTip().contains("1 row is already included"));
    assert(!openItem->isEnabled());
    selection->select(projects,QItemSelectionModel::Select|QItemSelectionModel::Rows);
    assert(selected->text().startsWith("3 selected"));
    sortBySize();
    sortBySize();
    assert(selection->isSelected(movies) && selection->isSelected(aurora) && selection->isSelected(projects));
    arrow(movies);
    assert(!selection->isSelected(aurora) && selection->isSelected(movies) && selection->isSelected(projects));
    assert(!openItem->isEnabled() && selected->text().startsWith("2 selected"));

    items->setCurrentIndex(projects);
    QTest::keyClick(items,Qt::Key_Return);
    assert(items->isExpanded(projects));
    auto design=model->index(0,0,projects);
    assert(design.data()=="Design" && !items->isExpanded(design));
    const auto point=items->visualRect(design).center();
    QTest::mouseClick(items->viewport(),Qt::LeftButton,{},point);
    QTest::mouseDClick(items->viewport(),Qt::LeftButton,{},point);
    assert(items->isExpanded(design));
    auto atlas=model->index(0,0,design);
    assert(atlas.data()=="Atlas.psd" && items->indexBelow(design)==atlas);
    items->setCurrentIndex(atlas.siblingAtColumn(ItemModel::Size));
    w.findChild<QPushButton*>("showTree")->click();
    assert(tree->currentIndex().data()=="Atlas.psd" && tree->currentIndex().parent().data()=="Design");
    tabs->setCurrentIndex(2);
    assert(items->isExpanded(projects) && items->isExpanded(design));
    collapse->click();
    assert(!items->isExpanded(projects) && !items->isExpanded(design));
    assert(items->currentIndex()==projects && openItem->text()=="Open folder location");
    QTest::keyClick(items,Qt::Key_Right);
    assert(items->isExpanded(projects) && !items->isExpanded(design));
    QTest::keyClick(items,Qt::Key_Left);
    assert(!items->isExpanded(projects));

    auto *kind=w.findChild<QComboBox*>("kind");
    kind->setCurrentIndex(ItemModel::Directories);
    assert(!openItem->isEnabled() && !movies.isValid() && !aurora.isValid());
    assert(model->rowCount()==7 && model->rowCount(model->index(1,0))==1);
    assert(!model->hasChildren(model->index(0,0)));
    kind->setCurrentIndex(ItemModel::Files);
    assert(model->rowCount()==12 && !collapse->isEnabled() && !model->hasChildren(model->index(0,0)));
    sortBySize();
    assert(model->index(0,ItemModel::Size).data().toString()=="0 B");
    sortBySize();
    auto *search=w.findChild<QLineEdit*>("search");
    search->setText("Discarded");
    kind->setCurrentIndex(ItemModel::All);
    kind->setCurrentIndex(ItemModel::Files);
    search->clear();
    QTest::qWait(30);
    assert(model->rowCount()==12);
    search->setText("aURorA");
    waitFor([&]{return model->rowCount()==1;});
    assert(model->index(0,0).data().toString()=="Aurora.mkv");
    items->setCurrentIndex(model->index(0,0));
    sortBySize();
    const auto beforeHome=scans.load();
    home->click();
    assert(back->isVisible() && !tabs->isVisible() && rescan->text()=="Start scan");
    back->click();
    assert(tabs->isVisible() && tabs->currentIndex()==2 && model->isAscending());
    assert(search->text()=="aURorA" && kind->currentIndex()==ItemModel::Files && scans==beforeHome);
    assert(items->currentIndex().data()=="Aurora.mkv" && openItem->isEnabled());
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(tabs->currentIndex()==2 && model->isAscending() && kind->currentIndex()==ItemModel::Files);
    assert(search->text()=="aURorA" && items->currentIndex().data()=="Aurora.mkv" && openItem->isEnabled());
    sortBySize();
    w.findChild<QPushButton*>("showTree")->click();
    assert(tree->currentIndex().data().toString()=="Aurora.mkv");
    tabs->setCurrentIndex(2);
    search->setText("Session");
    waitFor([&]{return model->rowCount()==1 && model->index(0,0).data().toString().startsWith("Session");});
    items->setCurrentIndex(model->index(0,0));
    fallback=true;
    w.findChild<QPushButton*>("openItem")->click();
    fallback=false;
    auto special=calls[calls.size()-2];
    assert(special.member()=="ShowItems" && special.arguments()[0].toStringList()[0].endsWith("Session%20%231%20100%25.txt"));
    assert(calls.last().member()=="OpenFile");
    auto dir=calls.last().arguments()[1].value<QDBusUnixFileDescriptor>();
    struct stat sent{},expected{};
    assert(fstat(dir.fileDescriptor(),&sent)==0 && stat("Storage/Music",&expected)==0);
    assert(S_ISDIR(sent.st_mode) && sent.st_ino==expected.st_ino);
    search->clear();
    kind->setCurrentIndex(0);
    assert(model->rowCount()==7);
    assert(model->index(0,0).data().toString()=="Movies");
    items->expand(model->index(0,0));
    items->setCurrentIndex(model->index(0,0,model->index(0,0)));
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(items->isExpanded(model->index(0,0)) && items->currentIndex().data()=="Aurora.mkv");
    assert(tree->currentIndex().data()=="Aurora.mkv" && tree->isExpanded(tree->currentIndex().parent()));
    search->setText("pending search");
    kind->setCurrentIndex(ItemModel::Directories);
    kind->setCurrentIndex(ItemModel::All);
    QTest::mouseClick(external,Qt::LeftButton);
    assert(details->isEnabled() && notice->text().contains("Rescan to include external drives"));
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(search->text()=="pending search" && model->rowCount()==0 && !openItem->isEnabled());
    search->clear();
    assert(model->rowCount()==8 && model->index(0,0).data().toString()=="Movies");
    assert(treeModel->rowCount()==2 && treeModel->rowCount(treeModel->index(1,0))==1);
    auto *volumes=w.findChild<QComboBox*>("volumes");
    volumes->setCurrentIndex(2);
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(volumes->currentIndex()==2);
    assert(model->rowCount()==1 && model->index(0,0).data().toString()=="External.txt");
    assert(model->index(0,ItemModel::Drive).data().toString()=="sdb  ·  Travel");
    assert(model->index(0,ItemModel::Drive).data(Qt::ForegroundRole).value<QColor>()==colors.snapshot);
    auto before=calls.size();
    QTimer::singleShot(0,[]{auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()); assert(box);box->accept();});
    Desktop(sender).openLocation(&w,"Storage/Movies",drives.volumes[0].id+1,true);
    assert(calls.size()==before);
    QTimer::singleShot(0,&w,[&w]{
        auto dialog=w.findChild<QDialog*>();
        assert(dialog && dialog->findChild<QPlainTextEdit*>()->isReadOnly());
        assert(!dialog->findChild<QPlainTextEdit*>()->toPlainText().contains("Scan as admin"));
        const auto info=dialog->findChild<QPlainTextEdit*>()->toPlainText();
        assert(info.contains("160.0 MiB of 256.0 MiB") && info.contains("Btrfs snapshots excluded  ·  1"));
        dialog->accept();
    });
    details->click();
    external->click();
    assert(volumes->currentIndex()==2 && details->isEnabled());
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(volumes->currentIndex()==0 && model->rowCount()==7);
    tabs->setCurrentIndex(0);
    w.resize(850,680);
    preview(w);
    checkFooter(w);
    assert(w.height()<=680);
    const auto beforeToggle=scans.load();
    const auto currentStatus=w.findChild<QLabel*>("status")->text();
    snapshots->click();
    assert(snapshots->isEnabled() && notice->isVisible() && notice->text().contains("Rescan to include snapshots"));
    assert(details->isEnabled() && !w.findChild<QTabBar*>("rankScope")->isVisible());
    assert(w.findChild<QLabel*>("status")->text()==currentStatus && scans==beforeToggle);
    assert(rescan->toolTip().contains("displayed results are unchanged"));
    preview(w);
    assert(notice->parentWidget()==w.findChild<QWidget*>("brandHeader"));
    waitFor([&]{return !notice->isVisible();});
    assert(scans==beforeToggle && snapshots->isChecked() && details->isEnabled());
    snapshots->click();
    assert(notice->text().contains("match the current scan"));
    assert(!rescan->toolTip().contains("displayed results are unchanged"));
    snapshots->click();
    assert(notice->text().contains("Rescan to include snapshots"));
    rescan->click();
    assert(!snapshots->isEnabled());
    waitFor([&]{return details->isEnabled();});
    assert(summary->accessibleName().contains("80.0 MiB of 128.0 MiB"));
    auto *scope=w.findChild<QTabBar*>("rankScope");
    assert(scope->isVisible() && scope->currentIndex()==0);
    assert(w.findChild<QAbstractButton*>("file1")->accessibleName().contains("Aurora"));
    scope->setCurrentIndex(1);
    assert(details->isEnabled());
    assert(w.findChild<QAbstractButton*>("file1")->accessibleName().contains("old.bin"));
    preview(w);
    QTimer::singleShot(0,&w,[&w]{
        auto dialog=w.findChild<QDialog*>();
        const auto info=dialog->findChild<QPlainTextEdit*>()->toPlainText();
        assert(info.contains("Snapshot references") && info.contains("Exclusive snapshot storage is unknown"));
        dialog->accept();
    });
    details->click();
    snapshots->click();
    assert(notice->text().contains("Rescan to exclude snapshots"));
    assert(scope->isVisible() && scope->currentIndex()==1 && details->isEnabled());
    QTimer::singleShot(0,&w,[&w]{
        auto dialog=w.findChild<QDialog*>();
        const auto info=dialog->findChild<QPlainTextEdit*>()->toPlainText();
        assert(info.contains("Include snapshots was on") && info.contains("Snapshot references"));
        dialog->accept();
    });
    details->click();
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    assert(!scope->isVisible());
    assert(w.findChild<QAbstractButton*>("file1")->accessibleName().contains("Aurora"));
    fixtureUnknownSnapshot("Storage/Music");
    snapshots->click();
    rescan->click();
    waitFor([&]{return details->isEnabled();});
    auto *note=w.findChild<QLabel*>("rankNote");
    assert(scope->isVisible() && note->isVisible() && note->text().contains("uncertain"));
    scope->setCurrentIndex(1);
    assert(note->text().contains("uncertain") && w.width()==850);
    fixtureUnknownSnapshot(nullptr);
    search->setText("Aurora");
    kind->setCurrentIndex(ItemModel::Files);
    assert(w.close());
}
static void checkParentExample(const Inventory &drives) {
    Progress progress;
    auto report=scan(drives,false,progress,{});
    auto projects=std::find_if(report.order.begin(),report.order.end(),[&](Id id){
        return report.path(id)=="Storage/Projects";
    });
    assert(projects!=report.order.end());
    Id design=report.children[report.starts[*projects]];
    assert(report.path(design)=="Storage/Projects/Design");
    report.items[*projects].bytes=100'000'000'000ULL;
    report.items[design].bytes=99'000'000'000ULL;
    TreeModel model(nullptr);
    model.setReport(&report);
    auto child=model.forNode(design);
    assert(child.parent()==model.forNode(*projects));
    assert(child.siblingAtColumn(TreeModel::Share).data().toString()=="99.0%");
}
// Verify every entry occurs once, under its actual parent, regardless of sort
// direction. Tied sizes are common for chains with only one large file.
static void checkItemHierarchy(Inventory drives) {
    drives.volumes[0].path="Library";
    drives.volumes[1].path="Backup";
    Progress progress;
    auto report=scan(drives,true,progress,{});
    ItemModel model(nullptr);
    QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    model.setReport(&report);
    assert(model.rowCount()==5);
    for (int type:{ItemModel::All,ItemModel::Files,ItemModel::Directories}) {
        for (int mount:{-1,0,1}) {
            model.filter({},type,mount);
            for (auto direction:{Qt::AscendingOrder,Qt::DescendingOrder}) {
                model.sort(ItemModel::Size,direction);
                std::vector<bool> seen(report.items.size());
                std::vector<QModelIndex> parents(1);
                while (!parents.empty()) {
                    auto parent=parents.back();
                    parents.pop_back();
                    Id previous=none;
                    for (int i=0;i<model.rowCount(parent);++i) {
                        auto index=model.index(i,0,parent);
                        const Id id=index.internalId();
                        assert(index.isValid() && index.parent()==parent && !seen.at(id));
                        const auto &entry=report.items[id];
                        assert(!entry.has(Root));
                        if (parent.isValid()) assert(entry.parent==parent.internalId());
                        else assert(type==ItemModel::Files || report.items[entry.parent].has(Root));
                        if (previous!=none) assert(report.largerFirst(previous,id)==(direction==Qt::DescendingOrder));
                        previous=id;
                        seen[id]=true;
                        if (entry.has(Directory)) parents.push_back(index);
                        else assert(!model.hasChildren(index));
                    }
                }
                for (Id id:report.order) {
                    const auto &e=report.items[id];
                    const bool included=mount<0 || int(e.volume)==mount;
                    assert(seen[id]==(included && (type==ItemModel::All || e.has(Directory)==(type==ItemModel::Directories))));
                }
            }
        }
    }
    model.filter("AdVeNtUrE",ItemModel::All,-1);
    assert(model.rowCount()==2);
    assert(model.index(0,ItemModel::Drive).data()!=model.index(1,ItemModel::Drive).data());
    model.filter("Adventure",ItemModel::All,0);
    auto match=model.index(0,0);
    assert(model.rowCount()==1 && match.data()=="Adventure" && !match.parent().isValid());
    for (auto name:{"drive_c","Program Files","Adventure","Data.bin"}) {
        auto next=model.index(0,0,match);
        assert(model.rowCount(match)==1 && next.data()==name && next.parent()==match);
        match=next;
    }
    model.filter("Adventure",ItemModel::Directories,0);
    assert(model.rowCount()==1 && model.index(0,0,model.index(0,0)).data()=="drive_c");
    model.filter("Empty",ItemModel::All,-1);
    assert(model.rowCount()==1 && !model.hasChildren(model.index(0,0)));
    model.filter("Data.bin",ItemModel::All,0);
    assert(model.rowCount()==1 && !model.index(0,0).parent().isValid());
    assert(model.index(0,ItemModel::Location).data()=="Library/Games/Adventure/drive_c/Program Files/Adventure");
    model.filter("Unavailable",ItemModel::All,-1);
    assert(model.rowCount()==0);
    auto duplicate=drives;
    duplicate.volumes.push_back(drives.volumes.front());
    auto alias=scan(duplicate,true,progress,{});
    model.setReport(&alias);
    assert(model.rowCount()==5 && alias.perVolume[2].alias);
    model.filter({},ItemModel::All,2);
    assert(!model.hasChildren());
    std::stop_source cancelled;
    cancelled.request_stop();
    auto stopped=scan(drives,true,progress,cancelled.get_token());
    model.setReport(&stopped);
    for (int type:{ItemModel::All,ItemModel::Files,ItemModel::Directories}) {
        model.filter({},type,1);
        assert(model.rowCount()==0);
    }
    model.setReport(nullptr);

    // Deep indentation must leave room for the actual file name on compact screens.
    Window w(nullptr,[drives]{return drives;});
    w.resize(850,680);
    w.show();
    w.findChild<QPushButton*>("scan")->click();
    waitFor([&]{return w.findChild<QPushButton*>("details")->isEnabled();});
    w.findChild<QTabBar*>("tabs")->setCurrentIndex(2);
    auto *view=w.findChild<QTreeView*>("items");
    QApplication::processEvents();
    auto *m=view->model();
    auto deep=m->match(m->index(0,0),Qt::DisplayRole,"Deep",1,Qt::MatchExactly).value(0);
    assert(deep.isValid());
    const int originalWidth=view->columnWidth(0);
    auto leaf=deep;
    while (m->hasChildren(leaf)) {
        view->expand(leaf);
        leaf=m->index(0,0,leaf);
    }
    view->setCurrentIndex(leaf);
    QApplication::processEvents();
    assert(leaf.data()=="Last.txt" && view->visualRect(leaf).width()>=110);
    assert(view->viewport()->rect().contains(view->visualRect(leaf.siblingAtColumn(ItemModel::Size))));
    preview(w);
    w.findChild<QPushButton*>("collapseItems")->click();
    QApplication::processEvents();
    assert(!view->isExpanded(deep) && view->currentIndex()==deep);
    assert(view->indentation()==22);
    assert(view->columnWidth(0)==originalWidth);
}

// Substitute pipes for logind locks, checking that every copy of each write
// descriptor has closed before another scan starts. No real power requests.
struct PowerCalls {
    int sleep=-1,shutdown=-1;
    bool denySleep=false,denyShutdown=false;
    QDBusPendingCall operator()(const QDBusMessage &m) {
        if (m.member()=="ListActivatableNames") return QDBusPendingCall::fromCompletedCall(m.createReply());
        assert(m.member()=="Inhibit" && m.service()=="org.freedesktop.login1");
        assert(m.path()=="/org/freedesktop/login1" && m.interface()=="org.freedesktop.login1.Manager");
        const auto args=m.arguments();
        assert(args.size()==4 && args[1]=="iruixos DiskLens" && args[2].toString().contains("Stop") && args[3]=="block");
        assert(!m.isInteractiveAuthorizationAllowed() && (args[0]=="sleep" || args[0]=="shutdown"));
        bool powerOff=args[0]=="shutdown";
        if (powerOff?denyShutdown:denySleep)
            return QDBusPendingCall::fromError(QDBusError(QDBusError::AccessDenied,"Denied"));
        auto &reader=powerOff?shutdown:sleep;
        int pipe[2];
        assert(reader==-1 && pipe2(pipe,O_CLOEXEC|O_NONBLOCK)==0);
        reader=pipe[0];
        QDBusUnixFileDescriptor lock;
        lock.giveFileDescriptor(pipe[1]);
        return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{QVariant::fromValue(lock)}));
    }
    void check(bool active) {
        for (auto fd:{sleep,shutdown}) {
            if (fd==-1) {assert(denyShutdown || denySleep);continue;}
            char byte;
            int n=read(fd,&byte,1);
            if (active) assert(n<0 && errno==EAGAIN);
            else {assert(n==0);close(fd);}
        }
        if (!active) sleep=shutdown=-1;
    }
};

static QMessageBox *tryClose(Window &w) {
    assert(!w.close() && w.isVisible());
    auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    assert(box && box->objectName()=="scanCloseNotice");
    const bool stopping=w.findChild<QPushButton*>("scan")->text()=="Stopping";
    assert(box->defaultButton()->text()==(stopping?"OK":"Keep scanning"));
    assert(box->findChild<QPushButton*>("stopFromNotice")->isVisible()!=stopping);
    assert(!w.close() && QApplication::activeModalWidget()==box);
    return box;
}

static void checkMetrics() {
    ScanMetrics m;
    ScanActivity counts;
    auto record=[&](qint64 ms,uint64_t files,bool walking,bool paused) {
        counts.summary.counts.files=files;
        m.sample(ms,counts,walking,paused);
    };
    record(500,0,false,false);
    assert(m.activeMs==500 && !m.perSecond);
    record(800,100,true,false);
    record(1200,500,true,false);
    assert(!m.perSecond);
    record(1800,1100,true,false);
    assert(m.perSecond==1000);
    record(2600,1100,true,false);
    assert(m.perSecond==556);
    record(4800,1100,true,false);
    assert(m.perSecond==0);
    record(5050,1200,true,true);
    record(20000,1450,true,true);
    assert(m.activeMs==5050 && !m.perSecond);
    record(25000,1600,true,false);
    assert(m.activeMs==5050 && !m.perSecond);
    record(25500,1700,true,false);
    assert(m.activeMs==5550 && m.perSecond==200);
    record(26000,1900,false,false);
    assert(!m.perSecond);
    record(26500,1900,true,false);
    record(27000,50,true,false);
    assert(!m.perSecond);
    record(33000,6500,true,false);
    assert(!m.perSecond);

    record(38000,6500,true,false);
    assert(m.quietMs==5000);
    ++counts.summary.counts.skipped;
    record(39000,6500,true,false);
    assert(!m.quietMs);
    record(44500,6500,true,false);
    assert(m.quietMs==5500);
    ++counts.position;
    record(45000,6500,true,false);
    assert(!m.quietMs && !m.perSecond);
    record(47000,6500,true,true);
    record(59000,6500,true,false);
    assert(!m.quietMs);
    record(65000,6500,false,false);
    assert(!m.quietMs);
    record(70000,6500,true,false);
    record(76000,6501,true,false);
    assert(!m.quietMs);

    // Legacy helpers have an ordinal but no verified mount list. Don't
    // guess the helper's selected mounts or display stale folder names.
    ActivityPanel panel;
    panel.resize(380,254);
    panel.begin(true);
    panel.show();
    auto *mount=panel.findChild<QLabel*>("scanMount");
    auto *folder=panel.findChild<QLabel*>("scanFolder");
    auto *reveal=panel.findChild<QPushButton*>("showScanFolder");
    auto *volumes=panel.findChild<QLabel*>("scanVolumes");
    ScanActivity sample;
    sample.position=2;
    panel.present(sample,Progress::Walking,1000,false,false);
    assert(mount->text()=="Volume 2" && volumes->text()=="Basic progress" && !reveal->isEnabled());
    panel.clear();
    panel.begin(false);
    sample.volumes=3;
    sample.completed=1;
    sample.mount="/home";
    sample.folder="…/a\nb/<b>example</b>\t\xe2\x80\xae";
    panel.present(sample,Progress::Walking,1500,false,false);
    assert(reveal->isEnabled() && !reveal->isChecked() && mount->text()=="/home");
    assert(folder->text()=="Folder names hidden" && folder->toolTip().isEmpty());
    reveal->click();
    assert(folder->textFormat()==Qt::PlainText && folder->text().contains("<b>example</b>"));
    assert(!folder->text().contains('\n') && !folder->text().contains('\t') && !folder->text().contains(QChar(0x202e)));
    panel.present(sample,Progress::Compacting,1600,false,false);
    assert(panel.findChild<QLabel*>("scanRate")->text()=="—");
    panel.present(sample,Progress::Transferring,1800,false,false);
    assert(!reveal->isChecked() && !reveal->isEnabled() && !folder->text().contains("example"));
    panel.present(sample,Progress::Ranking,1900,false,false);
    assert(!mount->text().contains("home"));
    panel.clear();
    assert(mount->text().isEmpty() && folder->text().isEmpty());
}

static void checkActivity(Inventory drives) {
    drives.volumes[1].path="Archive";
    PowerCalls locks;
    Window w(nullptr,[&]{return drives;},{},std::ref(locks));
    w.resize(1120,820);
    w.show();
    auto *start=w.findChild<QPushButton*>("scan");
    auto *pause=w.findChild<QPushButton*>("pause");
    auto *reveal=w.findChild<QPushButton*>("showScanFolder");
    auto *folder=w.findChild<QLabel*>("scanFolder");
    auto *mount=w.findChild<QLabel*>("scanMount");
    auto *volumes=w.findChild<QLabel*>("scanVolumes");
    auto *rate=w.findChild<QLabel*>("scanRate");
    auto *elapsed=w.findChild<QLabel*>("scanElapsed");
    auto *entries=w.findChild<QLabel*>("scanEntries");
    auto *memory=w.findChild<QLabel*>("scanMemory");
    auto *details=w.findChild<QPushButton*>("details");
    w.findChild<QAction*>("classic")->trigger();
    w.findChild<QCheckBox*>("external")->click();
    slowFixture(true);
    start->click();
    assert(!reveal->isChecked() && folder->text()=="Folder names hidden");
    assert(!w.findChild<QLabel*>("helperPeak")->isVisible());
    waitFor([&]{return rate->text().endsWith("/s") && rate->text()!="0/s";});
    assert(mount->text()=="Archive" && volumes->text()=="Volume 2 of 2  ·  1 finished");
    assert(!entries->text().isEmpty() && entries->text()!="0");
    assert(QAccessible::queryAccessibleInterface(entries)->text(QAccessible::Name)==entries->text());
    assert(QAccessible::queryAccessibleInterface(folder)->text(QAccessible::Name)=="Folder names hidden");
    assert(!memory->text().isEmpty() && folder->toolTip().isEmpty() && folder->accessibleName().isEmpty());
    assert(w.findChild<QProgressBar*>()->isVisible());
    preview(w);
    reveal->click();
    waitFor([&]{return folder->text()=="…/Studio/Exports";});
    w.findChild<QAction*>("pyramid")->trigger();
    QApplication::processEvents();
    preview(w);
    w.findChild<QAction*>("disk-stack")->trigger();
    QApplication::processEvents();
    preview(w);
    w.findChild<QAction*>("circular")->trigger();
    QTest::qWait(45);
    assert(w.findChild<QWidget*>("scanDial")->isVisible() && rate->text().endsWith("/s"));
    preview(w);
    pause->click();
    const auto frozen=elapsed->text(), count=entries->text();
    QTest::qWait(300);
    assert(elapsed->text()==frozen && entries->text()==count && rate->text()=="—");
    w.resize(840,680);
    preview(w);
    assert(w.size()==QSize(840,680));
    for (auto *label:{folder,mount,volumes,rate,elapsed,entries,memory}) {
        assert(label->visibleRegion().boundingRect()==label->rect());
        assert(label->fontMetrics().horizontalAdvance(label->text())<=label->width());
    }
    reveal->click();
    assert(folder->text()=="Folder names hidden");
    pause->click();
    assert(rate->text()=="—");
    waitFor([&]{return elapsed->text()!=frozen;});
    reveal->click();
    pause->click();
    start->click();
    slowFixture(false);
    waitFor([&]{return details->isEnabled();});
    locks.check(false);
    for (auto *label:{folder,mount,volumes,rate,elapsed,entries,memory}) assert(label->text().isEmpty());
    assert(!reveal->isChecked());
    start->click();
    assert(!reveal->isChecked() && folder->text()=="Folder names hidden");
    waitFor([&]{return details->isEnabled();});
    locks.check(false);
    assert(w.close());
}

static void checkCancellation(Inventory drives) {
    // First count the statx, fstatvfs and Btrfs requests. Repeat, stopping
    // inside each one in turn. No later request may reach the same device.
    auto interruptEach=[](auto run) {
        unsigned total=0;
        for (unsigned point=0; point<=total; ++point) {
            std::stop_source stop;
            unsigned calls=0;
            storageRequest=[&](std::string_view) {
                assert(!stop.stop_requested());
                if (++calls==point) stop.request_stop();
            };
            run(stop.get_token());
            storageRequest={};
            if (point) assert(stop.stop_requested() && calls==point);
            else {total=calls;assert(total>1);}
        }
    };
    auto &mount=drives.volumes.front();
    mount.path=QDir::currentPath().toStdString()+"/Storage";
    const auto folder=mount.path+"/Projects/Design";
    for (bool selected:{false,true}) {
        interruptEach([&](std::stop_token stop) {
            Progress p;
            if (selected) p.target=ScanTarget::forFolder(drives,folder,false);
            const auto r=scan(drives,false,p,stop,folder);
            assert(r.stopped==stop.stop_requested());
            assert(r.order.size()==r.total.dirs+r.total.files && !r.total.skipped);
            if (!r.stopped) assert(r.order.size()==(selected?1:20));
        });
    }
    // A cancelled picker must never expose a partial listing or return
    // entries from an ancestor when validating a selected path.
    interruptEach([&](std::stop_token stop) {
        const auto rows=listFolders(mount,mount.path+"/Projects",stop);
        if (stop.stop_requested()) assert(rows.empty());
        else assert(rows==std::vector<std::string>{"Design"});
    });
}

static void checkSlowStop(Inventory drives) {
    // Hold a directory lookup open on the second volume. The event loop,
    // Pause, Stop and the close warning must all work while it is blocked.
    drives.volumes[1].path="Archive";
    Progress baseline;
    const auto first=scan(drives,false,baseline,{});
    QSet<QString> expected;
    for (auto id:first.order) expected.insert(display(first.path(id)));
    assert(expected.size()==20);
    std::binary_semaphore release(0);
    std::atomic<bool> blocked=false;
    PowerCalls locks;
    Window w(nullptr,[&]{
        storageRequest=[&](std::string_view name) {
            assert(!blocked); // No further lookups after the interrupted one.
            if (name=="Studio") {
                blocked=true;
                assert(release.try_acquire_for(std::chrono::seconds(15)));
            }
        };
        return drives;
    },{},std::ref(locks));
    w.resize(840,680);
    w.show();
    auto *start=w.findChild<QPushButton*>("scan");
    auto *pause=w.findChild<QPushButton*>("pause");
    auto *details=w.findChild<QPushButton*>("details");
    auto *activity=w.findChild<QWidget*>("activity");
    auto visibleText=[&](const QString &prefix) {
        for (auto *label:w.findChildren<QLabel*>())
            if (label->isVisible() && label->text().startsWith(prefix)) return true;
        return false;
    };
    w.findChild<QCheckBox*>("external")->click();
    start->click();
    waitFor([&]{return blocked && visibleText("Counts unchanged for ");});
    assert(activity->isVisible() && start->isEnabled() && pause->isEnabled());
    auto versionLink=w.findChild<QAbstractButton*>("disklensVersion");
    assert(versionLink && !versionLink->isEnabled());
    assert(visibleText("Still scanning.") && visibleText("Folder names hidden"));
    assert(w.size()==QSize(840,680));
    preview(w);
    pause->click();
    assert(visibleText("Scan paused") && !visibleText("Counts unchanged"));
    assert(!versionLink->isEnabled());
    pause->click();
    assert(visibleText("Scanning files") && !visibleText("Counts unchanged"));
    start->click();
    assert(!start->isEnabled() && !pause->isEnabled() && !details->isEnabled());
    assert(visibleText("Stopping scan…") && visibleText("Waiting for the current operation"));
    assert(!versionLink->isEnabled());
    assert(visibleText("Archive") && visibleText("Keeping partial results"));
    preview(w);
    auto *notice=tryClose(w);
    assert(notice->informativeText().contains("already been requested"));
    notice->defaultButton()->click();
    locks.check(true);
    release.release();
    waitFor([&]{return details->isEnabled();});
    assert(w.findChild<QLabel*>("status")->text().contains("Stopped · Partial results"));
    assert(versionLink->isEnabled());
    const auto model=w.findChild<QTreeView*>("items")->model();
    std::function<void(QModelIndex,QString)> visit=[&](QModelIndex parent,QString prefix) {
        for (int row=0;row<model->rowCount(parent);++row) {
            const auto item=model->index(row,0,parent);
            const auto path=prefix+"/"+item.data().toString();
            assert(expected.remove(path));
            visit(item,path);
        }
    };
    visit({},"Storage");
    assert(expected.empty());
    locks.check(false);
    assert(w.close());
}

static void checkIndicator(const Inventory &drives) {
    std::binary_semaphore release(0);
    std::atomic<int> scans=0;
    PowerCalls locks;
    Window w(nullptr,[&]{++scans;release.acquire();return drives;},{},std::ref(locks));
    w.resize(1120,820);
    w.show();
    auto *settings=w.findChild<QPushButton*>("settings");
    auto *menu=settings->findChild<QMenu*>("progressMenu");
    assert(menu && !settings->menu());
    auto *bar=w.findChild<QProgressBar*>();
    auto *dial=w.findChild<QWidget*>("scanDial");
    auto *pause=w.findChild<QPushButton*>("pause");
    auto *details=w.findChild<QPushButton*>("details");
    auto *classic=menu->findChild<QAction*>("classic");
    auto *circular=menu->findChild<QAction*>("circular");
    auto *pyramid=menu->findChild<QAction*>("pyramid");
    auto *stack=menu->findChild<QAction*>("disk-stack");
    assert(stack->text()=="Disk Stack (experimental)");
    assert(circular->text()=="Circular" && pyramid->text()=="Pyramid (experimental)");
    QTest::qWait(30);
    assert(scans==0 && !bar->isVisible() && !dial->isVisible() && settings->isVisible());
    assert(locks.sleep==-1 && locks.shutdown==-1);
    w.findChild<QPushButton*>("scan")->click();
    assert(settings->menu()==menu && settings->isEnabled() && circular->isChecked() && dial->isVisible());
    QTest::qWait(60);
    locks.check(true);
    QLabel *power=nullptr;
    for (auto text:w.findChildren<QLabel*>())
        if (text->accessibleName()=="Power management") power=text;
    assert(power && power->isVisible() && power->text().contains("shutdown locks held"));
    auto *notice=tryClose(w);
    preview(*notice);
    QTest::keyClick(notice,Qt::Key_Escape);
    assert(!QApplication::activeModalWidget() && w.isVisible());
    locks.check(true);
    assert(!classic->isChecked() && !bar->isVisible() && dial->isVisible());
    assert(!w.findChild<QLabel*>("scanMark")->isVisible());
    auto moving=dial->grab().toImage();
    QTest::qWait(100);
    assert(moving!=dial->grab().toImage());
    preview(w);
    menu->popup(settings->mapToGlobal(QPoint(0,settings->height())));
    preview(*menu);
    menu->close();
    pause->click();
    auto *home=w.findChild<QPushButton*>("home");
    assert(home->isVisible() && !home->isEnabled());
    home->click();
    assert(!w.findChild<QLabel*>("readyScope")->isVisible() && dial->isVisible());
    auto frozen=dial->grab().toImage();
    tryClose(w)->reject();
    locks.check(true);
    QTest::qWait(100);
    assert(frozen==dial->grab().toImage());
    classic->trigger();
    assert(bar->isVisible() && !dial->isVisible() && pause->text()=="Resume");
    pyramid->trigger();
    assert(pyramid->isChecked() && !bar->isVisible() && dial->isVisible());
    assert(dial->accessibleDescription().contains("Pyramid") && dial->accessibleName()=="Scan paused");
    // Changing from the much shorter Classic bar queues a layout pass.
    QApplication::processEvents();
    auto pausedPyramid=dial->grab().toImage();
    assert(pausedPyramid!=frozen);
    QTest::qWait(75);
    assert(pausedPyramid==dial->grab().toImage());
    stack->trigger();
    assert(stack->isChecked() && !pyramid->isChecked() && !bar->isVisible());
    assert(dial->accessibleDescription().contains("Disk Stack") && dial->accessibleName()=="Scan paused");
    auto pausedStack=dial->grab().toImage();
    assert(pausedStack!=pausedPyramid && pausedStack!=frozen);
    QTest::qWait(75);
    assert(pausedStack==dial->grab().toImage());
    circular->trigger();
    assert(frozen==dial->grab().toImage());
    pyramid->trigger();
    assert(pausedPyramid==dial->grab().toImage());
    pause->click();
    QTest::qWait(100);
    assert(pausedPyramid!=dial->grab().toImage() && scans==1);
    stack->trigger();
    auto spinning=dial->grab().toImage();
    QTest::qWait(75);
    assert(spinning!=dial->grab().toImage() && scans==1);
    pause->click();
    pausedStack=dial->grab().toImage();
    QTest::qWait(75);
    assert(pausedStack==dial->grab().toImage());
    pyramid->trigger();
    pausedPyramid=dial->grab().toImage();
    QTest::qWait(75);
    assert(pausedPyramid==dial->grab().toImage());
    circular->trigger();
    frozen=dial->grab().toImage();
    assert(frozen!=pausedPyramid);
    QTest::qWait(80);
    assert(frozen==dial->grab().toImage());
    w.resize(840,680);
    QApplication::processEvents();
    assert(w.width()==840 && w.height()==680);
    auto *tabs=w.findChild<QTabBar*>("tabs");
    assert(tabs->rect().contains(tabs->tabRect(2)));
    assert(dial->height()>=104 && pause->visibleRegion().boundingRect()==pause->rect());
    pause->click();
    QTest::qWait(70);
    preview(w);
    assert(scans==1 && !details->isEnabled());
    release.release();
    waitFor([&]{return details->isEnabled();});
    assert(!dial->isVisible() && circular->isChecked());
    locks.check(false);
    locks.denyShutdown=true;
    w.findChild<QPushButton*>("scan")->click();
    assert(dial->isVisible() && !bar->isVisible());
    waitFor([&]{return power->text().startsWith("Sleep lock held");});
    locks.check(true);
    pause->click();
    tryClose(w)->findChild<QPushButton*>("stopFromNotice")->click();
    assert(w.findChild<QPushButton*>("scan")->text()=="Stopping");
    assert(!tryClose(w)->findChild<QPushButton*>("stopFromNotice")->isEnabled());
    locks.check(true);
    release.release();
    waitFor([&]{return details->isEnabled();});
    assert(!QApplication::activeModalWidget() && w.isVisible());
    locks.check(false);
    assert(scans==2);
    locks.denySleep=true;
    w.findChild<QPushButton*>("scan")->click();
    waitFor([&]{return power->text().startsWith("Sleep and shutdown locks unavailable");});
    tryClose(w);
    release.release();
    waitFor([&]{return details->isEnabled();});
    assert(!power->isVisible());
    assert(!QApplication::activeModalWidget() && w.close() && !w.isVisible());
    locks.denyShutdown=locks.denySleep=false;
    {
        Window closing(nullptr,[&]{return drives;},{},std::ref(locks));
        closing.findChild<QPushButton*>("scan")->click();
        locks.check(true);
    }
    locks.check(false);
}

static void checkStates(Inventory drives) {
    {
        auto mixed=drives;
        ++mixed.volumes.front().id;
        mixed.volumes.back().external=false;
        Window partial(nullptr,[=]{return mixed;});
        partial.findChild<QPushButton*>("scan")->click();
        auto details=partial.findChild<QPushButton*>("details");
        waitFor([&]{return details->isEnabled();});
        assert(partial.findChild<QWidget*>("summary")->accessibleName().contains("Space used (partial) 80.0 MiB"));
        assert(partial.findChild<QLabel*>("status")->text().contains("Partial usage"));
        QTimer::singleShot(0,&partial,[&partial]{
            auto dialog=partial.findChild<QDialog*>();
            auto text=dialog->findChild<QPlainTextEdit*>()->toPlainText();
            assert(text.contains("Space used (partial)") && text.contains("Filesystem usage unavailable"));
            dialog->accept();
        });
        details->click();
    }
    int attempt=0;
    Window w(nullptr,[&]{
        if (++attempt==1) return Inventory{};
        if (attempt==2) throw std::runtime_error("Unavailable mounts");
        if (attempt==3) {
            auto missing=drives;
            ++missing.volumes[0].id;
            return missing;
        }
        usleep(35000);
        return drives;
    });
    auto *details=w.findChild<QPushButton*>("details");
    auto *rescan=w.findChild<QPushButton*>("scan");
    auto *status=w.findChild<QLabel*>("status");
    auto *pause=w.findChild<QPushButton*>("pause");
    for (const char *expected:{"No supported drives","Scan failed","Partial results","Stopped"}) {
        rescan->click();
        if (QString(expected)=="Stopped") {
            pause->click();
            QTest::qWait(100);
            assert(pause->text()=="Resume" && !details->isEnabled());
            rescan->click();
        }
        waitFor([&]{return details->isEnabled();});
        assert(status->text().startsWith(expected));
    }
    rescan->click();
    pause->click();
    QTest::qWait(100);
    assert(!details->isEnabled());
    pause->click();
    waitFor([&]{return details->isEnabled();});
    assert(status->text().startsWith("Scan complete"));
}
static void checkPickerCancellation() {
    // Discovery is still reading storage when Cancel closes the picker.
    // Require the picker to return before releasing that read, even if a
    // subsequent picker is about to open.
    struct Gates {std::binary_semaphore started{0},resume{0},finished{0};};
    auto gates=std::make_shared<Gates>();
    QTimer::singleShot(0,[gates]{
        auto dialog=QApplication::activeModalWidget();
        assert(dialog && dialog->objectName()=="targetDialog");
        assert(gates->started.try_acquire_for(std::chrono::seconds(4)));
        for (auto button:dialog->findChildren<QPushButton*>())
            if (button->text()=="Cancel") return button->click();
        assert(false);
    });
    auto choice=chooseTarget(nullptr,[gates]{
        gates->started.release();
        assert(gates->resume.try_acquire_for(std::chrono::seconds(4)));
        gates->finished.release();
        return Inventory{};
    },{},false,nullptr);
    assert(!choice);
    gates->resume.release();
    assert(gates->finished.try_acquire_for(std::chrono::seconds(4)));
    QApplication::processEvents();
}

static void checkPickerPrivacy(const Inventory &devices,Report &history) {
    // Give the admin-only row a distinctive raw Linux name that is absent
    // from the live filesystem. Selecting it must preserve the exact bytes.
    const std::string privateName="Priv\xff";
    const auto found=std::find_if(history.order.begin(),history.order.end(),[&](Id id) {
        return std::string_view(history.name(id))=="Music";
    });
    assert(found!=history.order.end());
    std::copy(privateName.begin(),privateName.end(),history.names.begin()+history.items[*found].offset);
    auto pick=[&](bool admin,bool expectPrivate) {
        QTimer::singleShot(0,[&] {
            auto dialog=QApplication::activeModalWidget();
            assert(dialog);
            auto start=dialog->findChild<QPushButton*>("startTarget");
            waitFor([&]{return start->isEnabled();});
            dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(3);
            auto tree=dialog->findChild<QTreeView*>("targetBrowser");
            auto model=tree->model();
            auto root=model->index(0,0);
            tree->expand(root);
            waitFor([&]{return model->rowCount(root)==7;});
            QModelIndex row;
            for (int i=0;i<model->rowCount(root);++i) {
                auto child=model->index(i,0,root);
                assert(child.data()!="Historical");
                if (child.data()==display(privateName)) row=child;
            }
            assert(row.isValid()==expectPrivate);
            if (row.isValid()) {
                tree->setCurrentIndex(row);
                start->click();
            } else dialog->close();
        });
        return chooseTarget(nullptr,[devices]{return devices;},{},admin,std::make_shared<Report>(history));
    };
    auto picked=pick(true,true);
    assert(picked && picked->target.folder==devices.volumes[0].path+"/"+privateName);
    assert(!pick(false,false));
    ++history.volumes[0].id; // The same mount path now refers to a different mount.
    assert(!pick(true,false));
}

static void checkTargets(Inventory devices) {
    const auto base=QDir::currentPath().toStdString();
    for (auto &m:devices.volumes) m.path=base+"/"+m.path;
    const auto &storage=devices.volumes.front();
    const auto &usb=devices.volumes.back();
    auto query=[&](const std::string &path,bool external=false) {
        Progress p;
        p.target=ScanTarget::forFolder(devices,path,external);
        assert(ScanTarget::decode(p.target.encode())==p.target);
        auto report=scan(devices,external,p,{},base);
        verifyMapTotals(report);
        assert(report.targeted && report.summary().used==report.perVolume.at(0).liveBytes());
        assert(p.snapshot().used==report.summary().used && !p.snapshot().capacity);
        return report;
    };
    auto fails=[](auto check) {
        try { check(); }
        catch (const TargetError &) {return;}
        assert(false);
    };
    auto focused=query(storage.path+"/Movies/");
    auto children=listFolders(storage,storage.path,{});
    std::sort(children.begin(),children.end());
    assert((children==std::vector<std::string>{".cache","Documents","Downloads","Movies","Music","Pictures","Projects"}));
    assert(listFolders(storage,storage.path+"/Projects",{})==std::vector<std::string>{"Design"});
    assert(listFolders(storage,storage.path+"/Movies",{}).empty());
    fails([&]{listFolders(storage,storage.path+"/shortcut",{});});
    fails([&]{listFolders(storage,storage.path+"/Historical",{});});
    fixtureUnknownSnapshot("Storage/Music");
    const auto unknown=listFolders(storage,storage.path,{});
    assert(std::find(unknown.begin(),unknown.end(),"Music")==unknown.end());
    fixtureUnknownSnapshot(nullptr);
    auto replaced=storage;
    ++replaced.id;
    fails([&]{listFolders(replaced,storage.path,{});});
    assert(focused.volumes.size()==1 && focused.volumes[0].path==storage.path);
    assert(focused.folder==storage.path+"/Movies" && focused.total.files==2 && !focused.total.dirs);
    assert(focused.path(focused.order[0])==storage.path+"/Movies/Aurora.mkv");
    assert(focused.space().used==80*1024*1024 && focused.total.bytes<focused.space().used);
    auto direct=query(usb.path,true);
    assert(direct.total.files==1 && direct.folder.empty() && direct.volumes[0].external);
    auto selected=query(storage.path);
    auto unmeasured=devices;
    unmeasured.volumes.front().source.clear(); // No usable Btrfs filesystem identity.
    Progress noCapacity;
    noCapacity.target=ScanTarget::forFolder(unmeasured,storage.path,false);
    const auto independent=scan(unmeasured,false,noCapacity,{});
    assert(!independent.space().capacity && independent.space().unavailable==1);
    assert(independent.summary().used==selected.total.bytes && !independent.summary().partialUsage);
    Progress historical;
    historical.target=ScanTarget::forFolder(devices,storage.path,false);
    historical.includeSnapshots=true;
    auto history=scan(devices,false,historical,{});
    assert(history.total.bytes>selected.total.bytes && history.summary().used==selected.total.bytes);
    assert(!history.summary().capacity && historical.snapshot().used==history.summary().used);
    assert(history.space().capacity==128*1024*1024 && !history.summary().partialUsage);
    checkPickerCancellation();
    checkPickerPrivacy(devices,history);
    auto restricted=devices;
    const auto mount=base+"/Restricted";
    restricted.volumes.front().path=mount;
    auto own=ScanTarget::forFolder(restricted,mount+"/Home",false);
    assert(listFolders(restricted.volumes.front(),mount,{},own)==std::vector<std::string>{"Home"});
    fails([&]{listFolders(restricted.volumes.front(),mount,{},ScanTarget::forFolder(devices,storage.path+"/Music",false));});
    auto partial=[&](bool selected) {
        Progress p;
        if (selected) p.target=ScanTarget::forFolder(restricted,mount,false);
        return scan(restricted,false,p,{},mount+"/Home");
    };
    for (bool selected:{false,true}) {
        auto r=partial(selected);
        verifyMapTotals(r);
        assert(r.total.skipped && r.total.files==1 && r.path(r.order.front())==mount+"/Home/Document");
        assert(r.summary().partialUsage==selected);
        assert(r.summary().used==(selected?r.total.bytes:r.space().used));
    }
    restricted.volumes.back().path=mount+"/Home";
    assert(!partial(true).total.files && !partial(false).total.files);
    const auto unavailable=partial(true);
    assert(!unavailable.summary().hasUsage());
    MapLevel skipped;
    skipped.load(&unavailable,false,none);
    assert(!skipped.measured && skipped.rows.size()==1 && !skipped.hasSize(skipped.rows[0]));
    auto library=devices;
    library.volumes.front().path=base+"/Library";
    Progress empty;
    empty.target=ScanTarget::forFolder(library,base+"/Library/Games/Empty",false);
    const auto blank=scan(library,false,empty,{}).summary();
    assert(blank.hasUsage() && !blank.used && !blank.capacity && !blank.partialUsage);
    auto live=query(storage.path+"/Projects/Design");
    assert(live.total.files==1 && live.path(live.order.front()).ends_with("/Projects/Design/Atlas.psd"));
    auto unverified=devices;
    unverified.volumes[0].path=base+"/Mount0";
    Progress limited;
    limited.budget=8192;
    limited.target=ScanTarget::forFolder(unverified,base+"/Mount0",false);
    auto condensed=scan(unverified,false,limited,{});
    assert(condensed.condensed());
    assert(condensed.summary().used==condensed.total.bytes && !condensed.summary().partialUsage);
    assert(limited.snapshot().used==condensed.summary().used);
    std::stop_source stop;
    limited.onStage=[&](Progress::Stage stage){
        if (stage==Progress::Compacting) stop.request_stop();
    };
    auto interrupted=scan(unverified,false,limited,stop.get_token());
    assert(interrupted.totalsOnly() && interrupted.summary().partialUsage && limited.snapshot().partialUsage);
    assert(interrupted.summary().used==interrupted.total.bytes && !interrupted.summary().capacity);
    auto branch=std::find_if(condensed.order.begin(),condensed.order.end(),[&](Id id){
        return condensed.items[id].has(Condensed) && condensed.name(id)==std::string_view("Child");
    });
    assert(branch!=condensed.order.end());
    Progress detailed;
    detailed.target=ScanTarget::forFolder(unverified,condensed.path(*branch),false);
    const auto expanded=scan(unverified,false,detailed,{});
    assert(!expanded.condensed() && expanded.total.files==13);
    auto scope=ScanTarget::forFolder(devices,storage.path+"/Movies",false);
    auto bytes=scope.encode();
    fails([&]{ScanTarget::decode({});});
    fails([&]{ScanTarget::decode(bytes.substr(0,bytes.size()-1));});
    fails([&]{ScanTarget::decode(std::string(ScanTarget::maxBytes+1,'a'));});
    fails([&]{query(usb.path);});
    for (auto path:{"/../Travel","/./Movies","/shortcut","/cycle/Movies","/gone","/Movies/Aurora.mkv","/Historical","/pipe"})
        fails([&]{query(storage.path+path);});
    fails([&]{query(storage.path+"2/Movies");});
    fails([&]{query("Storage/Movies");});
    auto stale=devices;
    ++stale.volumes[0].id;
    fails([&]{scope.select(stale,false);});
    auto nested=devices;
    nested.volumes.back().path=scope.folder;
    fails([&]{scope.select(nested,false);});
    fails([&]{scope.select(nested,true);});
    auto remote=devices;
    remote.excluded.push_back({nested.volumes.back(),"Network"});
    fails([&]{scope.select(remote,true);});
    auto group=ScanTarget{{MountRef(usb),MountRef(storage)},{}};
    assert(group.select(devices,true).volumes.front().path==storage.path);
    fails([&]{group.select(devices,false);});
    group.mounts.push_back(MountRef(storage));
    fails([&]{group.select(devices,true);});

    std::atomic<bool> block=false;
    std::binary_semaphore resume(0);
    Window w(nullptr,[&]{
        if (block.exchange(false)) resume.acquire();
        return devices;
    });
    w.resize(1000,760);
    w.show();
    auto target=w.findChild<QPushButton*>("target");
    auto scanButton=w.findChild<QPushButton*>("scan");
    auto summary=w.findChild<QWidget*>("summary");
    auto checkUsage=[&](uint64_t bytes,bool partial=false) {
        const auto description=summary->accessibleName();
        const QString title=partial?"Space used (partial) ":"Space used ";
        assert(description.startsWith(title+amount(bytes)+" Live files and folders"));
        assert(!description.contains("fstatvfs") && !description.contains(" of "));
        assert(summary->toolTip().contains("whole-filesystem usage"));
    };
    auto model=w.findChild<QTreeView*>("items")->model();
    auto ready=[&]{waitFor([&]{return target->isEnabled();});};
    scanButton->click();
    ready();
    auto pick=[&](int tab,auto configure) {
        QTimer::singleShot(0,&w,[&]{
            auto box=w.findChild<QDialog*>("targetDialog");
            assert(box);
            auto go=box->findChild<QPushButton*>("startTarget");
            waitFor([&]{return go->isEnabled();});
            box->findChild<QTabBar*>("targetTabs")->setCurrentIndex(tab);
            configure(box,go);
        });
        target->click();
    };
    pick(1,[&](QDialog *box,QPushButton *go){
        auto mounts=box->findChild<QTreeWidget*>("targetMounts");
        assert(mounts->topLevelItemCount()==2 && mounts->topLevelItem(1)->isDisabled());
        checkBranchArrow(mounts,mounts->model()->index(0,0));
        go->click();
        assert(box->isVisible());
        mounts->topLevelItem(0)->setCheckState(0,Qt::Checked);
        box->findChild<QTabBar*>("targetTabs")->setCurrentIndex(0);
        box->findChild<QTabBar*>("targetTabs")->setCurrentIndex(1);
        assert(mounts->topLevelItem(0)->child(0)->checkState(0)==Qt::Checked);
        preview(*box);
        box->findChild<QCheckBox*>("targetExternal")->click();
        assert(!mounts->topLevelItem(1)->isDisabled());
        auto internal=mounts->topLevelItem(0),external=mounts->topLevelItem(1);
        auto header=mounts->header();
        QTest::mouseClick(header->viewport(),Qt::LeftButton,{},
                          {header->sectionViewportPosition(2)+10,header->height()/2});
        assert(mounts->topLevelItem(0)==external && internal->child(0)->checkState(0)==Qt::Checked);
        external->child(0)->setCheckState(0,Qt::Checked);
        internal->setCheckState(0,Qt::Unchecked);
        go->click();
    });
    ready();
    assert(model->rowCount()==1 && model->index(0,0).data()=="External.txt");
    checkUsage(direct.total.bytes);
    pick(3,[&](QDialog *box,QPushButton *go){
        auto browser=box->findChild<QTreeView*>("targetBrowser");
        auto root=browser->model()->index(0,0);
        browser->expand(root);
        waitFor([&]{return browser->model()->rowCount(root)==7;});
        browser->setCurrentIndex(browser->model()->index(1,0,root));
        assert(box->findChild<QLineEdit*>("targetPath")->text().endsWith("/Storage/Documents"));
        browser->scrollToTop();
        QTest::qWait(220); // Let the clear button finish its fade before capturing the preview.
        preview(*box);
        box->findChild<QLineEdit*>("targetPath")->setText("~/Storage/Movies");
        go->click();
    });
    ready();
    assert(model->rowCount()==2 && model->index(0,0).data()=="Aurora.mkv");
    checkUsage(focused.total.bytes);
    auto tree=w.findChild<QTreeView*>("tree");
    assert(tree->model()->index(0,0).data().toString().endsWith("/Storage/Movies"));
    assert(tree->model()->index(0,0,tree->model()->index(0,0)).data()=="Aurora.mkv");
    preview(w);
    auto *tabs=w.findChild<QTabBar*>("tabs");
    tabs->setCurrentIndex(2);
    auto items=w.findChild<QTreeView*>("items");
    items->setCurrentIndex(model->index(1,0));
    auto home=w.findChild<QPushButton*>("home");
    auto back=w.findChild<QPushButton*>("backToResults");
    home->click();
    assert(w.findChild<QLabel*>("readyScope")->text().endsWith("/Storage/Movies"));
    assert(!w.findChild<QCheckBox*>("external")->isVisible());
    assert(back->isVisible() && !w.findChild<QLabel*>("scopeLabel")->isVisible());
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("targetDialog");
        waitFor([&]{return dialog->findChild<QPushButton*>("startTarget")->isEnabled();});
        assert(dialog->findChild<QLineEdit*>("targetPath")->text().endsWith("/Storage/Movies"));
        dialog->reject();
    });
    target->click();
    assert(back->isVisible() && scanButton->text()=="Start scan");
    back->click();
    assert(tabs->currentIndex()==2 && items->currentIndex().data()=="River crossing.mp4");
    assert(w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Storage/Movies"));
    checkUsage(focused.total.bytes);
    block=true;
    scanButton->click();
    waitFor([&]{return !block;});
    scanButton->click();
    resume.release();
    ready();
    assert(tabs->currentIndex()==2 && items->currentIndex().data()=="River crossing.mp4");
    checkUsage(focused.total.bytes);
    pick(0,[](QDialog *,QPushButton *go){go->click();});
    ready();
    assert(model->rowCount()==7 && w.findChild<QCheckBox*>("external")->isVisible());
    assert(summary->accessibleName().startsWith("Space used 80.0 MiB of 128.0 MiB Queried via fstatvfs()"));
    tabs->setCurrentIndex(2);
    QApplication::processEvents();
    QTimer::singleShot(0,&w,[]{
        auto menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        auto action=menu->findChild<QAction*>("focusFolder");
        assert(action && action->isEnabled());
        menu->setActiveAction(action);
        QTest::keyClick(menu,Qt::Key_Return);
    });
    items->customContextMenuRequested(items->visualRect(model->index(0,0)).center());
    ready();
    assert(model->rowCount()==2 && model->index(0,0).data()=="Aurora.mkv");
    pick(3,[&](QDialog *box,QPushButton *go){
        box->findChild<QLineEdit*>("targetPath")->setText("~/Storage/shortcut");
        go->click();
    });
    bool warned=false;
    QTimer dismiss;
    QObject::connect(&dismiss,&QTimer::timeout,[&]{
        if (auto box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warned=true;
            box->accept();
        }
    });
    dismiss.start(5);
    ready();
    assert(warned);
    assert(model->rowCount()==2 && w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Movies"));
    checkUsage(focused.total.bytes);

    // Two mounts on one Btrfs device, one inaccessible. Count the readable
    // branch once, even with snapshots enabled or a duplicate mount selected.
    auto inaccessible=storage;
    inaccessible.path=mount;
    inaccessible.root="/@restricted";
    devices.volumes.push_back(inaccessible);
    pick(1,[](QDialog *box,QPushButton *go) {
        auto drive=box->findChild<QTreeWidget*>("targetMounts")->topLevelItem(0);
        assert(drive->childCount()==2);
        drive->setCheckState(0,Qt::Checked);
        go->click();
    });
    ready();
    assert(w.findChild<QLabel*>("scopeLabel")->text().startsWith("2 mounts"));
    checkUsage(selected.total.bytes,true);
    assert(tree->model()->index(1,TreeModel::Size).data()=="—");
    preview(w);
    w.findChild<QCheckBox*>("snapshots")->click();
    assert(target->isEnabled());
    scanButton->click();
    ready();
    checkUsage(selected.total.bytes,true);
    auto ranks=w.findChild<QTabBar*>("rankScope");
    assert(ranks->isVisible());
    ranks->setCurrentIndex(1);
    checkUsage(selected.total.bytes,true);
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>();
        const auto info=dialog->findChild<QPlainTextEdit*>()->toPlainText();
        assert(info.contains("Space used (partial)  ·  "+amount(selected.total.bytes)));
        assert(info.contains("Whole filesystem usage  ·  80.0 MiB of 128.0 MiB"));
        assert(info.contains("Queried via fstatvfs()") && info.contains("Snapshot references"));
        assert(info.contains("Live entries  ·  Unavailable"));
        assert(info.contains("Shares storage with"));
        dialog->accept();
    });
    w.findChild<QPushButton*>("details")->click();

    auto duplicate=devices.volumes.front();
    duplicate.path=base+"/Storage/Projects";
    devices.volumes.back()=duplicate;
    pick(1,[](QDialog *box,QPushButton *go){
        box->findChild<QTreeWidget*>("targetMounts")->topLevelItem(0)->setCheckState(0,Qt::Checked);
        go->click();
    });
    ready();
    checkUsage(selected.total.bytes);
    assert(tree->model()->index(1,TreeModel::Type).data()=="Already counted");
}

static void checkChooseLaunch(const Inventory &inventory) {
    // The picker may discover devices before confirmation. Only the second
    // inventory should be used for the directory traversal.
    auto drives=inventory;
    for (auto &m:drives.volumes) m.path=QDir::currentPath().toStdString()+"/"+m.path;
    auto library=drives.volumes.front();
    library.path=QDir::currentPath().toStdString()+"/Library";
    library.fs="ext4";
    drives.volumes.push_back(library);
    {
        std::atomic<int> inventoryCalls=0;
        PowerCalls locks;
        Window cancelled(nullptr,[&]{++inventoryCalls;return drives;},{},std::ref(locks));
        cancelled.show();
        QTimer::singleShot(0,&cancelled,[&]{
            auto dialog=cancelled.findChild<QDialog*>("targetDialog");
            assert(dialog);
            waitFor([&]{return dialog->findChild<QPushButton*>("startTarget")->isEnabled();});
            dialog->reject();
        });
        QApplication::processEvents();
        assert(cancelled.isVisible() && inventoryCalls==1 && !QApplication::activeModalWidget());
        assert(cancelled.findChild<QPushButton*>("scan")->text()=="Start scan");
        assert(locks.sleep==-1 && locks.shutdown==-1 && cancelled.close());
    }
    std::atomic<int> calls=0;
    Window w(nullptr,[&]{++calls;return drives;});
    w.show();
    assert(calls==0);
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("targetDialog");
        assert(dialog && !dialog->findChild<QTreeView*>("targetBrowser"));
        auto start=dialog->findChild<QPushButton*>("startTarget");
        waitFor([&]{return start->isEnabled();});
        assert(calls==1 && !dialog->findChild<QCheckBox*>("targetExternal")->isChecked());
        dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(3);
        auto tree=dialog->findChild<QTreeView*>("targetBrowser");
        assert(tree && tree->model()->rowCount()==2 && calls==1);
        dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(2);
        start->click();
    });
    waitFor([&]{return calls==2 && w.findChild<QPushButton*>("details")->isEnabled();});
    assert(w.findChild<QTreeView*>("items")->model()->rowCount()==2);
    assert(w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Storage/Movies"));
    const auto summary=w.findChild<QWidget*>("summary")->accessibleName();
    assert(summary.contains("Live files and folders") && !summary.contains(" of "));

    // Home was the only scope ever scanned. Clearing it must give us the
    // current mount roots, even without a previous all-drives report.
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("targetDialog");
        auto start=dialog->findChild<QPushButton*>("startTarget");
        waitFor([&]{return start->isEnabled();});
        auto tabs=dialog->findChild<QTabBar*>("targetTabs");
        assert(tabs->currentIndex()==2);
        tabs->setCurrentIndex(3);
        auto path=dialog->findChild<QLineEdit*>("targetPath");
        auto browser=dialog->findChild<QTreeView*>("targetBrowser");
        assert(browser && path->text().endsWith("/Storage/Movies"));
        auto model=browser->model();
        path->selectAll();
        QTest::keyClick(path,Qt::Key_Backspace);
        QTest::keyClick(path,Qt::Key_Tab);
        QApplication::processEvents();
        assert(path->text().isEmpty() && model->rowCount()==2);
        assert(model->index(0,0).data()==display(drives.volumes.front().path));
        assert(model->index(1,0).data()==display(library.path));
        start->click();
        assert(dialog->isVisible() && calls==3); // A blank path never starts an all-drives scan.
        auto external=dialog->findChild<QCheckBox*>("targetExternal");
        external->click();
        assert(model->rowCount()==3 && model->index(1,0).data().toString().endsWith("/Travel"));
        external->click();
        assert(model->rowCount()==2);

        auto storage=model->index(0,0);
        browser->expand(storage);
        waitFor([&]{return model->rowCount(storage)==7;});
        const auto music=model->index(4,0,storage);
        assert(music.data()=="Music");
        browser->scrollTo(music);
        QTest::mouseClick(browser->viewport(),Qt::LeftButton,{},browser->visualRect(music).center());
        assert(path->text()==display(drives.volumes.front().path)+"/Music");
        auto clear=path->findChild<QToolButton*>();
        waitFor([&]{return clear && clear->isVisible();});
        QTest::mouseClick(clear,Qt::LeftButton);
        QTest::mouseClick(dialog,Qt::LeftButton,{},QPoint(15,15));
        assert(path->text().isEmpty() && model->rowCount()==2 && !browser->isExpanded(model->index(0,0)));
        assert(!browser->selectionModel()->hasSelection());

        path->setFocus();
        QTest::keyClicks(path,"~");
        QTest::keyClick(path,Qt::Key_Tab);
        waitFor([&]{
            auto root=model->index(0,0);
            return model->rowCount()==1 && root.data().toString().endsWith("/Storage/Movies")
                && model->index(0,0,root).data()=="No subfolders";
        });
        path->clear();
        assert(model->rowCount()==2);
        browser->expand(model->index(0,0));
        path->setText("/invalid");
        path->clear(); // An outstanding result must not attach to the new rows.
        QTest::qWait(25);
        assert(model->rowCount()==2 && !model->rowCount(model->index(0,0)));
        assert(calls==3);
        dialog->reject();
    });
    w.findChild<QPushButton*>("target")->click();
    assert(calls==3 && w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Storage/Movies"));

    // Browse into a previously unscanned mount, then scan just that folder.
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("targetDialog");
        auto start=dialog->findChild<QPushButton*>("startTarget");
        waitFor([&]{return start->isEnabled();});
        dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(3);
        auto path=dialog->findChild<QLineEdit*>("targetPath");
        auto browser=dialog->findChild<QTreeView*>("targetBrowser");
        auto model=browser->model();
        path->clear();
        auto other=model->index(1,0);
        browser->expand(other);
        waitFor([&]{return model->rowCount(other)==2;});
        auto games=model->index(1,0,other);
        assert(games.data()=="Games");
        browser->expand(games);
        waitFor([&]{return model->rowCount(games)==2;});
        browser->setCurrentIndex(model->index(0,0,games));
        assert(path->text()==display(library.path)+"/Games/Adventure" && calls==4);
        start->click();
    });
    w.findChild<QPushButton*>("target")->click();
    waitFor([&]{return calls==5 && w.findChild<QPushButton*>("details")->isEnabled();});
    assert(w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Library/Games/Adventure"));
    assert(w.findChild<QTreeView*>("items")->model()->rowCount()==1);

    // Repeat the usual All drives -> Home -> Folder sequence. The inventory
    // may change between dialogs, so an old all-drives report is insufficient.
    auto choose=[&](int tab,auto inspect){
        QTimer::singleShot(0,&w,[&] {
            auto dialog=w.findChild<QDialog*>("targetDialog");
            auto start=dialog->findChild<QPushButton*>("startTarget");
            waitFor([&]{return start->isEnabled();});
            dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(tab);
            inspect(dialog,start);
        });
        w.findChild<QPushButton*>("target")->click();
        waitFor([&]{return w.findChild<QPushButton*>("details")->isEnabled();});
    };
    choose(0,[](QDialog *,QPushButton *start){start->click();});
    choose(3,[](QDialog *dialog,QPushButton *start){
        assert(dialog->findChild<QTreeView*>("targetBrowser")->model()->rowCount()==2);
        dialog->findChild<QTabBar*>("targetTabs")->setCurrentIndex(2);
        start->click();
    });
    assert(w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Storage/Movies"));
    auto extra=library;
    extra.path=QDir::currentPath().toStdString()+"/NewMount";
    drives.volumes.push_back(extra);
    choose(3,[&](QDialog *dialog,QPushButton *){
        auto path=dialog->findChild<QLineEdit*>("targetPath");
        auto tree=dialog->findChild<QTreeView*>("targetBrowser");
        auto model=tree->model();
        assert(path->text().endsWith("/Storage/Movies"));
        path->selectAll();
        QTest::keyClick(path,Qt::Key_Delete);
        QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},tree->viewport()->rect().bottomRight()-QPoint(8,8));
        assert(path->text().isEmpty() && model->rowCount()==3);
        auto added=model->index(2,0);
        assert(added.data()==display(extra.path));
        tree->expand(added);
        waitFor([&]{return model->rowCount(added)==600;});
        assert(model->index(599,0,added).data()=="Folder599");
        dialog->reject();
    });
    assert(calls==10 && w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Storage/Movies"));
}

static void checkProfiles(const Inventory &drives) {
    using namespace std::chrono;
    static_assert(ScanProfile{}.pacing()==Pacing{15,12});
    static_assert(ScanProfile{ScanProfile::Eco,{}}.pacing()==Pacing{19,24});
    static_assert(ScanProfile{ScanProfile::Performance,{}}.pacing()==Pacing{15,3});
    static_assert(ScanProfile{ScanProfile::Custom,{0,0}}.pacing()==Pacing{});
    for (auto pacing:{Pacing{15,2},Pacing{},Pacing{19,30}}) {
        ScanControl control;
        control.pacing=pacing;
        auto start=steady_clock::now();
        control.rest({},true);
        assert(steady_clock::now()-start>=milliseconds(pacing.breakMs));
        control.setPaused(true);
        std::stop_source stopped;
        stopped.request_stop();
        control.rest(stopped.get_token(),true);
        control.setPaused(false);
    }
    std::jthread inherited([]{
        lowerWorkerPriority({19,30});
        assert(getpriority(PRIO_PROCESS,0)==19);
        lowerWorkerPriority({15,3});
        assert(getpriority(PRIO_PROCESS,0)==19);
    });
    inherited.join();
    std::atomic<int> starts=0,priority=-1;
    const int desktopNice=getpriority(PRIO_PROCESS,0);
    PowerCalls locks;
    Window w(nullptr,[&]{
        priority=getpriority(PRIO_PROCESS,0);
        ++starts;
        return drives;
    },{},std::ref(locks));
    w.resize(840,680);
    w.show();
    auto profile=w.findChild<QPushButton*>("profile");
    auto edit=w.findChild<QAction*>("scanProfile");
    auto run=w.findChild<QPushButton*>("scan");
    auto details=w.findChild<QPushButton*>("details");
    auto message=w.findChild<QLabel*>("scanNotice");
    assert(profile->isVisible() && profile->text()=="Balanced" && edit->isEnabled());
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("profileDialog");
        assert(dialog && dialog->width()<=w.width() && dialog->height()<=w.height());
        auto tabs=dialog->findChild<QTabBar*>("profileTabs");
        auto cpu=dialog->findChild<QSlider*>("profileNice");
        auto pause=dialog->findChild<QSlider*>("profileBreak");
        assert(!cpu->isEnabled() && !pause->isEnabled() && cpu->value()==15 && pause->value()==12);
        preview(*dialog);
        QTest::mouseClick(tabs,Qt::LeftButton,{},tabs->tabRect(ScanProfile::Eco).center());
        assert(cpu->value()==19 && pause->value()==24);
        tabs->setCurrentIndex(ScanProfile::Performance);
        assert(cpu->value()==15 && pause->value()==3);
        tabs->setCurrentIndex(ScanProfile::Custom);
        assert(cpu->isEnabled() && pause->isEnabled());
        cpu->setValue(99);
        pause->setValue(0);
        assert(cpu->value()==19 && pause->value()==2);
        cpu->setValue(0);
        pause->setValue(99);
        assert(cpu->value()==15 && pause->value()==30);
        cpu->setValue(18);
        pause->setValue(8);
        tabs->setCurrentIndex(ScanProfile::Balanced);
        tabs->setCurrentIndex(ScanProfile::Custom);
        assert(cpu->value()==18 && pause->value()==8);
        preview(*dialog);
        QTest::keyClick(dialog,Qt::Key_Escape);
    });
    profile->click();
    assert(starts==0 && profile->text()=="Balanced" && !message->isVisible());
    auto choose=[&](ScanProfile choice) {
        QTimer::singleShot(0,&w,[&]{
            auto dialog=w.findChild<QDialog*>("profileDialog");
            auto tabs=dialog->findChild<QTabBar*>("profileTabs");
            tabs->setCurrentIndex(choice.mode);
            if (choice.mode==ScanProfile::Custom) {
                dialog->findChild<QSlider*>("profileNice")->setValue(choice.custom.niceLevel);
                dialog->findChild<QSlider*>("profileBreak")->setValue(choice.custom.breakMs);
            }
            dialog->findChild<QPushButton*>("applyProfile")->click();
        });
        if (profile->isVisible()) profile->click();
        else edit->trigger();
        assert(message->isVisible() && edit->text().contains(profileName(choice.mode)));
        assert(locks.sleep==-1 && locks.shutdown==-1);
    };
    QString prior;
    int count=0;
    for (const auto &choice:{ScanProfile{ScanProfile::Custom,{18,8}},ScanProfile{ScanProfile::Eco,{}},
                             ScanProfile{ScanProfile::Performance,{}},ScanProfile{}}) {
        choose(choice);
        assert(starts==count);
        if (count>0) {
            assert(details->isEnabled() && run->toolTip().contains("displayed results are unchanged"));
            QTimer::singleShot(0,&w,[&]{
                auto dialog=w.findChild<QDialog*>();
                assert(dialog->findChild<QPlainTextEdit*>()->toPlainText().contains(prior));
                dialog->accept();
            });
            details->click();
        }
        run->click();
        assert(!edit->isEnabled() && !profile->isEnabled() && !message->isVisible());
        assert(w.findChild<QLabel*>("status")->text().startsWith(profileName(choice.mode)));
        waitFor([&]{return details->isEnabled();});
        locks.check(false);
        ++count;
        assert(edit->isEnabled() && starts==count && priority==std::max(desktopNice,int(choice.pacing().niceLevel)));
        assert(w.findChild<QTreeView*>("items")->model()->rowCount()==7);
        assert(getpriority(PRIO_PROCESS,0)==desktopNice && w.size()==QSize(840,680));
        prior=profileSummary(choice);
    }
}

static int checkPreference(int argc,char **argv) {
    // The Python harness supplies a fresh home. Never use the developer's settings.
    assert(qgetenv("HOME")==QDir::currentPath().toLocal8Bit());
    assert(!qEnvironmentVariableIsSet("XDG_CONFIG_HOME") || qgetenv("XDG_CONFIG_HOME")==qgetenv("HOME")+"/settings");
    Preferences preference;
    assert(restrictFilesystem());
    assert(open("canary",O_WRONLY|O_CLOEXEC)<0);
    assert(open("settings/iruixos-disklens.conf",O_WRONLY|O_CLOEXEC|O_NONBLOCK)<0);
    assert(open("settings/other",O_CREAT|O_WRONLY|O_CLOEXEC,0600)<0);
    const auto desktopScale=qgetenv("QT_SCALE_FACTOR").toDouble();
    applyScale(preference.load().scale);
    assert(qAbs(qgetenv("QT_SCALE_FACTOR").toDouble()-desktopScale*preference.load().scale/100.)<1e-6);
    QApplication app(argc,argv);
    configureApp();
    auto args=app.arguments();
    PowerCalls locks;
    Window w(&preference,[]{return Inventory{};},{},std::ref(locks));
    w.show();
    assert(w.findChild<QAction*>(args.at(2))->isChecked());
    assert(theme::current()==preference.load().theme && w.palette().color(QPalette::Window)==colors.page);
    if (args.contains("--expect-highlight"))
        assert(preference.load().highlight==args.at(args.indexOf("--expect-highlight")+1).toUInt(nullptr,16));
    if (args.contains("--expect-theme"))
        assert(int(theme::current())==args.at(args.indexOf("--expect-theme")+1).toInt());
    if (args.contains("--settings")) {
        const auto action=args.at(args.indexOf("--settings")+1);
        const auto old=preference.load();
        assert(preference.writable()!=args.contains("--unsaved"));
        assert(w.findChild<QTabBar*>("rankLimit")->currentIndex()==
               (old.rankCount==20?2:old.rankCount==10?1:0));
        assert(w.findChild<QTreeView*>("tree")->isColumnHidden(TreeModel::Share)==!old.percentages);
        QTimer::singleShot(0,&w,[&]{
            auto d=w.findChild<QDialog*>("settingsDialog");
            assert(d && d->isVisible());
            auto combo=[&](const char *id){return d->findChild<QComboBox*>(id);};
            auto check=[&](const char *id){return d->findChild<QCheckBox*>(id);};
            auto themes=d->findChild<QButtonGroup*>("themePicker");
            assert(themes && themes->checkedId()==int(old.theme));
            auto indicator=combo("progressStyle");
            assert(indicator->count()==4 && indicator->itemText(0)=="Classic bar");
            assert(indicator->itemText(1)=="Circular" && indicator->itemText(2)=="Pyramid (experimental)");
            assert(indicator->itemText(3)=="Disk Stack (experimental)");
            assert(indicator->currentText()==w.findChild<QAction*>(args.at(2))->text());
            assert(combo("uiScale")->currentData()==old.scale);
            assert(combo("sizeUnits")->currentIndex()==old.sizes.decimal);
            assert(combo("precision")->currentIndex()==old.sizes.precision+1);
            assert(combo("landingTab")->currentIndex()==old.landingTab);
            assert(check("rememberSettings")->isChecked()==old.remember);
            assert(check("rememberSettings")->isEnabled()==preference.writable());
            assert(check("hideFolders")->isChecked()==old.hideFolders);
            assert(check("reducedMotion")->isChecked()==old.reducedMotion);
            assert(check("protectSleep")->isChecked()==old.protectSleep);
            assert(check("protectShutdown")->isChecked()==old.protectShutdown);
            if (action=="theme" || action=="skyline" || action=="cancel") {
                auto choice=action=="skyline"?Theme::Skyline:Theme::Light;
                themes->button(int(choice))->click();
                assert(theme::current()==choice && preference.load()==old);
            }
            if (action=="race") {
                auto other=old;
                other.theme=Theme::Glacier;
                assert(preference.save(old,other));
                combo("landingTab")->setCurrentIndex(2);
            }
            else if (action=="developer") {
                themes->button(int(Theme::Developer))->click();
                QTimer::singleShot(0,d,[&]{
                    auto highlight=d->findChild<QDialog*>("highlightDialog");
                    assert(highlight && QApplication::activeModalWidget()==highlight);
                    highlight->findChild<QButtonGroup*>("highlightPresets")->button(1)->click();
                    highlight->findChild<QPushButton*>("highlightApply")->click();
                });
                d->findChild<QPushButton*>("customizeHighlight")->click();
                assert(theme::developer() && preference.load()==old);
            }
            else if (action=="pyramid") indicator->setCurrentIndex(2);
            else if (action=="disk-stack") indicator->setCurrentIndex(3);
            else if (action=="map") combo("landingTab")->setCurrentIndex(3);
            else if (action=="types") combo("landingTab")->setCurrentIndex(4);
            else if (action=="changes") combo("landingTab")->setCurrentIndex(5);
            else if (action=="privacy") check("rememberSettings")->click();
            else if (action=="reset") d->findChild<QPushButton*>("restoreDefaults")->click();
            else if (action=="save" || action=="cancel") {
                combo("uiScale")->setCurrentIndex(combo("uiScale")->findData(125));
                combo("rankCount")->setCurrentIndex(2);
                combo("landingTab")->setCurrentIndex(1);
                combo("precision")->setCurrentIndex(3);
                combo("sizeUnits")->setCurrentIndex(1);
                for (auto id:{"reducedMotion","hideFolders"}) check(id)->setChecked(true);
                for (auto id:{"percentages","protectSleep","protectShutdown"}) check(id)->setChecked(false);
            } else assert(action=="load" || action=="rank" || action=="theme" || action=="skyline");
            if (action=="cancel" || action=="load" || action=="rank") d->reject();
            else d->findChild<QPushButton*>("saveSettings")->click();
        });
        w.findChild<QPushButton*>("settings")->click();
        assert(locks.sleep==-1 && locks.shutdown==-1);
        if (action=="cancel") assert(theme::current()==old.theme && preference.load()==old);
        if (action=="theme" || action=="skyline") {
            auto choice=action=="skyline"?Theme::Skyline:Theme::Light;
            assert(theme::current()==choice);
            assert(preference.load().theme==(old.remember && preference.writable()?choice:old.theme));
        }
        if (action=="developer") assert(preference.load().highlight==0x3b82f6);
        if (action=="reset") assert(theme::current()==Theme::Dark && w.findChild<QAction*>("circular")->isChecked());
        if (action=="pyramid") assert(w.findChild<QAction*>("pyramid")->isChecked());
        if (action=="disk-stack") assert(w.findChild<QAction*>("disk-stack")->isChecked());
        if (action=="save") {
            assert(w.findChild<QTabBar*>("rankLimit")->currentIndex()==2);
            assert(w.findChild<QLabel*>("scanNotice")->text().contains("only to this window")==args.contains("--unsaved"));
        }
        if (action=="rank") w.findChild<QTabBar*>("rankLimit")->setCurrentIndex(1);
        assert(w.close());
        return 0;
    }
    if (args.contains("--expect-profile")) {
        auto name=args.at(args.indexOf("--expect-profile")+1);
        assert(w.findChild<QPushButton*>("profile")->text()==name);
        assert(profileName(preference.load().profile.mode)==name);
    }
    if (args.contains("--save-profile")) {
        auto name=args.at(args.indexOf("--save-profile")+1);
        QTimer::singleShot(0,&w,[&]{
            auto dialog=w.findChild<QDialog*>("profileDialog");
            auto tabs=dialog->findChild<QTabBar*>("profileTabs");
            for (int i=0;i<tabs->count();++i) if (tabs->tabText(i)==name) tabs->setCurrentIndex(i);
            assert(tabs->tabText(tabs->currentIndex())==name);
            if (name=="Custom") {
                dialog->findChild<QSlider*>("profileNice")->setValue(17);
                dialog->findChild<QSlider*>("profileBreak")->setValue(6);
            }
            dialog->findChild<QPushButton*>("applyProfile")->click();
        });
        w.findChild<QPushButton*>("profile")->click();
        assert(w.findChild<QPushButton*>("profile")->text()==name);
        assert(w.findChild<QLabel*>("scanNotice")->text().contains("only to this window")==args.contains("--unsaved"));
        assert(locks.sleep==-1 && locks.shutdown==-1);
    }
    w.findChild<QPushButton*>("scan")->click();
    auto verify=[&](QString name){
        assert(name=="classic" || name=="circular" || name=="pyramid" || name=="disk-stack");
        assert(w.findChild<QAction*>(name)->isChecked());
        auto dial=w.findChild<QWidget*>("scanDial");
        assert(dial->isVisible()==(name!="classic"));
        if (name!="classic") assert(dial->accessibleDescription().toLower().contains(QString(name).replace('-',' ')));
        assert(w.findChild<QProgressBar*>()->isVisible()==(name=="classic"));
    };
    verify(args.at(2));
    if (args.contains("--choose")) {
        const auto name=args.at(args.indexOf("--choose")+1);
        w.findChild<QAction*>(name)->trigger();
        verify(name);
        auto tooltip=w.findChild<QPushButton*>("settings")->toolTip();
        assert(tooltip.contains("only to this window")==args.contains("--unsaved"));
    }
    waitFor([&]{return w.findChild<QPushButton*>("details")->isEnabled();});
    assert(w.close());
    locks.check(false);
    return 0;
}

void checkLogout();
void checkSettings(Inventory,void (*preview)(QWidget &));
void checkLarge();
void benchmarkSearch();
void benchmarkChanges();

// Model the system alias on Atomic desktops before Qt or any worker starts.
static const char *homeLink=nullptr;
static uid_t linkOwner=0;
extern "C" int __real_lstat(const char *,struct stat *);
extern "C" ssize_t __real_readlink(const char *,char *,size_t);
extern "C" int __wrap_lstat(const char *path,struct stat *info) {
    if (!homeLink || std::string_view(path)!="/home") return __real_lstat(path,info);
    *info={};
    info->st_mode=S_IFLNK;
    info->st_uid=linkOwner;
    return 0;
}
extern "C" ssize_t __wrap_readlink(const char *path,char *buffer,size_t size) {
    if (!homeLink || std::string_view(path)!="/home") return __real_readlink(path,buffer,size);
    const auto n=std::min(size,std::string_view(homeLink).size());
    std::copy_n(homeLink,n,buffer);
    return n;
}
static void checkAtomicHome() {
    const auto previous=qgetenv("HOME");
    qputenv("HOME","/home/tester");
    for (const auto *alias:{"var/home","/var/home"}) {
        homeLink=alias;
        assert(Desktop::homePath()=="/var/home/tester");
    }
    linkOwner=1000;
    assert(Desktop::homePath()=="/home/tester");
    linkOwner=0;
    for (const auto *alias:{"var/home-extra","/var/homes","/mnt/other"}) {
        homeLink=alias;
        assert(Desktop::homePath()=="/home/tester");
    }
    homeLink=nullptr;
    qputenv("HOME",previous);
}

int main(int argc,char **argv) {
    if (argc>=3 && std::string_view(argv[1])=="--expect-progress") return checkPreference(argc,argv);
    if (!restrictFilesystem()) return 2;
    if (argc==2 && std::string_view(argv[1])=="--benchmark-search") {
        QCoreApplication loop(argc,argv);
        benchmarkSearch();
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--benchmark-changes") {
        QCoreApplication loop(argc,argv);
        benchmarkChanges();
        return 0;
    }
    int writable=open("canary",O_WRONLY|O_CLOEXEC);
    assert(writable<0 && (errno==EPERM || errno==EACCES));
    checkAtomicHome();
    checkDiscovery();
    struct statx info{};
    assert(statx(AT_FDCWD,"Storage",0,STATX_MNT_ID,&info)==0);
    Inventory drives{{
        {info.stx_mnt_id,"Storage","/dev/nvme0n1p2","btrfs","/",false,false,"Btrfs","nvme0n1","Work"},
        {info.stx_mnt_id,"Travel","/dev/sdb1","exfat","/",true,false,"exFAT","sdb","Travel"}}};
    drives.volumes[0].hardware={"Studio SSD","NVMe SSD","nvme0n1p2",true};
    drives.volumes[1].hardware={"Travel","HDD","sdb1",false};
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
    if (argc==2 && std::string_view(argv[1])=="--choose-target") {
        QApplication app(argc,argv);
        configureApp();
        checkChooseLaunch(drives);
        return 0;
    }
    checkScan(drives);
    checkTimings(drives);
    checkCondensed(drives);
    QApplication app(argc,argv);
    configureApp();
    checkLogout();
    checkLarge();
    checkSnapshotContainer(drives);
    checkParentExample(drives);
    checkUI(drives);
    checkItemHierarchy(drives);
    checkIndicator(drives);
    checkMetrics();
    checkActivity(drives);
    checkCancellation(drives);
    checkSlowStop(drives);
    checkStates(drives);
    checkTargets(drives);
    checkProfiles(drives);
    checkSettings(drives,preview);
    checkVisualization(drives,preview);
    checkFileTypes(drives,preview);
    testRanks(drives,preview);
    testFilters(drives,preview);
    testSizes(drives,preview);
    testSorting();
    testTerminal(preview);
    testHelperPackages(preview);
    testChanges(drives,preview);
    testDrives(drives,preview);
    testThemes(drives,preview);
    std::cerr<<"DiskLens scan and interface tests passed.\n";
}
