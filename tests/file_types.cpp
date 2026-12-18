#include "type_view.hpp"
#include "window.hpp"
#include <QAbstractItemModelTester>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusMessage>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTest>
#include <QTreeWidget>
#include <cassert>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);

namespace {
void extensions() {
    using enum FileType;
    for (auto name:{"","README","x",".","..",".MP4",".pkg","trailing.","camera.jpeg.tmp",
                    "mixed.bin","backup.dat","unknown.ts","package.tar.zst.sig","movie.mkv ","a.no_such_type"})
        assert(classify(name)==Unclassified);
    assert(classify(".hidden.Season.02.mKv")==Video);
    assert(classify(std::string(180,'X')+".SAFETENSORS")==Models);
    assert(classify("\xff.gguf")==Models);
    assert(classify("Mapping.vpk")==Games);
    assert(classify("cloud.QCOW2")==Machines);
    assert(classify("Game.exe.zip")==Archives);
    assert(classify("Photos.TAR.ZST")==Archives);
    assert(classify("image.img.Xz")==DiskImages);
    assert(classify("archive.pkg.Tar.ZST")==Packages);
    assert(classify("program.AppImage")==Packages);
    assert(classify("source.cpp")==Code);
    assert(classify("music.OGG")==Audio);
    assert(classify(".photo.PNG")==Pictures);
    assert(classify("letter.odt")==Documents);
}

void checkTotals(const Report &r) {
    uint64_t files=0,bytes=0;
    for (bool history:{false,true}) {
        uint64_t scopeBytes=0;
        for (unsigned i=0;i<typeCount;++i) {
            const auto &t=r.fileTypes.scopes[history][i];
            files+=t.files;
            scopeBytes+=t.bytes;
            const auto rows=ItemModel::collect(r,{}, {ItemModel::Files,{FileType(i),history}},-1);
            assert(rows.roots.size()==(r.condensed()?r.indexedFiles[history][i]:t.files));
            uint64_t subtotal=0;
            for (Id id:rows.roots) {
                const auto &e=r.items[id];
                assert(!e.has(Directory) && !e.has(Duplicate) && e.has(InSnapshot)==history);
                assert(classify(r.name(id))==FileType(i));
                subtotal+=e.bytes;
            }
            assert(r.condensed()?subtotal<=t.bytes:subtotal==t.bytes);
        }
        assert(scopeBytes<=(history?r.total.bytes-r.liveBytes():r.liveBytes()));
        bytes+=scopeBytes;
    }
    assert(files+r.links==r.total.files && bytes<=r.total.bytes);
}

void collection(Inventory drives) {
    fixtureSubvolumes("Type index/History","Type index/0");
    drives.volumes[0].path="Type index";
    Progress full,small;
    full.includeSnapshots=small.includeSnapshots=true;
    small.budget=8192;
    auto all=scan(drives,false,full,{});
    auto limited=scan(drives,false,small,{});
    assert(!all.condensed() && limited.condensed());
    assert(!limited.fileTypes.indexedOnly && all.fileTypes.scopes==limited.fileTypes.scopes);
    auto &live=all.fileTypes.scopes[0];
    assert(live[unsigned(FileType::Archives)].files==260 && live[unsigned(FileType::Video)].files==260);
    assert(live[unsigned(FileType::Models)].files==1 && live[unsigned(FileType::Models)].bytes==0);
    assert(all.fileTypes.scopes[1][unsigned(FileType::Code)].files==260);
    checkTotals(all);
    checkTotals(limited);
    TypeView view;
    view.resize(800,330);
    view.show();
    auto table=view.findChild<QTreeWidget*>("typeTable");
    auto details=view.findChild<QLabel*>("typeDetails");
    auto total=view.findChild<QLabel*>("typeTotal");
    auto note=view.findChild<QLabel*>("typeNote");
    auto button=view.findChild<QPushButton*>("showTypeFiles");
    auto scope=view.findChild<QTabBar*>("typeScope");
    view.setReport(&limited,{});
    assert(table->topLevelItemCount()==3 && table->topLevelItem(0)->text(1)=="260");
    assert(note->text().contains("omitted") && !total->text().contains("Indexed only"));
    assert(details->text().contains("indexed") && button->isEnabled());
    view.setFormat({true,2});
    assert(table->currentItem()->text(2).contains("MB"));
    scope->setCurrentIndex(1);
    assert(table->topLevelItemCount()==1 && table->currentItem()->text(0)=="Source code");
    assert(table->currentItem()->text(3)=="100%" && note->text().contains("share blocks"));
    limited.discardIndex();
    view.setReport(&limited,{});
    assert(limited.totalsOnly() && table->topLevelItemCount()==3 && !button->isEnabled());
    assert(note->text().contains("stopped") && total->text().contains("Partial"));
    assert(limited.fileTypes.scopes==all.fileTypes.scopes);
    limited.fileTypes={.indexedOnly=true};
    view.setReport(&limited,{});
    assert(!table->topLevelItemCount() && !view.selection().active() && !button->isEnabled());
    assert(note->text().contains("admin helper") && total->text().contains("Indexed only"));
    Report empty;
    view.setReport(&empty,{});
    assert(!scope->isTabEnabled(1) && !table->topLevelItemCount());
    empty.fileTypes.add("blank.pdf",0,false);
    empty.fileTypes.add("blank.dat",0,false);
    view.setReport(&empty,{});
    assert(table->topLevelItemCount()==2 && table->currentItem()->text(3)=="—");
    assert(!view.grab().isNull());
    empty.fileTypes.add("tiny.flac",512,false);
    empty.fileTypes.add("large.ova",1ULL<<40,false);
    view.setReport(&empty,{});
    assert(table->topLevelItem(0)->text(3)==">99.9%" && table->topLevelItem(1)->text(3)=="<0.1%");
    view.setReport(nullptr,{});
    assert(!table->topLevelItemCount() && details->text().isEmpty() && total->text().isEmpty());
    assert(!button->isEnabled() && view.findChild<QWidget*>("typeRing")->accessibleName().isEmpty());
}

template<class Predicate> void waitFor(Predicate done) {
    QElapsedTimer timer;timer.start();
    while (!done()) {QTest::qWait(5);assert(timer.elapsed()<6000);}
    QApplication::processEvents();
}
}

