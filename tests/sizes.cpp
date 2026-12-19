#include "window.hpp"
#include "navigation.hpp"
#include "comparison.hpp"
#include "storage_map.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeView>
#include <algorithm>
#include <cassert>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);
void fixtureSizeExamples(bool enabled,bool missing);
void fixtureMissingBlocks(bool);

namespace {
constexpr auto apparent=SizeMetric::Apparent,allocated=SizeMetric::Allocated;
constexpr uint64_t MiB=1ULL<<20,GiB=1ULL<<30;
constexpr uint64_t liveLength=78*GiB+256*MiB+28;

Id find(const Report &r,const std::string &name) {
    for (Id id:r.order) if (r.path(id)=="Sizes/"+name) return id;
    assert(false);
    return none;
}

void accounting(const Inventory &inventory) {
    Progress p;
    auto r=scan(inventory,false,p,{});
    assert(!r.stopped && !r.condensed() && !r.total.skipped && r.links==1);
    assert(r.perVolume[0].snapshotsExcluded==1 && r.history.files.empty());
    assert(r.perVolume[0].apparent==liveLength && r.space().used==304*GiB);
    assert(r.canCompare() && !r.legacySizes && !r.missingSizes);
    assert(r.apparentOrder.size()==r.order.size() && r.apparentChildren.size()==r.children.size());
    const auto disk=find(r,"Virtual machines/Studio.qcow2"),folder=find(r,"Virtual machines");
    assert(r.items[disk].apparent==64*GiB && r.items[disk].bytes==0);
    assert(r.items[folder].apparent==68*GiB && r.items[folder].bytes==4096);
    assert(r.live.files[0]==find(r,"Films/Expedition.mkv") && r.live.dirs[0]==find(r,"Films"));
    assert(r.apparentLive.files[0]==disk && r.apparentLive.dirs[0]==folder);
    assert(r.apparentLive.direct[0]==(DirectFolder{folder,68*GiB}));
    assert(r.items[find(r,"Projects")].apparent==GiB+28);
    const auto &compressed=r.items[find(r,"Projects/Sensor data.bin")];
    assert(compressed.apparent==GiB && compressed.bytes==128*MiB);
    const auto &one=r.items[find(r,"Archive/Original.tar")],&two=r.items[find(r,"Archive/Mirror.tar")];
    assert(one.apparent==256*MiB && two.apparent==one.apparent && one.has(Duplicate)!=two.has(Duplicate));
    assert(r.items[find(r,"Archive")].apparent==256*MiB);
    assert(r.items[find(r,"Studio")].apparent==GiB && r.items[find(r,"Studio")].bytes==GiB+4096);

    ItemFilter filter=ItemModel::Files;
    filter.advanced.lower={"10",3};
    assert(ItemModel::collect(r,{},filter,-1).roots.empty());
    filter.advanced.sizeMetric=apparent;
    auto rows=ItemModel::collect(r,{},filter,-1);
    assert(rows.roots==std::vector<Id>{disk} && rows.apparentRoots==rows.roots);
    filter.advanced.lower={"0",0};
    filter.advanced.upper={"1",3};
    assert(ItemModel::collect(r,"*.bin",filter,-1).roots.size()==1);
    filter.kind=ItemModel::Directories;
    assert(ItemModel::collect(r,"Projects",filter,-1).roots.empty());
    filter.advanced.upper={"1073741852",0};
    assert(ItemModel::collect(r,"Projects",filter,-1).roots.size()==1);

    Progress both;
    both.includeSnapshots=true;
    const auto historical=scan(inventory,false,both,{});
    assert(historical.perVolume[0].apparent==liveLength && historical.liveBytes()==r.liveBytes());
    assert(historical.items[find(historical,"History")].apparent==128*GiB+512*MiB);
    assert(historical.apparentHistory.files[0]==find(historical,"History/Previous.img"));
    assert(historical.history.files[0]==find(historical,"History/Take 01.raw"));
    assert(historical.perVolume[0].snapshotBytes==536*MiB+4096);

    // Exercise both orders with grouped folders, flat filters and multiple mounts.
    ItemModel items(nullptr);
    items.setReport(&r);
    QAbstractItemModelTester tester(&items,QAbstractItemModelTester::FailureReportingMode::Fatal);
    for (auto kind:{ItemModel::All,ItemModel::Directories,ItemModel::Files}) {
        items.filter({},kind,0);
        for (int column:{ItemModel::Apparent,ItemModel::Size})
            for (auto direction:{Qt::DescendingOrder,Qt::AscendingOrder}) {
                items.sort(column,direction);
                for (Id id:r.order) {
                    const auto &e=r.items[id];
                    auto index=items.forNode(id);
                    if ((kind==ItemModel::Files && e.has(Directory)) ||
                        (kind==ItemModel::Directories && !e.has(Directory))) {
                        assert(!index.isValid());
                        continue;
                    }
                    assert(index.isValid() && index.internalId()==id);
                    assert(items.index(index.row(),0,index.parent())==index);
                }
            }
    }
    Progress external;
    auto multiple=scan(inventory,true,external,{});
    items.setReport(&multiple);
    items.sortBy(ItemModel::Apparent);
    assert(items.index(0,0).data()=="Virtual machines");
    for (Id id:multiple.order) assert(items.forNode(id).isValid());
    items.setReport(nullptr);
}

void unavailableBlocks(const Inventory &inventory) {
    Progress p,q;
    auto before=scan(inventory,false,p,{});
    fixtureMissingBlocks(true);
    auto r=scan(inventory,false,q,{});
    fixtureMissingBlocks(false);
    const auto file=find(r,"Projects/Sensor data.bin"),project=find(r,"Projects");
    const auto sparse=find(r,"Virtual machines/Studio.qcow2");
    assert(r.total.skipped==4 && r.perVolume[0].skipped==4 && r.issues.size()==4 && r.partialTarget());
    assert(r.links==1 && r.perVolume[0].apparent==liveLength && !r.missingSizes);
    assert(before.liveBytes()-r.liveBytes()==384*MiB+4096);
    assert(r.items[sparse].size(allocated)==0 && !r.items[sparse].has(Partial));
    assert(r.items[file].size(allocated)==unknownSize && r.items[file].apparent==GiB);
    MapLevel map;
    map.load(&r,false,project);
    assert(std::ranges::find(map.rows,file)!=map.rows.end() && !map.hasSize(file));
    assert(map.hasSize(sparse) && map.size(sparse)==0);
    assert(r.items[project].has(Partial) && r.items[find(r,"Studio")].has(Partial));
    assert(std::ranges::find(r.live.files,file)==r.live.files.end());
    assert(std::ranges::find(r.apparentLive.files,file)!=r.apparentLive.files.end());
    assert(std::ranges::none_of(r.live.direct,[&](auto d){return d.id==project;}));
    TreeModel tree(nullptr);
    tree.setReport(&r);
    ItemModel items(nullptr);
    items.setReport(&r);
    items.filter({},ItemModel::Files,-1);
    for (auto direction:{Qt::DescendingOrder,Qt::AscendingOrder}) {
        tree.sort(TreeModel::Size,direction);
        items.sort(ItemModel::Size,direction);
        const auto node=tree.forNode(file,TreeModel::Size);
        assert(node.data()=="—" && node.row()==tree.rowCount(node.parent())-1);
        assert(items.forNode(file,ItemModel::Size).data()=="—");
        assert(!tree.forNode(file,TreeModel::Share).data(Qt::UserRole).isValid());
    }
    ItemFilter only=ItemModel::Files;
    only.advanced.upper={"0",0};
    assert(ItemModel::collect(r,"*.bin",only,-1).roots.empty());
    for (bool reverse:{false,true}) {
        Comparison c;
        Progress progress;
        c.capture(reverse?r:before,{},progress,{});
        c.compare(reverse?before:r,{},progress,{});
        assert(c.state==Comparison::Ready && c.partial && !c.totals(false,allocated));
        assert(!c.group(false,true,allocated).changed && !c.group(false,false,allocated).changed);
    }
}

void missingAndLegacy(const Inventory &inventory) {
    fixtureSizeExamples(true,true);
    Progress p;
    auto r=scan(inventory,false,p,{});
    fixtureSizeExamples(true,false);
    assert(r.canCompare() && !r.legacySizes && r.missingSizes && r.perVolume[0].apparent==unknownSize);
    const auto project=find(r,"Projects"),notes=find(r,"Projects/Notes.md");
    assert(r.items[project].apparent==unknownSize && r.items[notes].apparent==unknownSize);
    assert(std::ranges::find(r.apparentLive.dirs,project)==r.apparentLive.dirs.end());
    assert(std::ranges::none_of(r.apparentLive.direct,[&](auto f){return f.id==project;}));
    ItemFilter only=ItemModel::Files;
    only.advanced.sizeMetric=apparent;
    only.advanced.upper={"0",0};
    assert(ItemModel::collect(r,{},only,-1).roots==std::vector<Id>{find(r,"Projects/Empty.txt")});
    TreeModel tree(nullptr);
    tree.setReport(&r,apparent);
    ItemModel items(nullptr);
    items.setReport(&r);
    items.filter({},ItemModel::Files,-1);
    QAbstractItemModelTester tester(&tree,QAbstractItemModelTester::FailureReportingMode::Fatal);
    for (auto direction:{Qt::DescendingOrder,Qt::AscendingOrder}) {
        tree.sort(TreeModel::Apparent,direction);
        items.sort(ItemModel::Apparent,direction);
        auto unknown=tree.forNode(notes,TreeModel::Apparent);
        assert(unknown.data()=="—" && unknown.row()==tree.rowCount(unknown.parent())-1);
        assert(unknown.parent()==tree.forNode(project));
        assert(items.forNode(notes).row()==items.rowCount()-1);
        assert(tree.index(0,TreeModel::Apparent).data()=="—");
        assert(!tree.forNode(find(r,"Films"),TreeModel::Share).data(Qt::UserRole).isValid());
    }
    assert(addLength(UINT64_MAX-1,2)==unknownSize && addLength(unknownSize,1)==unknownSize);
    Report old;
    old.legacySizes=true;
    old.volumes={inventory.volumes[0]};
    old.perVolume.resize(1);
    const auto root=old.add("Sizes",none,0,0,Directory|Root);
    const auto file=old.add("one.txt",root,0,4096,0,1234);
    Progress rank;
    rankMetadata(old,rank,{});
    assert(!old.canCompare() && old.datedEntries==1);
    items.setReport(&old,ItemModel::collect(old,{},ItemModel::All,-1),true,apparent);
    tree.setReport(&old,apparent,true);
    const std::array<SizeModel*,2> models{&items,&tree};
    for (auto model:models) {
        const auto column=model->sizeColumn(apparent);
        model->sortBy(column);
        assert(model->sortMetric()==allocated && !model->isAscending());
        assert(model->forNode(file,column).data()=="—");
        assert(model->headerData(column,Qt::Horizontal,Qt::ToolTipRole).toString().contains("helper"));
    }
    Navigation view;
    view.filter=only;
    view.filter.advanced.extensions="txt";
    view.resolve(old,{});
    assert(view.filter.advanced.upper.text.isEmpty() && view.filter.advanced.extensions=="txt");
    assert(view.rows.roots==std::vector<Id>{file});
    QWidget parent;
    parent.resize(840,680);
    QTimer::singleShot(0,&parent,[&]{
        auto dialog=parent.findChild<QDialog*>("filterDialog");
        assert(dialog && !dialog->findChild<QComboBox*>("filterMetric")->isEnabled());
        assert(dialog->findChild<QComboBox*>("modified")->isEnabled());
        assert(dialog->findChild<QPushButton*>("overOne")->isEnabled());
        dialog->reject();
    });
    assert(!editFilters(&parent,old,view.filter));
    tree.setReport(nullptr);
    items.setReport(nullptr);
    r.discardIndex();
    assert(!r.canCompare() && r.apparentChildren.empty() && r.apparentLive.direct.empty());
}

template<class Predicate> void waitFor(Predicate done) {
    QElapsedTimer timer;timer.start();
    while (!done()) {QTest::qWait(4);assert(timer.elapsed()<6000);}
    QApplication::processEvents();
}

void clickColumn(QTreeView *view,int column) {
    auto header=view->header();
    const auto x=header->sectionViewportPosition(column)+header->sectionSize(column)/2;
    assert(x>0 && x<header->viewport()->width());
    QTest::mouseClick(header->viewport(),Qt::LeftButton,{},QPoint(x,header->height()/2));
    QApplication::processEvents();
}

void checkWidth(QTreeView *view) {
    QApplication::processEvents();
    assert(view->horizontalScrollBar()->maximum()==0);
    auto header=view->header();
    for (int i=0;i<header->count();++i) {
        if (header->isSectionHidden(i)) continue;
        assert(header->sectionViewportPosition(i)+header->sectionSize(i)<=view->viewport()->width());
        auto title=view->model()->headerData(i,Qt::Horizontal).toString();
        if (!title.endsWith(" ↓") && !title.endsWith(" ↑")) title+=" ↑";
        assert(header->sectionSize(i)>=header->fontMetrics().horizontalAdvance(title)+14);
    }
}
}

