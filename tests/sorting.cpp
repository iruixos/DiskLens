#include "change_view.hpp"
#include "column_table.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTabBar>
#include <QTest>
#include <cassert>

using namespace lens;

namespace {
void click(QTreeView *table,int column) {
    auto h=table->header();
    const int x=h->sectionViewportPosition(column)+h->sectionSize(column)/2;
    assert(x>0 && x<h->viewport()->width());
    QTest::mouseClick(h->viewport(),Qt::LeftButton,{},QPoint(x,h->height()/2));
    QApplication::processEvents();
}

Report fixture(bool after) {
    Report r;
    r.volumes={{12,"/video10","/dev/z2","ext4","/",false,false,"ext4","z2"},
               {15,"/media2","/dev/a3","btrfs","/",false,false,"Btrfs","a3"}};
    r.perVolume.resize(2);
    for (Id m=0;m<2;++m) {
        auto &volume=r.perVolume[m];
        volume.visited=true;
        auto root=r.add(r.volumes[m].path,none,m,0,Directory|Root,0,0);
        auto dir=r.add(m?"album2":"album10",root,m,0,Directory,0,0);
        auto file=[&](std::string name,uint64_t bytes,uint64_t length) {
            r.add(name,dir,m,bytes,0,0,length);
            volume.bytes+=bytes;
            ++volume.files;
        };
        if (!m) {
            file("clip10",after?1024:1,after?4:8000);
            file("Clip2",after?0:900,after?0:unknownSize-10000);
            if (after) file("new",8,8);
            else file("old",100,100);
            file("unchanged",3,3);
        } else file("abc",after?5:1,after?100:0);
        r.total.files+=volume.files;
        ++r.total.dirs;
        ++volume.dirs;
    }
    Progress p;
    rankMetadata(r,p,{});
    return r;
}

void hierarchy(const Report &r) {
    TreeModel tree(nullptr);
    ItemModel items(nullptr);
    QAbstractItemModelTester t(&tree,QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester i(&items,QAbstractItemModelTester::FailureReportingMode::Fatal);
    tree.setReport(&r);
    items.setReport(&r);
    const QPersistentModelIndex mount=tree.index(0,0);
    const QPersistentModelIndex album=tree.index(0,0,mount);
    const QPersistentModelIndex clip=tree.index(0,0,album);
    assert(clip.data()=="clip10");
    tree.sortBy(TreeModel::Name);
    assert(mount.row()==1 && tree.index(0,0).data()=="/media2");
    assert(clip.row()==1 && tree.index(0,0,album).data()=="Clip2");
    tree.sortBy(TreeModel::Drive);
    assert(mount.row()==1);
    tree.sortBy(TreeModel::Type);
    assert(mount.row()==1);
    tree.sortBy(TreeModel::Size);
    assert(!tree.isAscending() && mount.row()==0);
    tree.sortBy(TreeModel::Share);
    assert(clip.row()==0);
    tree.sortBy(TreeModel::Share);
    assert(clip.row()==3 && clip.parent()==album && album.parent()==mount);
    assert(tree.forNode(clip.internalId())==clip);
    items.filter({},ItemModel::Files,-1);
    QItemSelectionModel selection(&items);
    const auto top=items.index(0,0);
    selection.select(QItemSelection(top,items.index(1,ItemModel::Columns-1)),QItemSelectionModel::Select);
    const auto before=items.selectedTotals(selection.selection());
    assert(before.files==2 && before.allocated==1032);
    for (int column:{ItemModel::Name,ItemModel::Drive,ItemModel::Location,ItemModel::Type,ItemModel::Apparent,ItemModel::Size}) {
        for (int pass=0;pass<2;++pass) {
            items.sortBy(column);
            const auto after=items.selectedTotals(selection.selection());
            assert(after.files==before.files && after.allocated==before.allocated && after.apparent==before.apparent);
            for (int row=0;row<items.rowCount();++row) {
                const auto index=items.index(row,0);
                assert(items.forNode(index.internalId())==index && !index.parent().isValid());
            }
            if ((column==ItemModel::Drive || column==ItemModel::Location) && !pass)
                assert(items.index(0,0).data()=="abc");
        }
    }
    items.sortBy(ItemModel::Name);
    items.filter("clip",ItemModel::All,-1);
    assert(items.sortColumn()==ItemModel::Name && items.index(0,0).data()=="Clip2");
    items.filter({},ItemModel::Directories,-1);
    assert(items.index(0,0).data()=="album2");
}

void changes(const Report &r) {
    auto before=fixture(false);
    Progress progress;
    Comparison comparison;
    comparison.capture(before,{},progress,{});
    comparison.compare(r,{},progress,{});
    assert(comparison.state==Comparison::Ready);
    ChangeView view;
    view.resize(1100,600);
    view.show();
    ChangeSelection state;
    state.chosen=state.files=true;
    view.setReport(&r,&comparison,state);
    auto table=view.findChild<QTreeView*>("changeTable");
    auto model=table->model();
    auto path=view.findChild<QLabel*>("changePath");
    auto reveal=view.findChild<QPushButton*>("changeTree");
    QAbstractItemModelTester check(model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    QApplication::processEvents();
    assert(model->rowCount()==5);
    auto name=[&](int row){return model->index(row,0).data().toString();};
    const QPersistentModelIndex gone=model->index(2,0);
    assert(gone.data()=="old");
    table->setCurrentIndex(gone);
    for (int col=0;col<7;++col) {
        for (int n=0;n<2;++n) {
            click(table,col);
            const bool asc=(col<2 || col==6)!=bool(n);
            assert(model->headerData(col,Qt::Horizontal).toString().endsWith(asc?" ↑":" ↓"));
            assert(table->currentIndex()==gone && path->accessibleName()=="/video10/album10/old" && !reveal->isEnabled());
            if (col==0) assert(name(1)==(asc?"Clip2":"new") && name(2)=="clip10");
            if (col==1) assert(name(asc?0:4)=="abc");
            if (col==2) assert(name(4)=="new" && name(0)==(asc?"clip10":"Clip2"));
            if (col==3) assert(name(4)=="old" && name(0)==(asc?"Clip2":"clip10"));
            if (col==4) assert(name(0)==(asc?"abc":"clip10") && name(asc?3:1)=="Clip2");
            if (col==5) assert(name(0)==(asc?"Clip2":"clip10") && name(4)==(asc?"clip10":"Clip2"));
            if (col==6) assert(name(0)==(asc?"old":"Clip2"));
            for (int j=0;j<5;++j) {
                double ratio=model->index(j,4).data(Qt::UserRole+1).toDouble();
                assert(std::abs(ratio)<=1 && (name(j)!="clip10" || ratio==1));
            }
        }
    }
    click(table,5);
    view.findChild<QComboBox*>("changeMetric")->setCurrentIndex(1);
    assert(name(0)=="abc" && name(4)=="Clip2");
    view.findChild<QTabBar*>("changeFilter")->setCurrentIndex(Comparison::Gone);
    assert(model->rowCount()==1 && name(0)=="old" && !reveal->isEnabled());
    view.findChild<QTabBar*>("changeFilter")->setCurrentIndex(Comparison::Changes);
    assert(name(4)=="Clip2");
    Id shown=none;
    view.showInTree=[&](Id id){shown=id;};
    table->setCurrentIndex(model->index(0,0));
    click(table,0);
    reveal->click();
    assert(shown!=none && r.path(shown)=="/media2/album2/abc");
    auto saved=view.selection();
    view.setReport(&r,&comparison,saved);
    assert(name(0)=="abc" && name(1)=="Clip2" && name(2)=="clip10");
    click(table,0);
    assert(table->currentIndex().row()==0 && name(0)=="old" && !reveal->isEnabled());
    table->setCurrentIndex(model->index(1,0));
    const auto selected=path->accessibleName();
    view.setFormat({true});
    assert(path->accessibleName()==selected);
}

void smallTables() {
    ColumnTable table(1);
    table.resize(540,245);
    table.setHeaderLabels({"Title","Usage"});
    table.show();
    auto missing=new ColumnItem(&table,{"Folder 11","—"});
    auto small=new ColumnItem(&table,{"Folder 2","900 MiB"});
    auto large=new ColumnItem(&table,{"folder 10","2 GiB"});
    missing->measurement(1,unknownSize);
    small->measurement(1,900);
    large->measurement(1,2048);
    table.setCurrentItem(small);
    QApplication::processEvents();
    click(&table,0);
    assert(table.topLevelItem(0)==small && table.topLevelItem(1)==large);
    click(&table,0);
    assert(table.topLevelItem(0)==missing);
    click(&table,1);
    assert(table.topLevelItem(0)==large && table.topLevelItem(2)==missing);
    click(&table,1);
    assert(table.topLevelItem(0)==small && table.topLevelItem(2)==missing && table.currentItem()==small);
}
}

void testSorting() {
    assert(compareNames("a20","A3")>0 && compareNames("5","0005")==0);
    assert(compareNames("Épisode 2","épisode 10")<0);
    assert(compareNames("9","123456789012345678901234567890")<0);
    // Distinct IDs can share a displayed label or differ only in case
    // and leading zeros. Both directions must preserve source order on ties.
    const std::array<std::string,7> labels={"a10","a2","É1","A02","é01","a2","a100"};
    auto key=[&](Id pos){return (pos*5)%labels.size();};
    auto text=[&](Id pos){return labels[key(pos)];};
    for (bool ascending:{false,true}) {
        ColumnOrder order{0,ascending};
        const Id count=10007;
        const auto grouped=orderLabels(count,order,{},key,text);
        std::vector<Id> expected(count);
        std::iota(expected.begin(),expected.end(),0u);
        std::stable_sort(expected.begin(),expected.end(),[&](Id a,Id b) {
            return order.compare(compareNames(text(a),text(b)),0)<0;
        });
        for (Id i=0;i<count;++i) {
            assert(grouped.source(i)==expected[i]);
            assert(grouped.view(expected[i])==i);
        }
    }
    auto scan=fixture(true);
    hierarchy(scan);
    changes(scan);
    smallTables();
}
