// Synthetic data only. Never enumerate the machine running this test.
#include "navigation.hpp"
#include "change_view.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QTabBar>
#include <QTest>
#include <QTreeView>
#include <algorithm>
#include <cassert>
#include <iostream>
#include <semaphore>
#include <sys/resource.h>
#include <thread>

using namespace lens;

static Report synthetic(int folders,int files,bool reverse=false) {
    Report r;
    r.volumes.push_back({33,"/fixture","/dev/test","ext4","/"});
    r.perVolume.resize(1);
    r.items.reserve(1+folders*(files+1));
    const auto root=r.add("/fixture",none,0,0,Directory|Root,unknownModified,0);
    for (int i=0;i<folders;++i) {
        auto folder=r.add("Folder"+std::to_string(reverse?folders-1-i:i),root,0,0,Directory,unknownModified,0);
        for (int j=0;j<files;++j) {
            auto n=i*files+j;
            auto name="Archive-"+std::to_string(n)+"-2026-12-15"+(n%13?".bin":".mkv");
            r.add(name,folder,0,((n*1297LL)%999999)*4096,0,1700000000,((n*7993LL)%999999)*4096);
        }
    }
    r.total.dirs=r.perVolume[0].dirs=folders;
    r.total.files=r.perVolume[0].files=folders*files;
    return r;
}

static int benchmarkFolders() {
    return qEnvironmentVariableIntValue("DISKLENS_BENCHMARK_LARGE")==1?2000:1000;
}

void benchmarkSearch() {
    const auto folders=benchmarkFolders();
    auto r=synthetic(folders,1000);
    const size_t matches=(folders*1000+12)/13;
    std::cout<<folders*1000<<" files, "<<folders<<" folders\n";
    Progress progress;
    QElapsedTimer ranking;
    ranking.start();
    rankMetadata(r,progress,{});
    std::cout<<"Ranking and tree construction  "<<ranking.elapsed()<<" ms\n";
    ItemFilter advanced=ItemModel::Files;
    advanced.advanced.upper={"4",3};
    advanced.advanced.modified=AdvancedFilters::Since;
    advanced.advanced.from=QDate(2020,1,1);
    advanced.advanced.extensions="mkv, mp4";
    advanced.advanced.hidden=AdvancedFilters::Exclude;
    const ItemFilter filters[]={ItemModel::All,ItemModel::Files,{ItemModel::Files,{FileType::Video,false}},advanced};
    for (auto filter:filters) for (int trial=0;trial<3;++trial) {
        const auto query=filter.advanced.active()?QStringLiteral("archive *-2026-1?-15.mkv"):
                         filter.category.active()?QString():QStringLiteral(".MKV");
        QEventLoop loop;
        QTimer timer;
        timer.setTimerType(Qt::PreciseTimer);
        QElapsedTimer clock;
        qint64 last=0,gap=0;
        int ticks=0;
        auto heartbeat=[&]{
            auto now=clock.elapsed();
            gap=std::max(gap,now-last);
            last=now;
            ++ticks;
        };
        QObject::connect(&timer,&QTimer::timeout,heartbeat);
        timer.start(5);
        clock.start();
        ItemRows rows;
        qint64 duration=0;
        std::jthread worker([&](std::stop_token token){
            lowerWorkerPriority();
            QElapsedTimer watch;
            watch.start();
            rows=ItemModel::collect(r,query,filter,-1,token);
            duration=watch.elapsed();
            QMetaObject::invokeMethod(&loop,&QEventLoop::quit,Qt::QueuedConnection);
        });
        loop.exec();
        worker.join();
        assert(rows.roots.size()==matches && rows.apparentRoots.size()==rows.roots.size());
        assert(rows.totals.files==matches && !rows.totals.folders && !rows.totals.covered);
        assert(rows.totals.allocated && rows.totals.apparent);
        assert(std::ranges::is_sorted(rows.apparentRoots,[&](Id a,Id b){return r.largerFirst(a,b,SizeMetric::Apparent);}));
        assert(ticks>0 || duration<10);
        heartbeat();
        struct rusage usage{};
        assert(!getrusage(RUSAGE_SELF,&usage));
        const char *label=filter.advanced.active()?"Advanced":filter.category.active()?"Video":
                          filter.kind==ItemModel::All?"All":"Files";
        std::cout<<label<<"  "<<rows.roots.size()<<" matches  "
                 <<duration<<" ms  "<<ticks-1<<" timer ticks  "<<gap<<" ms max gap  "
                 <<usage.ru_maxrss<<" KiB peak RSS\n";
    }
    ItemModel list(nullptr);
    list.setReport(&r,ItemModel::collect(r,{},ItemModel::Files,-1),false);
    for (int column:{ItemModel::Name,ItemModel::Location,ItemModel::Type}) {
        QEventLoop loop;
        QTimer timer;
        QElapsedTimer clock;
        qint64 last=0,gap=0;
        auto tick=[&]{
            gap=std::max(gap,clock.elapsed()-last);
            last=clock.elapsed();
            if (!list.isSorting()) loop.quit();
        };
        QObject::connect(&timer,&QTimer::timeout,tick);
        timer.setTimerType(Qt::PreciseTimer);
        timer.start(5);
        clock.start();
        list.sortBy(column);
        assert(list.isSorting());
        loop.exec();
        assert(list.sortColumn()==column && list.isAscending());
        if (column==ItemModel::Name) assert(list.index(0,0).data().toString().startsWith("Archive-0-"));
        std::cout<<"Sort "<<list.headerData(column,Qt::Horizontal,Qt::DisplayRole).toString().toStdString()
                 <<"  "<<list.rowCount()<<" rows  "<<clock.elapsed()<<" ms  "<<gap<<" ms max timer gap\n";
    }
}