void testSizes(const Inventory &drives,void (*preview)(QWidget &)) {
    auto inventory=drives;
    inventory.volumes[0].path="Sizes";
    fixtureSubvolumes("Sizes/History","Sizes/Projects");
    fixtureSizeExamples(true,false);
    accounting(inventory);
    unavailableBlocks(inventory);
    missingAndLegacy(inventory);

    std::atomic<unsigned> scans=0;
    Window w(nullptr,[&]{++scans;return inventory;});
    w.resize(1120,820);
    w.show();
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto button=w.findChild<QPushButton*>("scan");
    auto details=w.findChild<QPushButton*>("details");
    auto rank=w.findChild<QComboBox*>("rankMetric");
    auto mode=w.findChild<QComboBox*>("directoryMode");
    auto folder=w.findChild<QAbstractButton*>("directory1");
    auto file=w.findChild<QAbstractButton*>("file1");
    auto tree=w.findChild<QTreeView*>("tree"),items=w.findChild<QTreeView*>("items");
    auto hierarchy=static_cast<TreeModel*>(tree->model());
    auto listing=static_cast<ItemModel*>(items->model());
    QAbstractItemModelTester treeCheck(hierarchy,QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester itemCheck(listing,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto scan=[&]{
        button->click();
        waitFor([&]{return details->isEnabled();});
    };
    scan();
    assert(scans==1 && rank->isEnabled() && rank->currentIndex()==0);
    assert(file->accessibleName().contains("Expedition.mkv"));
    rank->setCurrentIndex(1);
    for (int selection:{1,2,0}) {
        mode->setCurrentIndex(selection);
        assert(folder->accessibleName().contains("Virtual machines"));
        assert(folder->accessibleName().contains("68.0 GiB"));
        assert(file->accessibleName().contains("64.0 GiB apparent"));
    }
    preview(w);
    file->click();
    assert(tabs->currentIndex()==1 && tree->currentIndex().data()=="Studio.qcow2");
    assert(hierarchy->sortMetric()==allocated);
    const QPersistentModelIndex disk=tree->currentIndex();
    assert(QModelIndex(disk).siblingAtColumn(TreeModel::Share).data()=="0%");
    clickColumn(tree,TreeModel::Apparent);
    assert(hierarchy->sortMetric()==apparent && !hierarchy->isAscending());
    assert(tree->currentIndex()==disk && disk.parent().row()==0 && tree->isExpanded(disk.parent()));
    for (int column:{TreeModel::Name,TreeModel::Drive,TreeModel::Type,TreeModel::Share}) {
        for (int pass=0;pass<2;++pass) {
            clickColumn(tree,column);
            assert(hierarchy->sortColumn()==column && hierarchy->isAscending()==((column!=TreeModel::Share)!=bool(pass)));
            assert(tree->currentIndex()==disk && tree->isExpanded(disk.parent()));
            assert(hierarchy->sortMetric()==apparent);
        }
    }
    clickColumn(tree,TreeModel::Apparent);
    assert(QModelIndex(disk).siblingAtColumn(TreeModel::Share).data()=="94.1%");
    assert(QModelIndex(disk).siblingAtColumn(TreeModel::Size).data()=="0 B");
    assert(QModelIndex(disk).siblingAtColumn(TreeModel::Apparent).data()=="64.0 GiB");
    assert(disk.data(Qt::ToolTipRole).toString().contains("68,719,476,736"));
    assert(hierarchy->headerData(TreeModel::Apparent,Qt::Horizontal,Qt::DisplayRole)
           .toString().endsWith("↓"));
    tree->expand(hierarchy->index(1,0,hierarchy->index(0,0)));
    checkWidth(tree);
    preview(w);
    clickColumn(tree,TreeModel::Apparent);
    assert(hierarchy->isAscending() && disk.row()==1 && tree->isExpanded(disk.parent()));
    QTest::keyClick(tree,Qt::Key_1,Qt::AltModifier);
    assert(hierarchy->sortMetric()==allocated && !hierarchy->isAscending() && tree->currentIndex()==disk);
    QTest::keyClick(tree,Qt::Key_2,Qt::AltModifier);
    assert(hierarchy->sortMetric()==apparent && !hierarchy->isAscending());

    tabs->setCurrentIndex(2);
    QApplication::processEvents();
    clickColumn(items,ItemModel::Apparent);
    assert(listing->sortMetric()==apparent && !listing->isAscending());
    const auto first=listing->index(0,0);
    assert(first.data()=="Virtual machines");
    items->expand(first);
    items->setCurrentIndex(listing->index(0,0,first));
    const QPersistentModelIndex selected=items->currentIndex();
    assert(selected.data()=="Studio.qcow2");
    for (int column:{ItemModel::Name,ItemModel::Drive,ItemModel::Location,ItemModel::Type}) {
        for (int pass=0;pass<2;++pass) {
            clickColumn(items,column);
            assert(listing->sortColumn()==column && listing->isAscending()==!pass);
            assert(items->isExpanded(selected.parent()) && items->currentIndex()==selected);
        }
    }
    clickColumn(items,ItemModel::Apparent);
    clickColumn(items,ItemModel::Size);
    assert(items->isExpanded(selected.parent()) && items->currentIndex()==selected && selected.parent().row()!=0);
    clickColumn(items,ItemModel::Apparent);
    assert(items->currentIndex()==selected && selected.parent().row()==0);
    w.resize(840,680);
    checkWidth(items);
    assert(w.size()==QSize(840,680));
    preview(w);
    tabs->setCurrentIndex(1);
    checkWidth(tree);
    tabs->setCurrentIndex(2);
    auto filters=w.findChild<QPushButton*>("filters");
    QTimer::singleShot(0,&w,[&]{
        auto d=w.findChild<QDialog*>("filterDialog");
        assert(d && d->isModal() && d->height()<w.height() && d->width()<w.width());
        auto choice=d->findChild<QComboBox*>("filterMetric");
        assert(choice->isEnabled() && choice->currentIndex()==0);
        choice->setCurrentIndex(1);
        d->findChild<QPushButton*>("overOne")->click();
        d->findChild<QPushButton*>("applyFilters")->click();
    });
    filters->click();
    waitFor([&]{return listing->rowCount()==4 && !items->rootIsDecorated();});
    assert(w.findChild<QLabel*>("filterSummary")->text().contains("Apparent > 1 GiB"));
    assert(listing->index(0,0).data()=="Studio.qcow2");
    clickColumn(items,ItemModel::Size);
    assert(listing->rowCount()==4 && listing->index(0,0).data()=="Expedition.mkv");
    clickColumn(items,ItemModel::Apparent);
    clickColumn(items,ItemModel::Apparent);
    assert(listing->isAscending() && listing->index(0,0).data()=="Concert.mp4");
    items->setCurrentIndex(listing->index(3,0));
    w.findChild<QPushButton*>("home")->click();
    w.findChild<QPushButton*>("backToResults")->click();
    assert(scans==1 && listing->isAscending() && rank->currentIndex()==1);
    scan();
    assert(scans==2 && rank->currentIndex()==1 && listing->sortMetric()==apparent && listing->isAscending());
    assert(listing->rowCount()==4 && items->currentIndex().data()=="Studio.qcow2");
    assert(hierarchy->sortMetric()==apparent && !hierarchy->isAscending() && tree->currentIndex().data()=="Studio.qcow2");
    fixtureSizeExamples(false,false);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}
