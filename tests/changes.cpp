#include "window.hpp"
#include "change_view.hpp"
#include "theme.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeView>
#include <QTreeWidget>
#include <cassert>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);
void fixtureChanges(int);

namespace {
constexpr auto alloc=SizeMetric::Allocated,apparent=SizeMetric::Apparent;

Comparison compare(const Report &before,const Report &now,Comparison::Context first={},Comparison::Context last={}) {
    Comparison c;
    Progress p;
    p.includeSnapshots=now.includeSnapshots;
    c.capture(before,first,p,{});
    c.compare(now,last,p,{});
    if (c.state!=Comparison::Ready) assert(!c.memory());
    return c;
}

// Vary discovery order, mount identity, byte-exact filenames and coverage
// without touching any of the actual mounted volumes.
void matching(Inventory disks) {
    auto fixture=[&](bool next) {
        Report r;
        r.volumes=disks.volumes;
        if (next) std::reverse(r.volumes.begin(),r.volumes.end());
        r.perVolume.resize(2);
        for (Id v=0;v<2;++v) {
            auto &vol=r.volumes[v];
            r.perVolume[v].bytes=vol.external?300:next?620:375;
            const auto root=r.add(vol.path,none,v,0,Root|Directory,0,0);
            auto folder=r.add("Music",root,v,0,Directory,0,0);
            r.add("same",folder,v,vol.external?300:next?500:100,0,0,300);
            if (vol.external) continue;
            const auto other=r.add("Music 2",root,v,0,Directory,0,0);
            r.add("same",other,v,next?10:50,0,0,next?60:10);
            r.add("same",root,v,50,0,0,20);
            r.add("broken\xff",root,v,next?19:10,0,0,unknownSize);
            r.add("broken\xfe",root,v,next?36:40,0,0,60);
            r.add("alias",root,v,10,Duplicate,0,10);
            r.add("unknown",root,v,5,0,0,unknownSize);
            r.add("sparse",root,v,0,0,0,next?1:UINT64_MAX-1);
            if (next) r.add("empty",root,v,0,0,0,0);
            else {
                auto retired=r.add("old name",root,v,0,Directory,0,0);
                r.add("lost",retired,v,120,0,0,120);
            }
        }
        Progress p;
        rankMetadata(r,p,{});
        return r;
    };
    auto a=fixture(false),b=fixture(true);
    auto result=compare(a,b);
    assert(result.state==Comparison::Ready && !result.partial);
    // Loading off screen can add counts during the first resize, before
    // the tab bar is shown. New and Gone must already fit on first paint.
    {
        ChangeView view;
        view.resize(840,480);
        view.setReport(&b,&result);
        view.resize(1240,480);
        view.show();
        QApplication::processEvents();
        auto bar=view.findChild<QTabBar*>("changeFilter");
        assert(bar->tabText(Comparison::Gone).contains("  "));
        assert(bar->rect().contains(bar->tabRect(Comparison::Gone)));
    }
    auto &files=result.group(false,true,alloc);
    assert(files.count(Comparison::Growth)==2 && files.count(Comparison::Reduction)==3);
    assert(files.changed==6 && files.count(Comparison::Unchanged)==4);
    assert(result.path(b,files.rows.front())=="Storage/Music/same");
    assert(result.values(b,files.rows.front(),alloc).magnitude()==400);
    assert(result.path(b,files.at(Comparison::Reduction,0))=="Storage/old name/lost");
    assert(files.at(Comparison::Reduction,0).now==none);
    assert(result.path(b,files.at(Comparison::Reduction,1))=="Storage/Music 2/same");
    assert(result.path(b,files.at(Comparison::Growth,1))=="Storage/broken\xff");
    assert(result.path(b,files.at(Comparison::Reduction,2))=="Storage/broken\xfe");
    assert(result.path(b,files.rows[5])=="Storage/empty" && files.rows[5].before==none);
    assert(files.count(Comparison::Added)==1 && files.count(Comparison::Gone)==1);
    // A report without size indexes uses the full comparison sort. Both
    // paths must agree on ties, vanished paths and changes in one metric.
    auto unranked=b;
    unranked.order.clear();
    unranked.apparentOrder.clear();
    const auto direct=compare(a,unranked);
    assert(direct.state==Comparison::Ready);
    for (auto metric:{alloc,apparent}) for (bool file:{true,false}) {
        const auto &x=result.group(false,file,metric),&y=direct.group(false,file,metric);
        assert(x.rows==y.rows && x.changed==y.changed);
        assert(x.growing==y.growing && x.shrinking==y.shrinking && x.added==y.added && x.gone==y.gone);
    }
    assert(result.path(b,files.at(Comparison::Added,0))=="Storage/empty");
    assert(result.path(b,files.at(Comparison::Gone,0))=="Storage/old name/lost");
    // The devices reversed order. A lost path must follow its old mount,
    // including when the user switches between reduction and all changes.
    auto work=DriveScope::select(b,{0}),travel=DriveScope::select(b,{1});
    assert(work && travel);
    auto workRows=result.select(b,files,*work),travelRows=result.select(b,files,*travel);
    assert(workRows.changed==6 && workRows.count(Comparison::Reduction)==3);
    assert(result.path(b,workRows.at(Comparison::Reduction,0))=="Storage/old name/lost");
    assert(workRows.at(Comparison::Changes,5).before==none);
    assert(workRows.at(Comparison::Added,0)==files.at(Comparison::Added,0));
    assert(workRows.at(Comparison::Gone,0)==files.at(Comparison::Gone,0));
    assert(!travelRows.count(Comparison::Added) && !travelRows.count(Comparison::Gone));
    const auto fileTotals=result.fileChanges(false,alloc,work);
    assert(fileTotals.added.files==1 && !fileTotals.added.bytes);
    assert(fileTotals.gone.files==1 && fileTotals.gone.bytes==120);
    const auto others=fileTotals.types[unsigned(FileType::Unclassified)];
    assert(others.before==320 && others.now==565);
    assert(!result.fileChanges(false,alloc,travel).gone.files);
    const auto totals=result.mountTotals(false,alloc);
    assert(totals.size()==2 && totals[0]->before==300 && totals[0]->now==300);
    assert(totals[1]->before==375 && totals[1]->now==620);
    assert(!travelRows.changed && travelRows.count(Comparison::Unchanged)==1);
    assert(result.path(b,travelRows.at(Comparison::Unchanged,0))=="Travel/Music/same");
    auto &lengths=result.group(false,true,apparent);
    assert(lengths.missingLengths && lengths.rows.size()==files.rows.size()-2);
    assert(result.select(b,lengths,*work).missingLengths);
    assert(!result.select(b,lengths,*travel).missingLengths);
    assert(result.values(b,lengths.rows[0],apparent).magnitude()==UINT64_MAX-2);
    assert(!result.totals(false,apparent));
    assert(result.group(false,false,alloc).changed==3);
    assert(compare(a,a).group(false,true,alloc).changed==0);
    assert(compare(a,b,{true},{}).state==Comparison::ModeChanged);
    assert(compare(a,b,{}, {false,true}).state==Comparison::OptionsChanged);
    // Skips on a hidden drive shouldn't suppress a clean drive's total.
    // Unknown inventory entries can't be assigned and remain conservative.
    auto unknown=compare(a,b,{}, {false,false,1});
    assert(unknown.partial && !unknown.totals(false,alloc,travel));
    assert(!unknown.mountTotals(false,alloc)[0]);
    for (bool earlier:{true,false}) {
        auto &incomplete=earlier?a:b;
        auto &part=incomplete.perVolume[earlier?0:1];
        part.skipped=incomplete.total.skipped=1;
        part.hiddenFiles=3;
        auto limited=compare(a,b);
        assert(limited.partial && limited.condensed && !limited.totals(false,alloc));
        assert(limited.coverage(work).partial && limited.coverage(work).condensed);
        assert(!limited.coverage(travel).partial && !limited.coverage(travel).condensed);
        assert(limited.totals(false,alloc,travel) && !limited.totals(false,alloc,work));
        const auto parts=limited.mountTotals(false,alloc);
        assert(parts[0] && !parts[1]);
        part.skipped=incomplete.total.skipped=part.hiddenFiles=0;
    }
    b.includeSnapshots=true;
    assert(compare(a,b).state==Comparison::OptionsChanged);
    b.includeSnapshots=false;
    b.targeted=true;
    assert(compare(a,b).state==Comparison::TargetChanged);
    b.targeted=false;
    b.volumes[0].id++;
    assert(compare(a,b).state==Comparison::MountsChanged);
    b.volumes[0].id--;
    b.volumes[1].root+="/new-volume";
    assert(compare(a,b).state==Comparison::MountsChanged);
    b=fixture(true);
    b.stopped=true;
    assert(compare(a,b).state==Comparison::Incomplete && compare(b,a).state==Comparison::Incomplete);
    b.stopped=false;
    b.legacySizes=true;
    auto legacy=compare(a,b);
    assert(!legacy.apparent && legacy.group(false,true,apparent).rows.empty());
    assert(legacy.group(false,true,alloc).changed==files.changed);
    Progress p;
    p.budget=1;
    Comparison bounded;
    assert(!bounded.capture(a,{},p,{}) && bounded.state==Comparison::TooLarge && !bounded.memory());
    std::stop_source cancel;
    p.budget=64*1024*1024;
    assert(bounded.capture(a,{},p,cancel.get_token()));
    p.onStage=[&](Progress::Stage stage){if (stage==Progress::Comparing) cancel.request_stop();};
    bounded.compare(b,{},p,cancel.get_token());
    assert(bounded.state==Comparison::Incomplete && !bounded.memory() && !b.stopped);
    assert(!bounded.capture(b,{},p,cancel.get_token()) && bounded.state==Comparison::Incomplete);
}

void gaps(const Inventory &drives) {
    auto fixture=[&](uint16_t flags,bool present) {
        Report r;
        r.volumes={drives.volumes[0]};
        r.perVolume.resize(1);
        auto root=r.add("Storage",none,0,0,Directory|Root,0,0);
        auto folder=r.add("With gaps",root,0,0,Directory|flags,0,0);
        if (flags&Partial) r.total.skipped=1;
        if (flags&Condensed) r.perVolume[0].hiddenFiles=10;
        r.add("visible",folder,0,present?15:10,0,0,9);
        if (present) {
            auto branch=r.add("branch",folder,0,0,Directory,0,0);
            r.add("child",branch,0,100,0,0,80);
        }
        Progress p;
        rankMetadata(r,p,{});
        return r;
    };
    auto all=fixture(0,true);
    auto assertNoAbsence=[&](const Comparison &result) {
        auto &g=result.group(false,true,alloc);
        assert(result.state==Comparison::Ready && g.rows.size()==1 && g.changed==1);
        assert(g.rows[0].now!=none && g.rows[0].before!=none);
        for (auto row:result.group(false,false,alloc).rows) assert(row.now!=none && row.before!=none);
    };
    for (auto flags:{Partial,Condensed}) {
        auto part=fixture(flags,false);
        auto result=compare(all,part);
        assertNoAbsence(result);
        assertNoAbsence(compare(part,all));
        assert(result.partial==(flags==Partial) && result.condensed==(flags==Condensed));
        assert(bool(result.totals(false,alloc))==(flags==Condensed));
    }
    auto less=fixture(0,false);
    assert(compare(all,less).group(false,true,alloc).rows.size()==2);
    less.snapshotInfoUnavailable=true;
    assertNoAbsence(compare(all,less));
    assertNoAbsence(compare(less,all));
    less.snapshotInfoUnavailable=false;
    less.items[1].flags|=InSnapshot|SnapshotRoot;
    auto boundary=compare(all,less);
    assert(boundary.partial && boundary.group(false,true,alloc).rows.empty());
    auto changed=fixture(0,false);
    changed.items[1].flags=0;
    assert(compare(all,changed).group(false,true,alloc).rows.empty());
    auto dupe=fixture(0,false);
    dupe.add("visible",1,0,10,0,0,9);
    assert(compare(all,dupe).state==Comparison::Unavailable);
}

void readableTimes(const QLabel *field) {
    assert(!field->text().isEmpty());
    assert(field->fontMetrics().horizontalAdvance(field->text())<=field->contentsRect().width());
    assert(field->sizeHint().height()<=field->height());
}

void comparisonTimes() {
    auto previous=theme::current();
    Report report;
    Comparison c;
    c.state=Comparison::Ready;
    c.apparent=true;
    const auto start=QDate(2026,5,12).startOfDay().addSecs(36000);
    c.previousTime=start.toMSecsSinceEpoch();
    ChangeView view;
    auto field=view.findChild<QLabel*>("changeTime");
    view.show();
    for (auto id:{Theme::Dark,Theme::Developer,Theme::Skyline}) {
        theme::apply(id);
        for (bool snapshots:{false,true}) for (int elapsed:{100,60000,86400000}) {
            c.snapshots=snapshots;
            c.currentTime=c.previousTime+elapsed;
            const auto format=elapsed<1000?"HH:mm:ss.zzz":elapsed==60000?"HH:mm:ss":"MM-dd HH:mm";
            const auto first=start.toString(format),last=start.addMSecs(elapsed).toString(format);
            view.setReport(&report,&c);
            for (int width:{1024,960,900,840,1024}) {
                view.resize(width-48,440);
                QApplication::processEvents();
                QApplication::processEvents();
                assert(view.width()==width-48);
                readableTimes(field);
                assert(field->text().contains(first) && field->text().contains(last));
                assert(field->toolTip().contains(start.addMSecs(elapsed).toString(Qt::ISODateWithMs)));
                auto title=field->parentWidget()->findChild<QLabel*>("heading");
                assert(!title->geometry().intersects(field->geometry()));
                if (title->sizeHint().width()+10+field->sizeHint().width()<=field->parentWidget()->width())
                    assert(title->x()<field->x());
                else assert(title->y()<field->y());
            }
        }
    }
    theme::apply(previous);
}
}