// Measure both passes separately from the normal walk and ranking. Release
// the old index before creating the second report, as for an all-drives scan.
void benchmarkChanges() {
    Progress p;
    const auto folders=benchmarkFolders();
    const size_t count=folders*1000;
    auto r=synthetic(folders,1000);
    rankMetadata(r,p,{});
    Comparison comparison;
    QEventLoop loop;
    QTimer timer;
    QElapsedTimer elapsed;
    timer.setTimerType(Qt::PreciseTimer);
    qint64 last=0,gap=0;
    auto sample=[&]{
        gap=std::max(gap,elapsed.elapsed()-last);
        last=elapsed.elapsed();
    };
    QObject::connect(&timer,&QTimer::timeout,sample);
    timer.start(5);
    elapsed.start();
    qint64 capture=0,compare=0;
    uint64_t reference=0;
    std::jthread worker([&](std::stop_token token) {
        lowerWorkerPriority();
        QElapsedTimer time;
        time.start();
        reference=comparison.capture(r,{},p,token);
        capture=time.elapsed();
        r={};
        r=synthetic(folders,1000);
        unsigned file=0;
        for (auto &entry:r.items) if (!entry.has(Directory) && !(++file%10)) {
            entry.bytes+=4096;
            entry.apparent+=256;
        }
        rankMetadata(r,p,token);
        time.restart();
        comparison.compare(r,{},p,token);
        compare=time.elapsed();
        QMetaObject::invokeMethod(&loop,&QEventLoop::quit,Qt::QueuedConnection);
    });
    loop.exec();
    worker.join();
    sample();
    if (comparison.state==Comparison::TooLarge) {
        std::cout<<"Insufficient comparison budget for "<<count<<" files.\n";
        return;
    }
    assert(comparison.state==Comparison::Ready);
    for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
        const auto &files=comparison.group(false,true,metric);
        assert(files.changed==count/10 && files.growing.size()==count/10 && files.shrinking.empty());
        assert(files.count(Comparison::Unchanged)==count-count/10);
        assert(comparison.group(false,false,metric).changed==count/1000);
    }
    struct rusage usage{};
    assert(!getrusage(RUSAGE_SELF,&usage));
    std::cout<<count<<" files, "<<count/10<<" changed, 2 metrics  "<<capture<<" ms capture  "
             <<compare<<" ms compare  "<<gap<<" ms max timer gap  "<<reference/1024<<" KiB baseline  "
             <<comparison.memory()/1024<<" KiB retained  "<<usage.ru_maxrss<<" KiB peak RSS\n";
}

