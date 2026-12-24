#include "navigation.hpp"
#include "window.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabBar>
#include <QTest>
#include <QTreeView>
#include <cassert>

using namespace lens;
using F=AdvancedFilters;
void fixtureSubvolumes(const char *,const char *);
void fixtureRankingSizes(bool);

namespace {
constexpr uint64_t GiB=uint64_t(1)<<30;

void limits() {
    assert((SizeBound{"1.5",3}.bytes()==GiB+GiB/2));
    assert((SizeBound{".001",1}.bytes()==1));
    assert((SizeBound{"0.123456",4}.bytes()==123456*(GiB<<10)/1000000));
    assert((SizeBound{"18446744073709551615",0}.bytes()==UINT64_MAX));
    for (auto invalid:{"","-1","2.0.1","1e9",".","0.0000001","18446744073709551616","1,5"})
        assert((!SizeBound{invalid,0}.bytes()));
    assert((!SizeBound{"16777216",4}.bytes()));
    F f;
    for (auto invalid:{"*","?","*.","..tar","*gz","..",".gz/","a.,zip"," , ; "}) {
        f.extensions=invalid;
        assert(!f.error().isEmpty());
    }
    f.extensions="*.tar.GZ, .gz; bin";
    assert(f.error().isEmpty() && f.suffixes()==QStringList({".tar.GZ",".gz",".bin"}));
}

void totals() {
    Report r;
    r.volumes={{1,"/","/dev/test","btrfs","/"}};
    r.perVolume.resize(1);
    const auto root=r.add("/",none,0,0,Root|Directory,0,0);
    const auto a=r.add("Media",root,0,10,Directory,0,0);
    const auto b=r.add("Media cache",a,0,2,Directory,0,0);
    const auto file=r.add("Media.bin",b,0,40,0,0,400);
    const auto link=r.add("second.bin",a,0,40,Duplicate,0,400);
    const auto snap=r.add("History",b,0,1,Directory|SnapshotRoot|InSnapshot,0,0);
    const auto old=r.add("Media.bin",snap,0,50,InSnapshot,0,500);
    for (int i=0;i<40;++i) r.add("small-"+std::to_string(i),b,0,1,0,0,2);
    Progress p;
    rankMetadata(r,p,{});
    auto measure=[&](std::initializer_list<Id> ids){return ItemTotals::measure(r,ids);};
    const auto selection=measure({file,a,b,old,link});
    assert(selection.files==3 && selection.folders==2 && selection.independent()==2);
    assert(selection.covered==2 && selection.duplicates==1 && selection.snapshots);
    assert(selection.allocated==142 && selection.apparent==980);
    assert(measure({a}).allocated==92 && measure({snap,old}).allocated==51);
    assert(measure({a,snap,old}).allocated==143 && measure({link}).allocated==0);
    assert(measure({link}).summary({},true).contains("Already counted"));
    assert(selection.details(true).contains("2 rows") && selection.details(true).contains("1 duplicate"));
    auto grouped=ItemModel::collect(r,{},ItemModel::All,-1).totals;
    assert(grouped.allocated==143 && grouped.apparent==980);
    assert(ItemModel::collect(r,"Media",ItemModel::All,-1).totals.allocated==143);
    assert(ItemModel::collect(r,"History",ItemModel::All,-1).totals.allocated==51);
    assert(ItemModel::collect(r,"*.bin",ItemModel::Files,-1).totals.apparent==900);
    ItemFilter filter=ItemModel::All;
    filter.advanced.hidden=F::Exclude;
    auto flat=ItemModel::collect(r,{},filter,-1).totals;
    assert(flat.count()==46 && flat.covered==43 && flat.duplicates==1);
    assert(flat.allocated==143 && flat.apparent==980);
    filter.advanced.source=F::Live;
    assert(ItemModel::collect(r,{},filter,-1).totals.allocated==92);
    filter.advanced.source=F::Snapshots;
    assert(ItemModel::collect(r,{},filter,-1).totals.apparent==500);
    // Handle incomplete and overflowing measurements independently.
    r.items[old].flags|=Partial;
    r.items[file].apparent=unknownSize;
    const auto partial=measure({file,old});
    assert(partial.missingBlocks==1 && partial.missingLengths==1);
    assert(partial.summary({},true).contains("≥ 40 B") && partial.summary({},true).contains("≥ 500 B"));
    assert(measure({old}).summary({},true).contains("— allocated"));
    assert(measure({file}).summary({},true).contains("— apparent"));
    r.items[file].apparent=unknownSize-1;
    assert(measure({file,old}).summary({},true).contains("— apparent"));
    std::stop_source cancelled;
    cancelled.request_stop();
    assert(!ItemTotals::measure(r,r.order,cancelled.get_token()).count());
}

void dateRanges(QDate day) {
    Report r;
    r.volumes.push_back({7,"/test","/dev/test","ext4","/"});
    r.perVolume.resize(1);
    const auto root=r.add("/test",none,0,0,Root|Directory);
    const auto begin=day.startOfDay().toSecsSinceEpoch();
    const auto end=day.addDays(1).startOfDay().toSecsSinceEpoch()-1;
    for (auto t:std::array<int64_t,5>{begin-1,begin,end,end+1,unknownModified})
        r.add(std::to_string(t)+".txt",root,0,1,0,t);
    r.total.files=r.perVolume[0].files=5;
    Progress p;
    rankMetadata(r,p,{});
    assert(r.datedEntries==4 && !r.legacyDates);
    ItemFilter filter=ItemModel::Files;
    auto &f=filter.advanced;
    f.from=f.to=day;
    auto check=[&](F::Modified choice,std::vector<Id> expected){
        f.modified=choice;
        assert(ItemModel::collect(r,{},filter,-1).roots==expected);
    };
    check(F::Any,{1,2,3,4,5});
    check(F::Between,{2,3});
    check(F::Since,{2,3,4});
    check(F::Through,{1,2,3});
    const auto now=QDateTime::currentDateTime();
    r.items[1].modified=now.addDays(-31).toSecsSinceEpoch();
    r.items[2].modified=now.addDays(-29).toSecsSinceEpoch();
    r.items[3].modified=now.toSecsSinceEpoch();
    r.items[4].modified=now.addDays(1).toSecsSinceEpoch();
    check(F::Recent,{2,3});
    f.modified=F::Between;
    f.from=day.addDays(1);
    assert(!f.error().isEmpty());
    f.from=day;
    f.extensions="txt";
    f.source=F::Snapshots;
    Navigation nav;
    nav.filter=filter;
    r.legacyDates=true;
    r.datedEntries=0;
    for (auto &entry:r.items) entry.modified=unknownModified;
    nav.resolve(r,{});
    assert(nav.filter.advanced.source==F::Both && nav.filter.advanced.modified==F::Any);
    assert(nav.filter.advanced.extensions=="txt" && nav.rows.roots.size()==5);
    r.perVolume[0].hiddenFiles=42;
    r.total.files=r.perVolume[0].files+=42;
    QWidget parent;
    parent.resize(840,680);
    QTimer::singleShot(0,&parent,[&]{
        auto d=parent.findChild<QDialog*>("filterDialog");
        assert(d && d->findChild<QLabel*>("indexedOnly")->isVisible());
        assert(!d->findChild<QPushButton*>("lastMonth")->isEnabled());
        assert(!d->findChild<QComboBox*>("modified")->isEnabled());
        assert(!d->findChild<QComboBox*>("itemSource")->isEnabled());
        bool explains=false;
        for (auto label:d->findChildren<QLabel*>()) explains|=label->isVisible() && label->text().contains("admin helper");
        assert(explains);
        d->findChild<QPushButton*>("overOne")->click();
        d->findChild<QPushButton*>("applyFilters")->click();
    });
    const auto result=editFilters(&parent,r,nav.filter);
    assert(result && result->advanced.modified==F::Any && result->advanced.lower.bytes()==GiB);
    assert(ItemModel::collect(r,{},*result,-1).roots.empty());
}

void literalNames() {
    Report r;
    r.volumes={{1,"/data","/dev/test","ext4","/"}};
    r.perVolume.resize(1);
    auto root=r.add("/data",none,0,0,Directory|Root,0,0);
    const auto add=[&](std::string name){return r.add(name,root,0,1,0,0,2);};
    auto ascii=add("Key light.MKV");
    auto unicode=add("Key light.mkv");
    auto broken=add("\xffKEY LIGHT.mkv");
    auto longer=add(std::string(270,'a')+"Key Light.mkv");
    auto escaped=add("key*.mkv");
    Progress p;
    rankMetadata(r,p,{});
    auto find=[&](QString text){return ItemModel::collect(r,text,ItemModel::Files,-1).roots;};
    const std::vector<Id> lights={ascii,unicode,broken,longer};
    assert(find("kEy LIght")==lights);
    assert(find("\"KEY LIGHT\"")==lights);
    assert(find("Key *.MKV")==std::vector<Id>({ascii,unicode,broken,longer,escaped}));
    assert(find("key\\*")==std::vector<Id>{escaped});
    assert(find("�key")==std::vector<Id>{broken});
}

void namesAndScopes(const Inventory &inventory) {
    Progress p;
    p.includeSnapshots=true;
    const auto r=scan(inventory,true,p,{});
    assert(r.volumes.size()==2 && !r.condensed() && r.datedEntries==r.order.size());
    assert(r.perVolume[0].snapshotsIncluded==1 && r.perVolume[0].files==19);
    ItemFilter filter=ItemModel::Files;
    auto &f=filter.advanced;
    auto find=[&](const QString &name,int volume=0){
        return ItemModel::collect(r,name,filter,volume).roots;
    };
    assert(find(" LIGHTS   nortH ").size()==7);
    assert(find("\"northern lights\" 0?.mkv").empty());
    assert(find("\"NORTHERN LIGHTS\" *.mkv").size()==5);
    assert(find("northern*0?.mKv").size()==5);
    assert(find("CafÉ ?.mp4").empty());
    assert(find("CAFÉ café ?.mp4*").empty());
    assert(find("CAFÉ \" \"").size()==3);
    assert(find("café\\ ?.mp4").size()==3);
    assert(find("cafÉ*🌙.mp4").size()==1);
    assert(find("Café \"?\"").size()==1 && find("\\?").size()==1);
    assert(find("**\"lights 01\"**").size()==2);
    assert(find("*").size()==19 && find("   ").size()==19);
    assert(find("Northern",1).empty() && find("*",-1).size()>19);
    assert(find("*.gz").size()==2);
    f.extensions="tar.gz";
    assert(find({}).size()==2);
    f.extensions="config";
    assert(find({}).empty());
    f.extensions="*.mkv, .mp4";
    f.hidden=F::Only;
    assert(find({}).size()==4);
    f.source=F::Live;
    assert(find({}).size()==3);
    f.source=F::Snapshots;
    assert(find({}).size()==1);
    f.hidden=F::Exclude;
    assert(find({}).size()==1);
    assert(r.path(find({})[0])=="Filters/History/Northern Lights 01.mkv");
    f.source=F::Live;
    f.lower={"1",3};
    f.upper={"10",3};
    assert(find("lights").size()==3);
    f.modified=F::Recent;
    assert(find("lights").size()==2 && find("lights *04*").empty());
    f.modified=F::Between;
    f.from=f.to=QDateTime::fromSecsSinceEpoch(1000000000).date();
    auto old=find("lights");
    assert(old.size()==1 && r.items[old[0]].modified==1000000000 && r.items[old[0]].bytes==2*GiB);
    f={};
    f.lower={"10",3};
    filter.category={FileType::Video,true};
    assert(find("lights").size()==1);
    filter.category.history=false;
    assert(find("lights").size()==2);
    std::stop_source cancelled;
    cancelled.request_stop();
    assert(ItemModel::collect(r,"*",filter,0,cancelled.get_token()).roots.empty());

    ItemModel model(nullptr);
    QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    model.setReport(&r);
    model.filter("Films",ItemModel::All,0);
    assert(model.rowCount()==1 && model.rowCount(model.index(0,0))==5);
    model.filter("Films",{ItemModel::All,{},f},0);
    assert(model.rowCount()==1 && !model.rowCount(model.index(0,0)));
    model.filter({},{ItemModel::Directories,{},f},0);
    for (int row=0;row<model.rowCount();++row) {
        const auto idx=model.index(row,0);
        assert(r.items[idx.internalId()].has(Directory) && !idx.parent().isValid() && !model.rowCount(idx));
        assert(idx.data(Qt::ToolTipRole).toString().contains("Modified"));
    }
    assert(!model.forNode(old[0]).isValid());
    assert(model.rowCount()>=3);
    model.reverseSizeOrder();
    model.filter({},{ItemModel::Files,{},f},0);
    assert(!model.forNode(old[0]).isValid());
    for (int row=0;row<model.rowCount();++row) {
        auto idx=model.index(row,0);
        assert(model.forNode(idx.internalId())==idx);
    }
}

template<class Predicate> void waitFor(Predicate done) {
    QElapsedTimer timer;
    timer.start();
    while (!done()) {QTest::qWait(4);assert(timer.elapsed()<5000);}
    QApplication::processEvents();
}
}