void testChanges(const Inventory &drives,void (*preview)(QWidget &)) {
    comparisonTimes();
    matching(drives);
    gaps(drives);
    auto inventory=drives;
    inventory.volumes[0].path="Changes";
    fixtureChanges(1);
    fixtureSubvolumes("Changes/History","Changes/Projects");
    std::atomic<int> scans=0;
    Window w(nullptr,[&]{++scans;return inventory;});
    w.resize(1240,850);
    w.show();
    auto button=[&](const char *name){return w.findChild<QPushButton*>(name);};
    auto label=[&](const char *name){return w.findChild<QLabel*>(name);};
    auto tabs=w.findChild<QTabBar*>("tabs"),scope=w.findChild<QTabBar*>("changeScope");
    auto kind=w.findChild<QTabBar*>("changeKind"),filter=w.findChild<QTabBar*>("changeFilter");
    auto metric=w.findChild<QComboBox*>("changeMetric");
    auto snapshots=w.findChild<QCheckBox*>("snapshots");
    auto table=w.findChild<QTreeView*>("changeTable");
    auto model=table->model();
    QAbstractItemModelTester tester(model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto row=[&](int n,int column=0){return model->index(n,column).data().toString();};
    auto scan=[&](int pass,bool compare=false){
        fixtureChanges(pass);
        button(compare?"compareAgain":"scan")->click();
        assert(QTest::qWaitFor([&]{return button("details")->isEnabled();}));
        QApplication::processEvents();
    };
    QTimer::singleShot(0,&w,[&]{
        auto d=w.findChild<QDialog*>("settingsDialog");
        auto first=d->findChild<QComboBox*>("landingTab");
        assert(first->count()==6 && first->itemText(5)=="Changes");
        first->setCurrentIndex(5);
        d->findChild<QPushButton*>("saveSettings")->click();
    });
    button("settings")->click();
    snapshots->setChecked(true);
    assert(!scans);
    scan(1);
    assert(tabs->currentIndex()==5 && button("compareAgain")->isVisible());
    assert(!table->isVisible() && !model->rowCount() && scans==1);
    preview(w);
    scan(2,true);
    assert(scans==2 && tabs->currentIndex()==5 && table->isVisible());
    assert(scope->isVisible() && metric->isEnabled() && !label("changeCoverage")->isVisible());
    assert(model->rowCount()==6 && row(0)=="Games" && row(1)=="Downloads" && row(2)=="Videos");
    assert(row(0,2)=="312.8 GiB" && row(0,3)=="345.2 GiB" && row(0,5)=="+32.4 GiB");
    assert(row(2,5)=="−11.6 GiB" && row(2,6)=="Shrank");
    assert(label("changeTotal")->text().contains("+40.4 GiB"));
    assert(label("changePath")->accessibleName()=="Changes/Games");
    preview(w);
    auto summary=w.findChild<QWidget*>("changeSummary");
    auto folders=w.findChild<QTreeWidget*>("summaryFolders");
    auto types=w.findChild<QTreeWidget*>("summaryTypes");
    auto byDrive=w.findChild<QTreeWidget*>("summaryDrives");
    kind->setCurrentIndex(2);
    QApplication::processEvents();
    assert(summary->isVisible() && !filter->isVisible() && !table->isVisible());
    assert(label("summaryNet")->text().contains("+40.4 GiB"));
    assert(byDrive->topLevelItemCount()==1 && byDrive->topLevelItem(0)->data(0,Qt::UserRole+1)=="+40.4 GiB");
    assert(folders->topLevelItemCount()==4 && folders->topLevelItem(0)->text(0)=="Games");
    assert(types->topLevelItemCount()>1);
    assert(button("summaryAdded")->text().contains("7.30 GiB") && button("summaryGone")->text().contains("11.6 GiB"));
    preview(w);
    folders->setCurrentItem(folders->topLevelItem(0));
    QTest::keyClick(folders,Qt::Key_Return);
    assert(tabs->currentIndex()==1 && w.findChild<QTreeView*>("tree")->currentIndex().data()=="Games");
    tabs->setCurrentIndex(5);
    button("summaryGone")->click();
    assert(kind->currentIndex()==1 && filter->currentIndex()==Comparison::Gone);
    assert(model->rowCount()==1 && row(0)=="Last render.mkv" && !button("changeTree")->isEnabled());
    kind->setCurrentIndex(2);
    button("summaryAdded")->click();
    assert(model->rowCount()==1 && row(0)=="Import.raw" && button("changeTree")->isEnabled());
    assert(filter->currentIndex()==Comparison::Added);
    filter->setCurrentIndex(Comparison::Changes);
    kind->setCurrentIndex(0);
    filter->setCurrentIndex(Comparison::Growth);
    assert(model->rowCount()==4 && row(0)=="Games");
    filter->setCurrentIndex(Comparison::Reduction);
    assert(model->rowCount()==2 && row(0)=="Videos");
    filter->setCurrentIndex(Comparison::Unchanged);
    assert(model->rowCount()==1 && row(0)=="Documents");
    filter->setCurrentIndex(Comparison::Changes);
    metric->setCurrentIndex(1);
    assert(row(0)=="Downloads" && row(3)=="Games" && row(3,5)=="−5.00 GiB");
    metric->setCurrentIndex(0);
    kind->setCurrentIndex(1);
    assert(model->rowCount()==6 && row(2)=="Last render.mkv" && row(2,6)=="Gone");
    table->setCurrentIndex(model->index(2,0));
    assert(!button("changeTree")->isEnabled() && row(2,3)=="—");
    assert(label("changePath")->accessibleName()=="Changes/Videos/Last render.mkv");
    assert(row(3,2)=="—" && row(3,6)=="New path");
    QTest::keyClick(table,Qt::Key_Return);
    assert(tabs->currentIndex()==5);
    for (int width:{1340,1320,1280,1240,1200,1180,1160,1140,1120,1100,1090,1080,1060,1000,980,970,920,900,840}) {
        w.resize(width,680);
        QApplication::processEvents();
        assert(w.size()==QSize(width,680));
        for (auto b:{tabs,scope,kind,filter}) for (int i=0;i<b->count();++i)
            assert(b->rect().contains(b->tabRect(i)));
        assert(!table->horizontalScrollBar()->maximum());
        assert(!table->isColumnHidden(1));
        assert(table->columnWidth(0)>110);
        readableTimes(label("changeTime"));
        assert(label("changeHint")->fontMetrics().horizontalAdvance(label("changeHint")->text())<=label("changeHint")->width());
    }
    preview(w);
    table->setCurrentIndex(model->index(3,0));
    assert(button("changeTree")->isEnabled());
    button("changeTree")->click();
    assert(tabs->currentIndex()==1 && w.findChild<QTreeView*>("tree")->currentIndex().data()=="Import.raw");
    tabs->setCurrentIndex(5);
    scope->setCurrentIndex(1);
    assert(model->rowCount()==1 && row(0)=="Last week.img" && row(0,5)=="+2.80 GiB");
    assert(label("changeTotal")->text().contains("+2.80 GiB"));
    kind->setCurrentIndex(2);
    QApplication::processEvents();
    assert(w.size()==QSize(840,680) && label("summaryNet")->text().contains("+2.80 GiB"));
    assert(!button("summaryGone")->isEnabled() && !button("summaryAdded")->isEnabled());
    assert(types->topLevelItemCount()==1 && types->topLevelItem(0)->data(0,Qt::UserRole+1)=="+2.80 GiB");
    kind->setCurrentIndex(1);
    metric->setCurrentIndex(1);
    filter->setCurrentIndex(Comparison::Growth);
    button("home")->click();
    button("backToResults")->click();
    assert(scans==2 && row(0)=="Last week.img" && metric->currentIndex()==1);
    scan(2);
    assert(scans==3 && scope->currentIndex()==1 && metric->currentIndex()==1 && kind->currentIndex()==1);
    assert(filter->currentIndex()==Comparison::Growth && !model->rowCount() && label("changeEmpty")->isVisible());
    scope->setCurrentIndex(0);
    filter->setCurrentIndex(Comparison::Changes);
    metric->setCurrentIndex(0);
    assert(!model->rowCount());
    filter->setCurrentIndex(Comparison::Unchanged);
    assert(model->rowCount()==7);
    scan(3);
    assert(scans==4 && label("changeCoverage")->isVisible() && label("changeTotal")->text()=="Total unavailable");
    kind->setCurrentIndex(2);
    assert(label("summaryNet")->text()=="Total unavailable" && label("changeCoverage")->isVisible());
    assert(byDrive->topLevelItem(0)->data(0,Qt::UserRole+1)=="—");
    kind->setCurrentIndex(1);
    assert(model->rowCount()==6);
    filter->setCurrentIndex(Comparison::Changes);
    assert(!model->rowCount());
    snapshots->setChecked(false);
    assert(scans==4);
    scan(2);
    assert(scans==5 && !table->isVisible() && !model->rowCount());
    assert(button("compareAgain")->isVisible() && label("changeExplanation")->text().contains("options changed"));
    assert(label("changePath")->text().isEmpty() && label("changeTime")->toolTip().isEmpty());
    assert(label("summaryNet")->text().isEmpty() && !folders->topLevelItemCount() && !types->topLevelItemCount());
    scan(1,true);
    assert(!scope->isVisible() && table->isVisible() && model->rowCount()==6);
    assert(row(0,5)=="−32.4 GiB");
    fixtureChanges(0);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}
