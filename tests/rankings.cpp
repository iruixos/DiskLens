#include "window.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusMessage>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeView>
#include <algorithm>
#include <cassert>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);
void fixtureSecondSnapshot(const char *);
void fixtureRankingSizes(bool);

namespace {
constexpr uint64_t GiB=1ULL<<30;
using Paths=std::vector<std::pair<std::string,uint64_t>>;

Paths totals(const Report &r,const std::vector<Id> &rows,SizeMetric by=SizeMetric::Allocated) {
    Paths result;
    for (auto id:rows) result.emplace_back(r.path(id),r.items[id].size(by));
    return result;
}
Paths direct(const Report &r,const Report::Ranking &scope) {
    Paths result;
    for (auto f:scope.direct) result.emplace_back(r.path(f.id),f.bytes);
    return result;
}

// Reference implementation for a full index. Test the independent list by
// actually walking up from each candidate until a chosen ancestor or boundary.
void checkFull(const Report &r,bool history,SizeMetric by=SizeMetric::Allocated) {
    const auto &scope=r.ranking(history,by);
    std::vector<Id> independent;
    std::vector<DirectFolder> folders;
    for (Id id:by==SizeMetric::Apparent?r.apparentOrder:r.order) {
        const auto &e=r.items[id];
        if (e.has(InSnapshot)!=history || !e.has(Directory) || e.has(Duplicate)) continue;
        bool covered=false;
        for (Id child=id;r.items[child].countsInParent();) {
            child=r.items[child].parent;
            if (child==none) break;
            if (std::ranges::find(independent,child)!=independent.end()) {covered=true;break;}
        }
        if (!covered && independent.size()<maxRanks) independent.push_back(id);
        bool hasFile=false;
        uint64_t sum=0;
        for (auto i=r.starts[id];i<r.starts[id+1];++i) {
            const auto &child=r.items[r.children[i]];
            if (child.has(Directory) || child.has(Duplicate)) continue;
            sum+=child.size(by);
            hasFile=true;
        }
        if (hasFile) folders.push_back({id,sum});
    }
    assert(scope.independent==independent);
    std::ranges::sort(folders,[](auto a,auto b){return a.bytes==b.bytes?a.id<b.id:a.bytes>b.bytes;});
    if (folders.size()>maxRanks) folders.resize(maxRanks);
    assert(scope.direct==folders);
}

void boundaries(const Inventory &source) {
    Progress p;
    p.includeSnapshots=true;
    auto r=scan(source,false,p,{});
    assert(r.links==1 && !r.condensed() && !r.stopped && !r.total.skipped);
    assert(r.perVolume.at(0).snapshotsIncluded==2);
    assert(r.liveBytes()==229*GiB && r.total.bytes==424*GiB);
    checkFull(r,false);
    checkFull(r,true);
    const Paths overall={{"Rankings/Games",100*GiB},{"Rankings/Games/Adventure",99*GiB},
        {"Rankings/Movies",42*GiB},{"Rankings/Downloads",31*GiB},{"Rankings/Projects",24*GiB},
        {"Rankings/Projects/Design",24*GiB},{"Rankings/Music",18*GiB},
        {"Rankings/Backups",14*GiB},{"Rankings/Library",0}};
    assert(totals(r,r.live.dirs)==overall);
    assert(totals(r,r.live.independent)==Paths({overall[0],overall[2],overall[3],overall[4],
                                              overall[6],overall[7],overall[8]}));
    assert(direct(r,r.live)==Paths({overall[1],overall[2],overall[3],overall[5],overall[6],
                                   overall[7],{"Rankings/Games",GiB},overall[8]}));
    assert(totals(r,r.history.independent)==Paths({{"Rankings/History",123*GiB},
        {"Rankings/History/Nested",72*GiB}}));
    assert(direct(r,r.history)==Paths({{"Rankings/History/Games",120*GiB},
        {"Rankings/History/Nested",72*GiB},{"Rankings/History",3*GiB}}));
    auto first=r.live.dirs[0];
    assert(r.items[first].bytes==100*GiB && r.items[r.live.direct.front().id].bytes==99*GiB);
    r.discardIndex();
    for (const auto &scope:{&r.live,&r.history,&r.apparentLive,&r.apparentHistory})
        assert(scope->direct.empty() && scope->independent.empty());
}

void compaction(Inventory inventory) {
    inventory.volumes[0].path="Rank stress";
    fixtureSubvolumes("Rank stress/History","Rank stress/Collection");
    Progress full,small;
    full.includeSnapshots=small.includeSnapshots=true;
    auto expected=scan(inventory,false,full,{});
    assert(!expected.condensed());
    for (bool history:{false,true}) {
        checkFull(expected,history);
        checkFull(expected,history,SizeMetric::Apparent);
        assert(expected.ranking(history,SizeMetric::Allocated).files!=expected.ranking(history,SizeMetric::Apparent).files);
    }
    for (auto budget:{8192,32768,65536}) {
        small.budget=budget;
        unsigned compactions=0;
        small.onStage=[&](auto stage){if (stage==Progress::Compacting) ++compactions;};
        const auto r=scan(inventory,false,small,{});
        assert(compactions>=2 && r.condensed() && !r.stopped && !r.total.skipped);
        assert(r.total.bytes==expected.total.bytes && r.liveBytes()==expected.liveBytes());
        assert(r.perVolume[0].apparent==expected.perVolume[0].apparent);
        assert(!r.indexedRanking(DirectoryMode::Direct) && !r.indexedRanking(DirectoryMode::Independent));
        assert(r.perVolume.at(0).hiddenFiles>0);
        assert(r.datedEntries==r.order.size());
        ItemFilter filter=ItemModel::Files;
        filter.advanced.lower={"200",3};
        filter.advanced.extensions="bin";
        filter.advanced.modified=AdvancedFilters::Recent;
        for (auto source:{AdvancedFilters::Live,AdvancedFilters::Snapshots}) {
            filter.advanced.source=source;
            auto rows=ItemModel::collect(r,"large* *.bin",filter,0);
            assert(rows.flat && rows.roots.size()==1);
            const auto &entry=r.items[rows.roots.front()];
            assert(entry.bytes==250*GiB && entry.has(InSnapshot)==(source==AdvancedFilters::Snapshots));
        }
        for (bool history:{false,true}) for (auto by:{SizeMetric::Allocated,SizeMetric::Apparent}) {
            const auto &a=expected.ranking(history,by);
            const auto &b=r.ranking(history,by);
            assert(b.dirs.size()==maxRanks && b.direct.size()==maxRanks);
            assert(b.independent.size()==(history?1:maxRanks));
            assert(totals(expected,a.dirs,by)==totals(r,b.dirs,by));
            assert(totals(expected,a.files,by)==totals(r,b.files,by));
            assert(totals(expected,a.independent,by)==totals(r,b.independent,by));
            assert(direct(expected,a)==direct(r,b));
        }
    }
}

template<class Predicate> void waitFor(Predicate done) {
    QElapsedTimer timer;timer.start();
    while (!done()) {QTest::qWait(4);assert(timer.elapsed()<6000);}
    QApplication::processEvents();
}
}