// Check both sides of the large-sort boundary against the same ordering
// used by direct lookups. Include equal sizes, unknowns and all eight bytes.
static void sizeOrder() {
    for (int count:{4095,4096,4097,12500}) {
        Report r;
        r.volumes={{33,"/fixture","/dev/test","ext4","/"}};
        r.perVolume.resize(1);
        const auto root=r.add("/fixture",none,0,0,Directory|Root,0,0);
        std::vector<Id> expected;
        for (int i=0;i<count;++i) {
            const uint64_t sizes[]={0,4096,4096,1ULL<<32,1ULL<<56,unknownSize-1,unknownSize};
            const auto length=count==4096?42:sizes[i%std::size(sizes)];
            const auto flags=count!=4096 && i%23==0?Partial:0;
            expected.push_back(r.add(std::to_string(i),root,0,count==4096?0:(i%11)*4096,flags,0,length));
        }
        Progress p;
        rankMetadata(r,p,{});
        for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
            std::sort(expected.begin(),expected.end(),[&](Id a,Id b){return r.largerFirst(a,b,metric);});
            assert((metric==SizeMetric::Allocated?r.order:r.apparentOrder)==expected);
            assert(std::ranges::equal(r.siblings(r.items.size(),metric),expected));
        }
        for (Id i=0;i<r.order.size();++i) assert(r.positions[r.order[i]]==i);
    }
}

static void sortDuringFiltering() {
    auto r=synthetic(2,SortTask::threshold+5);
    Progress p;
    rankMetadata(r,p,{});
    ItemModel items(nullptr);
    items.setReport(&r);
    items.filter({},ItemModel::Files,-1);
    items.sortBy(ItemModel::Location);
    items.sortBy(ItemModel::Name);
    items.sortBy(ItemModel::Name);
    assert(items.isSorting() && !items.isAscending());
    items.filter("Archive-",ItemModel::Files,-1);
    assert(QTest::qWaitFor([&]{return !items.isSorting();}));
    assert(items.sortColumn()==ItemModel::Name && !items.isAscending());
    const auto last=QString("Archive-%1-").arg(r.total.files-1);
    assert(items.index(0,0).data().toString().startsWith(last));
    for (Id row=0;row<Id(items.rowCount());++row) {
        auto index=items.index(row,0);
        assert(items.forNode(index.internalId())==index);
    }
    items.sortBy(ItemModel::Name);
    items.sortBy(ItemModel::Size);
    QApplication::processEvents();
    assert(!items.isSorting() && items.sortColumn()==ItemModel::Size);
    TreeModel tree(nullptr);
    tree.setReport(&r);
    const QPersistentModelIndex folder=tree.forNode(1);
    const QPersistentModelIndex selected=tree.forNode(12);
    tree.sortBy(TreeModel::Name);
    assert(QTest::qWaitFor([&]{return !tree.isSorting();}));
    assert(selected.parent()==folder && selected.row()==10 && tree.index(10,0,folder)==selected);
    tree.sortBy(TreeModel::Name);
    items.sortBy(ItemModel::Name);
    tree.setReport(nullptr);
    items.setReport(nullptr);
    r={};
    QApplication::processEvents();
    assert(!items.rowCount() && !tree.rowCount() && !selected.isValid());
}

// Simulate a second click, a filter change and leaving Changes before
// queued sort results are delivered. Only the last request may take effect.
static void sortDuringComparison() {
    auto r=synthetic(2,SortTask::threshold);
    Progress p;
    rankMetadata(r,p,{});
    Comparison comparison;
    assert(comparison.capture(r,{},p,{}));
    r=synthetic(2,SortTask::threshold);
    for (auto &entry:r.items) if (!entry.has(Directory)) entry.bytes+=4096;
    rankMetadata(r,p,{});
    comparison.compare(r,{},p,{});
    assert(comparison.state==Comparison::Ready);
    ChangeView view;
    ChangeSelection files;
    files.chosen=files.files=true;
    view.setReport(&r,&comparison,files);
    auto table=view.findChild<QTreeView*>("changeTable");
    auto model=table->model();
    assert(model->rowCount()==int(r.total.files));
    const QPersistentModelIndex selected=model->index(15,0);
    const auto name=selected.data();
    table->setCurrentIndex(selected);
    model->sort(1,Qt::AscendingOrder);
    model->sort(0,Qt::AscendingOrder);
    model->sort(0,Qt::DescendingOrder);
    assert(QTest::qWaitFor([&]{return model->headerData(0,Qt::Horizontal)=="Name ↓";}));
    assert(selected.data()==name && table->currentIndex()==selected);
    assert(model->index(0,0).data().toString().startsWith(QString("Archive-%1-").arg(r.total.files-1)));
    model->sort(0,Qt::AscendingOrder);
    view.findChild<QTabBar*>("changeFilter")->setCurrentIndex(Comparison::Growth);
    assert(QTest::qWaitFor([&]{return model->headerData(0,Qt::Horizontal)=="Name ↑";}));
    assert(model->index(0,0).data().toString().startsWith("Archive-0-"));
    model->sort(0,Qt::DescendingOrder);
    view.setReport(nullptr,nullptr);
    comparison={};
    r={};
    QApplication::processEvents();
    assert(!model->rowCount() && !selected.isValid());
}