void testFilters(const Inventory &drives,void (*preview)(QWidget &)) {
    limits();
    literalNames();
    totals();
    for (auto day:{QDate(1961,5,1),QDate(2026,3,8),QDate(2026,11,1)}) dateRanges(day);
    auto inventory=drives;
    inventory.volumes[0].path="Filters";
    fixtureSubvolumes("Filters/History","Filters/Films");
    fixtureRankingSizes(true);
    namesAndScopes(inventory);

    std::atomic<unsigned> scans=0;
    Window w(nullptr,[&]{++scans;return inventory;});
    w.resize(1120,820);
    w.show();
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto scan=w.findChild<QPushButton*>("scan");
    auto details=w.findChild<QPushButton*>("details");
    auto search=w.findChild<QLineEdit*>("search");
    auto volume=w.findChild<QComboBox*>("volumes");
    auto kind=w.findChild<QComboBox*>("kind");
    auto filters=w.findChild<QPushButton*>("filters");
    auto clear=w.findChild<QPushButton*>("clearFilters");
    auto summary=w.findChild<QLabel*>("filterSummary");
    auto count=w.findChild<QLabel*>("matches");
    auto rows=w.findChild<QTreeView*>("items");
    auto model=static_cast<ItemModel*>(rows->model());
    QAbstractItemModelTester tester(model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto run=[&]{
        scan->click();
        waitFor([&]{return details->isEnabled();});
    };
    auto edit=[&](auto operate) {
        QTimer::singleShot(0,&w,[&]{
            auto d=w.findChild<QDialog*>("filterDialog");
            assert(d && d->isVisible() && d->isModal());
            operate(d);
        });
        filters->click();
        assert(!QApplication::activeModalWidget());
    };
    assert(!scans && !filters->isVisible());
    w.findChild<QCheckBox*>("snapshots")->click();
    run();
    tabs->setCurrentIndex(2);
    QApplication::processEvents();
    assert(scans==1 && filters->isEnabled() && !clear->isVisible() && !summary->isVisible());
    assert(!w.findChild<QLabel*>("indexedOnly")->isVisible());
    volume->setCurrentIndex(1);
    search->setText("lights north*");
    waitFor([&]{return model->rowCount()==7;});
    edit([&](QDialog *d) {
        auto lower=d->findChild<QLineEdit*>("lowerSize");
        auto upper=d->findChild<QLineEdit*>("upperSize");
        auto ext=d->findChild<QLineEdit*>("extensions");
        auto type=d->findChild<QComboBox*>("filterKind");
        auto scope=d->findChild<QComboBox*>("itemSource");
        auto apply=d->findChild<QPushButton*>("applyFilters");
        assert(d->width()<w.width() && d->height()<w.height() && scope->isEnabled());
        type->setCurrentIndex(ItemModel::Directories);
        assert(!ext->isEnabled());
        scope->setCurrentIndex(F::Live);
        d->findChild<QPushButton*>("overTen")->click();
        assert(lower->text()=="10" && type->currentIndex()==ItemModel::Files && scope->currentIndex()==F::Live);
        upper->setText("10");
        assert(!apply->isEnabled());
        upper->setText("-1");
        assert(!apply->isEnabled());
        d->findChild<QPushButton*>("overOne")->click();
        assert(lower->text()=="1" && upper->text().isEmpty() && apply->isEnabled());
        ext->setText("*.?");
        assert(!apply->isEnabled());
        ext->setText("mkv, mp4");
        d->findChild<QComboBox*>("hiddenItems")->setCurrentIndex(F::Exclude);
        d->findChild<QPushButton*>("lastMonth")->click();
        assert(d->findChild<QComboBox*>("modified")->currentIndex()==F::Recent && apply->isEnabled());
        preview(*d);
        apply->click();
    });
    waitFor([&]{return count->text()=="4 results" && model->rowCount()==4;});
    assert(volume->currentIndex()==1 && search->text()=="lights north*" && kind->currentIndex()==ItemModel::Files);
    assert(scans==1 && clear->isVisible() && summary->text().contains("1 GiB") && summary->text().contains(".mkv"));
    assert(!rows->rootIsDecorated() && !w.findChild<QPushButton*>("collapseItems")->isVisible());
    assert(model->index(0,0).data()=="Northern Lights 01.mkv");
    rows->setCurrentIndex(model->index(1,0));
    preview(w);
    auto total=w.findChild<QLabel*>("resultTotal");
    auto selected=w.findChild<QLabel*>("selectionTotal");
    auto reset=w.findChild<QPushButton*>("clearSelection");
    auto open=w.findChild<QPushButton*>("openItem");
    auto show=w.findChild<QPushButton*>("showTree");
    assert(total->isVisible() && total->text().contains("allocated") && total->text().contains("apparent"));
    const auto all=total->text();
    assert(selected->text().startsWith("1 selected") && reset->isEnabled());
    auto click=[&](int row,Qt::KeyboardModifiers mods) {
        const auto idx=model->index(row,0);
        rows->scrollTo(idx);
        QApplication::processEvents();
        QTest::mouseClick(rows->viewport(),Qt::LeftButton,mods,rows->visualRect(idx).center());
    };
    click(0,Qt::NoModifier);
    click(2,Qt::ShiftModifier);
    assert(selected->text().startsWith("3 selected") && !open->isEnabled() && !show->isEnabled());
    assert(total->text()==all && selected->toolTip().contains("3 files"));
    click(1,Qt::ControlModifier);
    assert(selected->text().startsWith("2 selected") && !singleSelection(rows).isValid());
    auto subtotal=selected->text();
    preview(w);
    model->sortBy(ItemModel::Size);
    assert(total->text()==all && selected->text()==subtotal);
    model->sortBy(ItemModel::Size);
    click(2,Qt::ControlModifier);
    assert(singleSelection(rows).data()=="Northern Lights 01.mkv" && open->isEnabled() && show->isEnabled());
    QTest::keyClick(rows,Qt::Key_A,Qt::ControlModifier);
    assert(selected->text().startsWith("4 selected") && selected->text().section("selected",1)==all.section("Results",1));
    QTest::keyClick(rows,Qt::Key_Escape);
    assert(!open->isEnabled() && !reset->isEnabled() && selected->text().contains("Shift"));
    click(1,Qt::NoModifier);
    reset->click();
    assert(!show->isEnabled() && !rows->selectionModel()->hasSelection());
    rows->setCurrentIndex(model->index(1,0));
    w.findChild<QPushButton*>("home")->click();
    w.findChild<QPushButton*>("backToResults")->click();
    assert(scans==1 && model->rowCount()==4 && clear->isVisible());
    run();
    assert(scans==2 && model->rowCount()==4 && rows->currentIndex().data()=="Northern Lights 02.MKV");
    assert(summary->text().contains("Last 30 days") && search->text()=="lights north*");
    w.findChild<QPushButton*>("showTree")->click();
    assert(tabs->currentIndex()==1 && w.findChild<QTreeView*>("tree")->currentIndex().data()=="Northern Lights 02.MKV");
    tabs->setCurrentIndex(2);
    w.resize(840,680);
    QApplication::processEvents();
    assert(w.size()==QSize(840,680) && filters->isVisible() && search->width()>=150);
    preview(w);
    edit([&](QDialog *d) {
        assert(d->width()<w.width() && d->height()<w.height());
        auto apply=d->findChild<QPushButton*>("applyFilters");
        auto modified=d->findChild<QComboBox*>("modified");
        auto from=d->findChild<QDateEdit*>("modifiedFrom"),to=d->findChild<QDateEdit*>("modifiedTo");
        assert(modified->currentIndex()==F::Recent && !from->isVisible());
        modified->setCurrentIndex(F::Between);
        from->setDate(QDate(2002,1,1));
        to->setDate(QDate(2001,12,31));
        assert(!apply->isEnabled() && from->isVisible() && to->isVisible());
        from->setDate(QDate(2001,1,1));
        QApplication::processEvents();
        assert(apply->isEnabled() && d->width()<w.width() && d->height()<w.height());
        assert(!from->geometry().intersects(to->geometry()));
        apply->click();
    });
    waitFor([&]{return model->rowCount()==1 && count->text()=="1 result";});
    assert(model->index(0,0).data()=="Northern Lights 04.mkv");
    edit([&](QDialog *d) {
        d->findChild<QPushButton*>("resetFilters")->click();
        assert(d->findChild<QLineEdit*>("extensions")->text().isEmpty());
        QTest::keyClick(d,Qt::Key_Escape);
    });
    assert(count->text()=="1 result" && summary->text().contains("2001"));
    clear->click();
    QApplication::processEvents();
    assert(!reset->isEnabled() && !selected->text().contains("selected") && total->text()!=all);
    assert(search->text().isEmpty() && volume->currentIndex()==0 && kind->currentIndex()==ItemModel::All);
    assert(!clear->isVisible() && !summary->isVisible() && rows->rootIsDecorated() && scans==2);
    assert(summary->text().isEmpty() && summary->toolTip().isEmpty());
    fixtureRankingSizes(false);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}