void testRanks(const Inventory &drives,void (*preview)(QWidget &)) {
    fixtureRankingSizes(true);
    compaction(drives);
    auto inventory=drives;
    inventory.volumes[0].path="Rankings";
    fixtureSubvolumes("Rankings/History","Rankings/Games");
    fixtureSecondSnapshot("Rankings/History/Nested");
    boundaries(inventory);

    std::atomic<unsigned> scans=0;
    Window w(nullptr,[&]{++scans;return inventory;},{});
    w.resize(1120,820);
    w.show();
    auto mode=w.findChild<QComboBox*>("directoryMode");
    auto scope=w.findChild<QTabBar*>("rankScope");
    auto limit=w.findChild<QTabBar*>("rankLimit");
    auto note=w.findChild<QLabel*>("rankNote");
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto button=w.findChild<QPushButton*>("scan");
    auto details=w.findChild<QPushButton*>("details");
    auto folder=[&](int i){return w.findChild<QAbstractButton*>("directory"+QString::number(i));};
    auto file=w.findChild<QAbstractButton*>("file1");
    auto scan=[&]{
        button->click();
        waitFor([&]{return details->isEnabled();});
    };
    assert(!mode->isVisible() && !mode->isEnabled() && !scans);
    scan();
    assert(mode->isVisible() && mode->isEnabled() && mode->currentText()=="Largest overall");
    assert(folder(1)->accessibleName().startsWith("1. Games") && folder(1)->accessibleName().contains("100.0 GiB"));
    assert(folder(2)->accessibleName().startsWith("2. Adventure"));
    auto fileTitle=file->accessibleName();
    assert(fileTitle.contains("World.pak"));
    preview(w);

    mode->setFocus();
    QTest::keyClick(mode,Qt::Key_Down);
    assert(mode->currentText()=="Independent folders" && note->text().contains("Nested"));
    assert(folder(1)->accessibleName().startsWith("1. Games") && folder(2)->accessibleName().startsWith("2. Movies"));
    assert(folder(5)->accessibleName().startsWith("5. Music") && !folder(6)->isVisible());
    assert(file->accessibleName()==fileTitle && scans==1);
    preview(w);

    QTest::keyClick(mode,Qt::Key_Down);
    assert(mode->currentText()=="Direct contents" && note->text().contains("directly"));
    assert(folder(1)->accessibleName().startsWith("1. Adventure"));
    assert(folder(4)->accessibleName().startsWith("4. Design"));
    assert(file->accessibleName()==fileTitle && scans==1);
    preview(w);

    limit->setCurrentIndex(2);
    assert(folder(7)->isVisible() && folder(7)->accessibleName().startsWith("7. Games"));
    assert(folder(7)->accessibleName().contains("1.00 GiB") && folder(7)->toolTip().contains("Entire folder"));
    assert(folder(8)->accessibleName().contains("0 B") && !folder(9)->isVisible());
    folder(7)->click();
    assert(tabs->currentIndex()==1);
    auto tree=w.findChild<QTreeView*>("tree");
    assert(tree->currentIndex().data()=="Games");
    assert(tree->currentIndex().siblingAtColumn(TreeModel::Size).data()=="100.0 GiB");
    tabs->setCurrentIndex(0);
    w.findChild<QPushButton*>("home")->click();
    w.findChild<QPushButton*>("backToResults")->click();
    assert(mode->currentIndex()==2 && scans==1);
    auto *fileScroll=qobject_cast<QScrollArea*>(file->parentWidget()->parentWidget()->parentWidget());
    assert(fileScroll && fileScroll->verticalScrollBar()->maximum()>0);
    fileScroll->verticalScrollBar()->setValue(48);
    const auto position=fileScroll->verticalScrollBar()->value();
    assert(position>0);
    mode->setCurrentIndex(1);
    assert(fileScroll->verticalScrollBar()->value()==position && file->accessibleName()==fileTitle);
    w.findChild<QCheckBox*>("snapshots")->click();
    assert(scans==1);
    scan();
    assert(scans==2 && mode->currentIndex()==1 && scope->isVisible());
    scope->setCurrentIndex(1);
    assert(folder(1)->accessibleName().startsWith("1. History") && folder(2)->accessibleName().startsWith("2. Nested"));
    assert(!folder(3)->isEnabled() && note->text().contains("Shared"));
    mode->setCurrentIndex(2);
    assert(folder(1)->accessibleName().startsWith("1. Games") && folder(3)->accessibleName().contains("3.00 GiB"));
    scan();
    assert(scans==3 && scope->currentIndex()==1 && mode->currentIndex()==2);
    w.resize(840,680);
    scope->setCurrentIndex(0);
    mode->setCurrentIndex(1);
    limit->setCurrentIndex(1);
    QApplication::processEvents();
    assert(w.size()==QSize(840,680) && mode->isVisible());
    assert(mode->width()>=mode->fontMetrics().horizontalAdvance("Independent folders")+32);
    assert(folder(7)->isEnabled() && !folder(8)->isVisible());
    preview(w);
    mode->setCurrentIndex(2);
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("settingsDialog");
        dialog->findChild<QComboBox*>("sizeUnits")->setCurrentIndex(1);
        dialog->findChild<QPushButton*>("saveSettings")->click();
    });
    w.findChild<QPushButton*>("settings")->click();
    assert(folder(7)->accessibleName().contains("1.07 GB") && mode->currentIndex()==2 && scans==3);
    fixtureRankingSizes(false);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}