void checkLarge() {
    sizeOrder();
    sortDuringFiltering();
    sortDuringComparison();
    auto r=synthetic(100,1000);
    Progress p;
    p.setPaused(true);
    std::binary_semaphore ranking(0);
    p.onStage=[&](Progress::Stage s){if (s==Progress::Ranking) ranking.release();};
    std::jthread work([&](std::stop_token stop){rankMetadata(r,p,stop);});
    ranking.acquire();
    work.request_stop();
    work.join();
    assert(r.totalsOnly() && r.total.files==100000 && r.perVolume[0].hiddenFiles==100000);
    assert(r.starts.empty() && r.order.empty() && r.names.empty() && r.live.files.empty());
    assert(!r.canCompare() && r.apparentChildren.empty() && r.apparentLive.files.empty());
    auto small=synthetic(2,10);
    Progress paused;
    paused.setPaused(true);
    std::stop_source stopped;
    stopped.request_stop();
    rankMetadata(small,paused,stopped.get_token());
    assert(small.stopped && !small.totalsOnly() && small.order.size()==22);
    assert(ItemModel::collect(small,".bin",ItemModel::Files,-1,stopped.get_token()).roots.empty());
    const ItemFilter videos{ItemModel::Files,{FileType::Video,false}};
    assert(ItemModel::collect(small,{},videos,-1,stopped.get_token()).roots.empty());
    assert(ItemModel::collect(small,{},videos,-1).roots.size()==2);

    auto before=synthetic(100,2),after=synthetic(100,2,true);
    Progress normal;
    rankMetadata(before,normal,{});
    rankMetadata(after,normal,{});
    Comparison comparison;
    assert(comparison.capture(before,{},normal,{}));
    normal.setPaused(true);
    std::binary_semaphore comparing(0);
    normal.onStage=[&](Progress::Stage stage){if (stage==Progress::Comparing) comparing.release();};
    std::jthread cancelled([&](std::stop_token stop){comparison.compare(after,{},normal,stop);});
    comparing.acquire();
    cancelled.request_stop();
    cancelled.join();
    assert(comparison.state==Comparison::Incomplete && !comparison.memory() && !after.stopped);
    normal.setPaused(false);
    TreeModel tree(nullptr);
    ItemModel model(nullptr);
    QTreeView drives,items;
    tree.setReport(&before);
    model.setReport(&before);
    drives.setModel(&tree);
    items.setModel(&model);
    items.resize(450,180);
    items.show();
    QApplication::processEvents();
    const auto row=model.index(47,0);
    const auto name=row.data();
    const auto oldId=row.internalId();
    items.expand(row);
    items.setCurrentIndex(row);
    items.scrollTo(model.index(45,0),QAbstractItemView::PositionAtTop);
    const auto first=items.indexAt({2,2}).data();
    assert(first.isValid());
    Navigation saved;
    saved.remember(before,&drives,{},&items,{Id(row.internalId())});
    auto missing=saved;
    saved.resolve(after,{});
    tree.setReport(&after);
    model.setReport(&after,std::move(saved.rows),false);
    saved.restore(&drives,&items);
    QApplication::processEvents();
    assert(items.currentIndex().data()==name && items.isExpanded(items.currentIndex()));
    assert(items.currentIndex().internalId()!=oldId && items.indexAt({2,2}).data()==first);
    missing.mount=before.volumes[0];
    ++after.volumes[0].id;
    missing.resolve(after,{});
    assert(missing.volume==-1 && missing.all.selected->id==none && missing.all.top->id==none);
}