void checkFileTypes(const Inventory &drives,void (*preview)(QWidget &)) {
    extensions();
    collection(drives);
    fixtureSubvolumes("Types/History","Types/Studio");
    auto inventory=drives;
    inventory.volumes[0].path="Types";
    Progress full;
    full.includeSnapshots=true;
    auto r=scan(inventory,false,full,{});
    checkTotals(r);
    assert(r.links==1 && r.special==1 && r.total.files==18);
    const auto &live=r.fileTypes.scopes[0];
    assert(live[unsigned(FileType::Video)].files==2 && live[unsigned(FileType::Unclassified)].files==2);
    assert(r.fileTypes.scopes[1][unsigned(FileType::Video)].files==1);
    std::atomic<unsigned> scans=0;
    auto send=[](QWidget *,const QDBusMessage &,std::function<void()>){assert(false);};
    Window w(nullptr,[&]{++scans;return inventory;},send);
    w.resize(1120,820);
    w.show();
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto table=w.findChild<QTreeWidget*>("typeTable");
    auto ring=w.findChild<QWidget*>("typeRing");
    auto total=w.findChild<QLabel*>("typeTotal");
    auto details=w.findChild<QLabel*>("typeDetails");
    auto scope=w.findChild<QTabBar*>("typeScope");
    auto button=w.findChild<QPushButton*>("showTypeFiles");
    auto scan=w.findChild<QPushButton*>("scan");
    auto done=w.findChild<QPushButton*>("details");
    auto items=w.findChild<QTreeView*>("items");
    auto kind=w.findChild<QComboBox*>("kind");
    auto search=w.findChild<QLineEdit*>("search");
    auto model=items->model();
    QAbstractItemModelTester tester(model,QAbstractItemModelTester::FailureReportingMode::Fatal);
    auto run=[&] {scan->click();waitFor([&]{return done->isEnabled();});};
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("settingsDialog");
        auto choice=dialog->findChild<QComboBox*>("landingTab");
        assert(choice->itemText(4)=="File types");
        choice->setCurrentIndex(4);
        dialog->findChild<QPushButton*>("saveSettings")->click();
    });
    w.findChild<QPushButton*>("settings")->click();
    w.findChild<QCheckBox*>("snapshots")->click();
    assert(!scans && !button->isEnabled());
    run();
    assert(tabs->currentIndex()==4 && scope->isTabEnabled(1) && !scope->currentIndex());
    assert(ring->isVisible() && table->isVisible() && table->topLevelItemCount()==9);
    assert(table->currentItem()->text(0)=="Video" && total->text().contains("13 files"));
    assert(table->currentItem()->text(1)=="2" && table->currentItem()->text(2)==amount(live[0].bytes));
    assert(table->currentItem()->data(2,Qt::AccessibleTextRole).toString().contains("bytes"));
    preview(w);
    table->setFocus();
    QTest::keyClick(table,Qt::Key_Down);
    assert(table->currentItem()->text(0)=="Games" && details->text().startsWith("Games"));
    auto point=ring->rect().center()+QPoint(ring->height()/5,-ring->height()/3);
    QTest::mouseMove(ring,point);
    assert(details->text().startsWith("Games"));
    QTest::mouseClick(ring,Qt::LeftButton,{},point);
    assert(table->currentItem()->text(0)=="Video" && details->text().startsWith("Video"));
    QTest::keyClick(table,Qt::Key_Return);
    assert(tabs->currentIndex()==2 && kind->currentText()=="Video · Live" && model->rowCount()==2);
    for (int i=0;i<2;++i) assert(!model->hasChildren(model->index(i,0)));
    preview(w);
    search->setText("walk");
    waitFor([&]{return model->rowCount()==1;});
    assert(model->index(0,0).data().toString()=="Walk.mp4");
    tabs->setCurrentIndex(4);
    scope->setCurrentIndex(1);
    assert(total->text().contains("4 files") && total->text().contains("referenced"));
    assert(table->topLevelItemCount()==4 && table->headerItem()->text(2)=="Referenced");
    assert(table->currentItem()->text(0)=="Video");
    preview(w);
    button->click();
    assert(kind->currentText()=="Video · Snapshots" && search->text().isEmpty());
    assert(model->rowCount()==1 && model->index(0,0).data().toString()=="Original.MKV" && scans==1);
    tabs->setCurrentIndex(4);
    QTest::keyClick(table,Qt::Key_End);
    assert(details->text().startsWith("Virtual machines"));
    run();
    assert(tabs->currentIndex()==4 && scope->currentIndex()==1 && details->text().startsWith("Virtual machines"));
    assert(kind->currentText()=="Video · Snapshots" && model->rowCount()==1);
    scope->setCurrentIndex(0);
    assert(details->text().startsWith("Video"));
    // Check both sides of the toolbar transitions with the system font.
    for (int width:{1340,1280,1240,1239,1180,1160,1140,1120,1100,1099,1080,1000,980,920,919,900,840}) {
        w.resize(width,680);
        QApplication::processEvents();
        assert(w.size()==QSize(width,680));
        for (int i=0;i<tabs->count();++i) {
            assert(tabs->rect().contains(tabs->tabRect(i)));
            assert(!tabs->accessibleTabName(i).isEmpty());
        }
        assert(table->horizontalScrollBar()->maximum()==0);
    }
    QTest::keyClick(table,Qt::Key_End);
    assert(table->currentItem()->text(0)=="Documents" && table->verticalScrollBar()->value()>0);
    preview(w);
    scope->setCurrentIndex(1);
    QTest::keyClick(table,Qt::Key_End);
    button->click();
    QApplication::processEvents();
    assert(w.size()==QSize(840,680) && model->rowCount()==1 && kind->currentText()=="Virtual machines · Snapshots");
    assert(kind->width()>=kind->fontMetrics().horizontalAdvance(kind->currentText())+55);
    assert(search->width()>185 && !w.findChild<QPushButton*>("collapseItems")->isVisible());
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("filterDialog");
        assert(dialog && dialog->width()<w.width() && dialog->height()<w.height());
        assert(dialog->findChild<QComboBox*>("filterKind")->currentText()==kind->currentText());
        assert(!dialog->findChild<QComboBox*>("itemSource")->isEnabled());
        dialog->findChild<QComboBox*>("hiddenItems")->setCurrentIndex(AdvancedFilters::Exclude);
        dialog->findChild<QPushButton*>("applyFilters")->click();
    });
    w.findChild<QPushButton*>("filters")->click();
    QApplication::processEvents();
    assert(kind->currentText()=="Virtual machines · Snapshots" && w.size()==QSize(840,680));
    assert(search->width()>185 && w.findChild<QPushButton*>("clearFilters")->isVisible());
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("filterDialog");
        dialog->findChild<QComboBox*>("hiddenItems")->setCurrentIndex(AdvancedFilters::Include);
        dialog->findChild<QPushButton*>("applyFilters")->click();
    });
    w.findChild<QPushButton*>("filters")->click();
    kind->setCurrentIndex(ItemModel::All);
    assert(model->rowCount()>1 && kind->count()==3 && w.findChild<QPushButton*>("collapseItems")->isVisible());
    tabs->setCurrentIndex(4);
    w.findChild<QCheckBox*>("snapshots")->click();
    run();
    assert(!scope->isTabEnabled(1) && scope->currentIndex()==0 && kind->count()==3 && scans==3);
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
}
