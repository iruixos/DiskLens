// Use the real Settings modal, synthetic storage and a simulated service. No
// desktop authentication, scans of host storage or changes to the user's files.
#include "admin.hpp"
#include "axi.hpp"
#include "header.hpp"
#include "pyramid.hpp"
#include "disk_stack.hpp"
#include "scandial.hpp"
#include "storage_map.hpp"
#include "update_view.hpp"
#include "wayland_repaints.hpp"
#include "window.hpp"
#include <QAccessible>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDBusMessage>
#include <QDBusUnixFileDescriptor>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QTest>
#include <QToolTip>
#include <QTreeWidget>
#include <cassert>
#include <cmath>
#include <semaphore>
#include <unistd.h>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);

namespace {
double luminance(QColor c) {
    auto linear=[](double x){return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);};
    return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
}

double contrast(QColor a,QColor b) {
    const auto x=luminance(a)+.05,y=luminance(b)+.05;
    return std::max(x,y)/std::min(x,y);
}

void checkContrast(Theme id) {
    const auto &c=theme::palette(id);
    double minimum=id==Theme::Contrast?7.:4.5;
    for (auto bg:{c.page,c.panel,c.raised,c.selection})
        for (auto fg:{c.ink,c.secondary,c.muted,c.link,c.drive,c.folder,c.snapshot,c.good,c.warning,c.gold})
            assert(contrast(bg,fg)>=minimum);
    // The exact Axi danger ink is used by the footer status on ground.
    for (auto bg:{c.page,c.panel,c.raised,c.selection})
        if (id!=Theme::Developer || bg!=axi::raised) assert(contrast(bg,c.error)>=minimum);
    for (auto bg:{c.page,c.panel,c.raised}) assert(contrast(bg,c.control)>=3);
    for (auto swatch:c.categories) {
        assert(contrast(swatch,c.panel)>=minimum);
        assert(contrast(swatch,c.selection)>=3);
    }
    // The strongest end of each map gradient is the hardest to read.
    for (auto fill:c.mapTiles) {
        if (id==Theme::Developer) {
            assert(contrast(fill,axi::tileText(fill))>=minimum);
            assert(contrast(c.accent,axi::outline)>=minimum);
            continue;
        }
        if (id==Theme::Skyline) {
            // Names, icons, sizes and percentages share one ink. Include
            // the brightest child band and both parts of the focus outline.
            const auto ink=theme::skyline::tileText(c,fill);
            assert(contrast(fill,ink)>=minimum);
            assert(contrast(theme::mix(fill,c.panel,48./255),ink)>=minimum);
            assert(contrast(c.panel,c.ink)>=minimum);
            continue;
        }
        assert(contrast(fill,c.ink)>=minimum && contrast(fill,c.gold)>=3);
        for (auto role:{c.link,c.folder,c.drive,c.snapshot,c.muted}) {
            assert(contrast(fill,role)>=3);
            assert(contrast(fill,theme::mix(role,c.ink,.44))>=minimum);
        }
    }
    if (id==Theme::Developer) {
        assert(c.accent==c.middle && c.accent==c.end);
        assert(contrast(c.accent,c.raised)>=3);
        return;
    }
    for (int stop=0;stop<=20;++stop) {
        const auto t=stop/20.;
        for (auto fill:{theme::mix(c.accent,c.middle,t),theme::mix(c.middle,c.end,t),
                        theme::mix(c.link,c.drive,t),theme::mix(c.drive,c.folder,t)})
            assert(contrast(fill,c.page)>=minimum);
    }
}

void checkVersionButton() {
    QWidget owner;
    owner.resize(840,680);
    VersionButton button(&owner);
    button.ensurePolished();
    const auto base=button.sizeHint();
    const auto installed=button.text();
    auto pulse=button.findChild<QVariantAnimation*>("updatePulse");
    int clicks=0;
    QObject::connect(&button,&QAbstractButton::clicked,[&clicks]{++clicks;});
    owner.show();
    for (int width:{840,1280,840}) {
        owner.resize(width,680);
        button.setStatus(false,"1.2.0beta4",0);
        const auto size=button.sizeHint();
        assert(size.height()==base.height() && button.minimumSizeHint()==base);
        assert(width==840?size==base:size.width()>base.width());
        button.resize(size);
        for (int percent:{0,1,29,99,100}) {
            button.setStatus(false,"1.2.0beta4",percent);
            const auto action=percent==100?"verifying":"downloading";
            const auto text=QString("DiskLens 1.2.0beta4 %1… (%2%)").arg(action).arg(percent);
            assert(button.text()==text && button.toolTip().contains(text));
            assert(button.accessibleName().contains(text) && button.sizeHint()==size);
            assert(pulse->state()==QAbstractAnimation::Stopped);
            assert(!button.grab().isNull());
        }
        QTest::keyClick(&button,Qt::Key_Return);
        button.setStatus(true);
        assert(button.sizeHint()==base && button.text()==installed && button.toolTip().contains("Update ready"));
        button.setStatus(false,"1.0.0 r2",43);
        assert(button.text().contains("1.0.0 r2 downloading… (43%)"));
        button.setStatus(false);
        assert(button.sizeHint()==base && button.text()==installed && !button.toolTip().contains("%"));
    }
    assert(clicks==3);
    button.setStatus(true);
    theme::apply(Theme::Developer);
    assert(button.toolTip().contains("Update ready") && pulse->state()==QAbstractAnimation::Stopped);
    assert(!button.grab().isNull());
    theme::apply();
}

void checkAxiControls() {
    // A strong action rests on a 3px block. Hover adds 3px of depth
    // without changing the hit target. Pressing it removes the block.
    QImage image(100,40,QImage::Format_RGB32);
    auto paint=[&](bool blocked,bool hover,bool down) {
        image.fill(axi::ground);
        QPainter p(&image);
        return axi::control(p,image.rect(),colors.accent,blocked,hover,down,false);
    };
    const auto rest=paint(true,false,false);
    assert(rest==QRect(2,2,94,34));
    assert(image.pixelColor(97,4)==axi::ground && image.pixelColor(97,10)==axi::outline);
    assert(paint(false,false,false)==rest && image.pixelColor(97,10)==axi::ground);
    assert(paint(true,true,false)==rest.translated(-2,-2) && image.pixelColor(99,10)==axi::outline);
    assert(paint(true,true,true)==rest.translated(1,1) && image.pixelColor(97,10)==axi::ground);
    assert(theme::brand({0,0},{100,0}).style()==Qt::SolidPattern);
    QPushButton scan;
    scan.setObjectName("scan");
    scan.resize(image.size());
    scan.setAttribute(Qt::WA_UnderMouse);
    axi::setReducedMotion(true);
    assert(!axi::lift(scan));
    for (bool down:{false,true}) {
        scan.setDown(down);
        const auto capture=scan.grab().toImage();
        assert(capture.pixelColor(QPoint(10,10)*capture.devicePixelRatio())==colors.accent);
    }
    axi::setReducedMotion(false);
}

void checkVersionGroups() {
    QWidget owner;
    owner.resize(840,680);
    UpdateDialog dialog(&owner);
    auto box=dialog.versions;
    const auto build=[](QString name,bool preview=false,bool latest=false) {
        return UpdateDialog::VersionChoice{name,{{"version",name},{"prerelease",preview},{"latest",latest}}};
    };
    const auto latest=build("1.0.10",false,true),older=build("1.0.9");
    auto beta=build("1.1.0beta1",true);
    const auto numericPreview=build("1.2.0",true);
    beta.publishedAt=QDateTime(QDate(2026,12,18),QTime(23,47)).toUTC().toString(Qt::ISODate);
    // The supervisor can interleave older stable releases with previews.
    dialog.setVersions({latest,numericPreview,beta,older});
    assert(box->count()==6 && box->currentIndex()==1);
    assert(box->itemText(0)=="Stable releases" && box->itemText(3)=="Pre-releases");
    for (int row:{0,3}) {
        assert(box->model()->index(row,0).flags()==Qt::NoItemFlags);
        assert(!box->itemData(row).isValid());
    }
    assert(box->itemData(1).toJsonObject()==latest.offer && box->itemData(2).toJsonObject()==older.offer);
    assert(box->itemData(4).toJsonObject()==numericPreview.offer && box->itemData(5).toJsonObject()==beta.offer);
    assert(box->itemText(1).contains("Latest stable") && box->itemText(4).contains("Pre-release"));
    assert(box->itemText(1).endsWith("Date unavailable") && box->itemText(5).endsWith("18 Dec 2026"));
    assert(box->itemData(5,Qt::ToolTipRole).toString().contains("23:47"));
    assert(box->itemData(5,Qt::AccessibleTextRole).toString().contains("Published 18 Dec 2026"));
    box->setCurrentIndex(2);
    QTest::keyClick(box,Qt::Key_Down);
    assert(box->currentIndex()==4);
    QTest::keyClick(box,Qt::Key_Up);
    assert(box->currentIndex()==2);
    QTest::keyClick(box,Qt::Key_Home);
    assert(box->currentIndex()==1);

    dialog.show();
    box->showPopup();
    auto view=box->view();
    QTest::mouseClick(view->viewport(),Qt::LeftButton,{},view->visualRect(box->model()->index(3,0)).center());
    assert(box->currentIndex()==1);
    if (!view->isVisible()) box->showPopup();
    QTest::keyClick(view,Qt::Key_End);
    QTest::keyClick(view,Qt::Key_Return);
    assert(box->currentData().toJsonObject()==beta.offer);
    box->hidePopup();
    dialog.hide();

    beta.publishedAt="invalid";
    dialog.setVersions({latest,beta});
    assert(box->currentIndex()==3 && box->currentData().toJsonObject()==beta.offer);
    assert(box->currentText().endsWith("Date unavailable"));
    dialog.setVersions({beta});
    assert(box->count()==1 && box->currentIndex()==0 && box->itemText(0).contains("Pre-release"));
    dialog.setVersions({latest,older});
    assert(box->count()==2 && box->currentData().toJsonObject()==latest.offer);
    dialog.setVersions({});
    assert(!box->count() && !box->currentData().isValid());
}

void checkRepaints() {
    // QWidget::grab() forces a new paint and hides the original glitch.
    // Inspect the pending paint itself, including in the offscreen suite.
    struct Surface final : QWidget {
        int paints=0;
        QRegion region;
        void paintEvent(QPaintEvent *event) override {
            ++paints;
            region=event->region();
        }
    } surface;
    surface.resize(144,96);
    QWidget child(&surface);
    child.setGeometry(24,38,73,19);
    surface.show();
    QApplication::processEvents();
    auto flush=[&]{QApplication::sendPostedEvents(&surface,QEvent::UpdateRequest);};
    auto check=[&](qreal scale,const QRect &expected) {
        WaylandRepaints filter(scale);
        surface.installEventFilter(&filter);
        surface.paints=0;
        child.update();
        child.update();
        flush();
        assert(surface.paints==1 && surface.region==QRegion(expected));
        // An already-satisfied request may arrive after a synchronous repaint.
        QApplication::postEvent(&surface,new QEvent(QEvent::UpdateRequest));
        flush();
        const auto settled=surface.paints;
        flush();
        flush();
        assert(surface.paints==settled);
    };
    const auto dpr=surface.devicePixelRatioF();
    check(dpr,child.geometry());
    check(qFuzzyCompare(dpr,1.1)?1.25:1.1,surface.rect());
}

void checkMapTiles(int files) {
    // 128 equal files or 128 pairs. Each produces a 16 x 8 grid of
    // 64-pixel squares with a clear sampling point between the two labels.
    Report report;
    report.volumes={{1,"/","/dev/test","ext4","/"}};
    report.perVolume.resize(1);
    report.perVolume[0].visited=true;
    report.perVolume[0].bytes=report.total.bytes=files*512;
    const auto root=report.add("/",none,0,0,Root|Directory);
    for (int i=0;i<files;++i) report.add(std::to_string(i)+".dat",root,0,512,0);
    Progress progress;
    rankMetadata(report,progress,{});
    StorageMap map;
    auto canvas=map.findChild<QWidget*>("mapCanvas");
    canvas->setFixedSize(1024,512);
    map.setReport(&report,{});
    map.show();
    for (int i=0;i<int(Theme::Count);++i) {
        theme::apply(Theme(i));
        QApplication::processEvents();
        const auto image=canvas->grab().toImage();
        auto sample=[&](int x,int y) {
            const auto scale=image.devicePixelRatio();
            return image.pixelColor(qRound((64*x+32)*scale),qRound((64*y+32)*scale));
        };
        // Catch repeated swatches and near-identical, washed-out tints.
        auto distinct=[](QColor a,QColor b) {
            return qAbs(a.red()-b.red())+qAbs(a.green()-b.green())+qAbs(a.blue()-b.blue())>=24;
        };
        for (int y=0;y<8;++y) for (int x=0;x<16;++x) {
            auto fill=sample(x,y);
            if (x) assert(distinct(fill,sample(x-1,y)));
            if (y) assert(distinct(fill,sample(x,y-1)));
            if (theme::developer()) {
                assert(fill==colors.accent ||
                       std::find(colors.mapTiles.begin(),colors.mapTiles.end(),fill)!=colors.mapTiles.end());
                assert(contrast(fill,fill==colors.accent?axi::outline:axi::tileText(fill))>=4.5);
            }
            if (theme::current()==Theme::Skyline) {
                // The middle stays saturated, including on grouped tiles.
                assert(std::find(colors.mapTiles.begin(),colors.mapTiles.end(),fill)!=colors.mapTiles.end());
                assert(fill.hsvSaturation()>180);
                const double scale=image.devicePixelRatio();
                const QRect title(qRound((64*x+9)*scale),qRound((64*y+8)*scale),
                                  qRound(46*scale),qRound(17*scale));
                double best=1;
                for (int j=title.top();j<=title.bottom();++j)
                    for (int k=title.left();k<=title.right();++k)
                        best=std::max(best,contrast(fill,image.pixelColor(k,j)));
                assert(best>=4.5);
            }
        }
        // A hovered tile replaces the selection highlight. Moving away
        // must restore the original pixels for files and groups alike.
        const QPoint point(352,224);
        QMouseEvent move(QEvent::MouseMove,point,canvas->mapToGlobal(point),
                         Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(canvas,&move);
        const auto hovered=canvas->grab().toImage();
        assert(hovered!=image);
        if (theme::developer()) assert(hovered.pixelColor(point*hovered.devicePixelRatio())==colors.accent);
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(canvas,&leave);
        assert(canvas->grab().toImage()==image);
    }
    theme::apply();
}

void edit(Window &w,const std::function<void(QDialog *,QButtonGroup *)> &action) {
    bool ran=false;
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("settingsDialog");
        assert(dialog && QApplication::activeModalWidget()==dialog);
        auto group=dialog->findChild<QButtonGroup*>("themePicker");
        assert(group && group->exclusive() && group->buttons().size()==int(Theme::Count));
        assert(group->checkedId()==int(theme::current()));
        dialog->findChild<QListWidget*>("settingsSections")->setCurrentRow(1);
        action(dialog,group);
        ran=true;
    });
    w.findChild<QPushButton*>("settings")->click();
    assert(ran && !QApplication::activeModalWidget());
    QApplication::processEvents();
}

void choose(Window &w,Theme id) {
    edit(w,[&](QDialog *dialog,QButtonGroup *group){
        group->button(int(id))->click();
        assert(theme::current()==id);
        dialog->findChild<QPushButton*>("saveSettings")->click();
    });
    assert(theme::current()==id && w.palette().color(QPalette::Window)==colors.page);
    // Reopen to verify the saved choice and clear the transient notice.
    edit(w,[&](QDialog *dialog,QButtonGroup *group){
        assert(group->checkedId()==int(id));
        dialog->reject();
    });
}

void checkSplit(QDialog *dialog,QButtonGroup *group) {
    QApplication::processEvents();
    auto tile=dialog->findChild<QWidget*>("iruixosTile");
    auto dark=group->button(int(Theme::Dark)),light=group->button(int(Theme::Light));
    auto next=group->button(int(Theme::Terminal)),last=group->button(int(Theme::Developer));
    auto skyline=group->button(int(Theme::Skyline)),solar=group->button(int(Theme::Solar));
    assert(tile && dark->parentWidget()==tile && light->parentWidget()==tile);
    assert(tile->y()==next->y() && std::abs(tile->width()-next->width())<=1);
    assert(skyline->x()==tile->x() && skyline->y()>solar->y() && skyline->y()<last->y());
    assert(last->y()==group->button(int(Theme::Graphite))->y());
    // At the same x position the top and bottom must choose different radios.
    const int mid=tile->width()/2;
    auto click=[&](QPoint point,QAbstractButton *target) {
        assert(tile->childAt(point)==target);
        QTest::mouseClick(target,Qt::LeftButton,Qt::NoModifier,target->mapFrom(tile,point));
        QApplication::processEvents();
        assert(group->checkedButton()==target && int(theme::current())==group->id(target));
    };
    click({mid,tile->height()-9},light);
    // Dragging across the seam must cancel, even within overlapping bounds.
    QTest::mousePress(dark,Qt::LeftButton,Qt::NoModifier,dark->mapFrom(tile,QPoint(mid,8)));
    QTest::mouseRelease(dark,Qt::LeftButton,Qt::NoModifier,dark->mapFrom(tile,QPoint(mid,tile->height()-9)));
    assert(group->checkedButton()==light);
    click({mid,8},dark);
    click({tile->width()-12,12},light);
    QTest::keyClick(light,Qt::Key_Down);
    assert(group->checkedButton()==solar);
    QTest::keyClick(solar,Qt::Key_Up);
    assert(group->checkedButton()==dark);
    QTest::keyClick(dark,Qt::Key_Down);
    assert(group->checkedButton()==solar);
    QTest::keyClick(solar,Qt::Key_Down);
    assert(group->checkedButton()==skyline);
    click({12,tile->height()-12},dark);
}

void checkTooltips() {
    QPalette desktop;
    desktop.setColor(QPalette::Window,axi::ground);
    QToolTip::setPalette(desktop);
    QWidget owner;
    owner.show();
    // Keep the tip open across theme changes. On Qt 6.8 a correct ToolTipBase
    // alone did not ensure the corresponding colour was actually painted.
    for (auto id:{Theme::Developer,Theme::Skyline,Theme::Dark}) {
        theme::apply(id);
        QToolTip::showText(owner.mapToGlobal(QPoint(10,10)),colors.name,&owner);
        QWidget *popup=nullptr;
        for (auto widget:QApplication::topLevelWidgets())
            if (widget->windowType()==Qt::ToolTip && widget->isVisible()) popup=widget;
        assert(popup);
        const auto image=popup->grab().toImage();
        const auto fill=image.pixelColor(qRound(4*image.devicePixelRatio()),image.height()/2);
        assert(fill==(id==Theme::Developer?axi::outline:colors.raised));
        assert(popup->palette().color(QPalette::Inactive,QPalette::ToolTipText)==colors.ink);
        assert(contrast(fill,colors.ink)>=4.5);
    }
}

void checkTheme(Window &w,QButtonGroup *group,Theme id) {
    QApplication::processEvents();
    auto button=group->button(int(id));
    const auto &c=theme::palette(id);
    assert(QApplication::desktopFileName()=="disklens" && !QApplication::windowIcon().isNull());
    const auto logo=QApplication::windowIcon().pixmap(96,96).toImage();
    assert(!logo.isNull() && w.windowIcon().pixmap(96,96).toImage()==logo);
    assert(button->window()->windowIcon().pixmap(96,96).toImage()==logo);
    assert(theme::current()==id && button->isChecked() && button->isVisible());
    assert(w.palette().color(QPalette::Window)==c.page);
    assert(w.findChild<QLabel*>("safe")->palette().color(QPalette::WindowText)==c.good);
    assert(w.findChild<QLabel*>("subtle")->palette().color(QPalette::WindowText)==c.muted);
    assert(!qApp->styleSheet().contains('@'));
    if (theme::developer()) {
        assert(!qApp->styleSheet().contains("gradient"));
        assert(c.page==QColor("#15181d") && c.panel==QColor("#222731") && c.raised==QColor("#2b313d"));
        assert(c.line==QColor("#3a4250") && c.ink==QColor("#f4f6f9") && c.control==QColor("#7c8695"));
        assert(c.good==QColor("#2fd38a") && c.warning==QColor("#ff7a2f") && c.error==QColor("#ff5252"));
        assert(c.snapshot==QColor("#4ec3ff"));
        auto panel=w.findChild<QLabel*>("readyTitle")->parentWidget()->grab().toImage();
        auto pixel=[&](int x,int y){return panel.pixelColor(QPoint(x,y)*panel.devicePixelRatio());};
        assert(pixel(1,10)==axi::outline && pixel(6,10)==c.panel);
        const auto right=qRound(panel.width()/panel.devicePixelRatio());
        // A widget grab can leave the transparent gutter uncomposited.
        auto corner=pixel(right-3,2);
        assert((!corner.alpha() || corner==c.page) && pixel(right-3,10)==axi::outline);
    }
    auto info=QAccessible::queryAccessibleInterface(button);
    assert(info && info->role()==QAccessible::RadioButton && info->state().checked);
    assert(info->text(QAccessible::Name)==c.name && info->text(QAccessible::Description).contains("arrow"));
    auto header=w.findChild<QWidget*>("brandHeader");
    assert(header->accessibleName().contains("Admin selected"));
    auto image=header->grab().toImage();
    assert(image.pixelColor(1,image.height()-2)==(id==Theme::Skyline?QColor("#f5b52f"):c.gold));
    if (id==Theme::Skyline) {
        // Catch missing resources in both source builds and portable packages.
        const auto sky=image.pixelColor(image.width()*7/10,image.height()/10);
        assert(sky.blue()>sky.red()+60);
        auto home=w.findChild<QLabel*>("readyTitle")->parentWidget()->grab().toImage();
        const auto roof=home.pixelColor(home.width()/20,home.height()*94/100);
        assert(roof.blue()>roof.red()+8);
    }
    // Check the entire fade edge independently of the title and badge glyphs.
    // Normal, admin and wide fallback fonts all use the same background.
    for (int x:{200,214,374,408}) {
        const QSize size(1896,159);
        QImage frame(size*header->devicePixelRatioF(),QImage::Format_ARGB32_Premultiplied);
        frame.setDevicePixelRatio(header->devicePixelRatioF());
        frame.fill(Qt::transparent);
        QPainter painter(&frame);
        painter.setRenderHint(QPainter::Antialiasing);
        paintHeaderArtwork(painter,size,id,x,x>=374);
        painter.end();
        const auto edge=qRound(x*frame.devicePixelRatio());
        for (int y=1;y<frame.height()-1;++y) {
            auto a=frame.pixelColor(edge-2,y),b=frame.pixelColor(edge+1,y);
            assert(a.alpha()==255 && b.alpha()==255);
            assert(std::abs(a.red()-b.red())<=1 && std::abs(a.green()-b.green())<=1 &&
                   std::abs(a.blue()-b.blue())<=1);
        }
    }
    assert(w.findChild<QPushButton*>("admin")->isChecked());
    assert(w.findChild<QLabel*>("status")->text().contains("Authentication required at start"));
}

void checkHighlights(Window &w,QPushButton *custom) {
    auto header=w.findChild<QWidget*>("brandHeader");
    const auto gold=header->grab().toImage();
    const auto fills=colors.mapTiles;
    const auto dark=theme::palette(Theme::Dark).accent;
    assert(colors.accent==QColor("#ffc53d"));
    QTimer::singleShot(0,custom,[&] {
        auto d=w.findChild<QDialog*>("highlightDialog");
        assert(d && QApplication::activeModalWidget()==d);
        assert(d->width()<=d->parentWidget()->width() && d->height()<=d->parentWidget()->height());
        auto group=d->findChild<QButtonGroup*>("highlightPresets");
        auto input=d->findChild<QLineEdit*>("highlightHex");
        auto accept=d->findChild<QPushButton*>("highlightApply");
        assert(group->checkedId()==0 && group->buttons().size()==12);
        assert(input->text()=="#FFC53D" && accept->isEnabled());
        QTest::keyClick(group->checkedButton(),Qt::Key_Down);
        assert(group->checkedId()==4 && input->text()=="#34D399");
        constexpr unsigned presets[]={0xffc53d,0x3b82f6,0x5eadd5,0xf59e0b,0x34d399,0xf43f5e,
                                      0x8b5cf6,0xef4444,0x94a3b8,0x14b8a6,0xd4a017,0x22d3ee};
        for (int i=0;i<12;++i) {
            auto radio=group->button(i);
            radio->click();
            assert(colors.accent==QColor::fromRgb(presets[i]));
            assert(group->checkedId()==i && input->text()==radio->toolTip());
            assert(colors.mapTiles==fills && theme::palette(Theme::Dark).accent==dark);
            checkContrast(Theme::Developer);
        }
        for (auto invalid:{"","#","1","12345","1234567","#gggggg","red","#00000000"}) {
            input->setText(invalid);
            assert(!accept->isEnabled() && !group->checkedButton());
        }
        for (auto valid:{"#ffc440","#3e81f6","000000","#ffffff","#002200"," dE0CBa ","#6143b7","#7c8695"}) {
            input->setText(valid);
            assert(accept->isEnabled() && !group->checkedButton());
            assert(axi::comparison()!=colors.accent);
            checkContrast(Theme::Developer);
        }
        assert(colors.accent==axi::faint && contrast(axi::comparison(),colors.accent)>=3);
        d->findChild<QPushButton*>("resetHighlight")->click();
        assert(group->checkedId()==0 && colors.accent==QColor("#ffc53d"));
        group->button(1)->click();
        assert(colors.accent.blue()>colors.accent.red() && header->grab().toImage()!=gold);
        checkAxiControls();
        QTest::keyClick(d,Qt::Key_Escape);
    });
    custom->click();
    assert(colors.accent==QColor("#ffc53d") && header->grab().toImage()==gold);
    QTimer::singleShot(0,custom,[&] {
        auto d=w.findChild<QDialog*>("highlightDialog");
        d->findChild<QLineEdit*>("highlightHex")->setText("24b38f");
        d->findChild<QPushButton*>("highlightApply")->click();
    });
    custom->click();
    assert(custom->text().contains("#24B38F") && header->grab().toImage()!=gold);
}

void checkDial(Theme id) {
    ScanDial dial;
    dial.resize(220,220);
    dial.show();
    dial.beginScan(QApplication::windowIcon(),false,true);
    assert(dial.accessibleDescription().startsWith("Static"));
    const auto still=dial.grab().toImage();
    QTest::qWait(50);
    assert(still==dial.grab().toImage());
    dial.beginScan(QApplication::windowIcon(),false,false);
    if (id==Theme::Dark || id==Theme::Light || id==Theme::Skyline) {
        QTest::qWait(70);
        assert(still!=dial.grab().toImage());
    }
    dial.setRunning(false);
    // Render from an explicit time to exercise all themes, the complete
    // turn, and the administrator palette without depending on frame rate.
    auto frame=[](auto paint,double seconds,bool admin=false) {
        QImage image(220,220,QImage::Format_ARGB32_Premultiplied);
        image.fill(colors.page);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(110,110);
        paint(p,seconds,admin);
        p.end();
        return image;
    };
    for (auto choice:{Indicator::Pyramid,Indicator::DiskStack}) {
        const auto paint=choice==Indicator::Pyramid?paintPyramid:paintDiskStack;
        const auto loop=choice==Indicator::Pyramid?15.:12.;
        const auto first=frame(paint,0);
        assert(first==frame(paint,loop) && first!=frame(paint,0,true));
        for (double portion:{.2,.5,.8}) assert(first!=frame(paint,portion*loop));
        dial.setIndicator(choice);
        dial.beginScan(QApplication::windowIcon(),false,true);
        auto reduced=dial.grab().toImage();
        assert(reduced!=still);
        dial.beginScan(QApplication::windowIcon(),true,true);
        assert(reduced!=dial.grab().toImage());
    }
}
}

void testThemes(const Inventory &drives,void (*preview)(QWidget &)) {
    assert(theme::current()==Theme::Dark);
    checkTooltips();
    checkVersionButton();
    checkVersionGroups();
    checkRepaints();
    checkMapTiles(128);
    checkMapTiles(256);
    std::atomic<int> calls=0;
    std::binary_semaphore resume(0);
    int locks=0;
    auto bus=[&](const QDBusMessage &m){
        assert(!m.isInteractiveAuthorizationAllowed());
        if (m.member()=="ListActivatableNames")
            return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{QStringList{admin::service}}));
        assert(m.member()=="Inhibit");
        ++locks;
        QDBusUnixFileDescriptor dummy(STDOUT_FILENO);
        return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{QVariant::fromValue(dummy)}));
    };
    fixtureSubvolumes("Storage/Historical","Storage/Projects");
    auto setup=HelperSetup::local();
    setup.inspect=[] {return HelperSetup::Status{HelperSetup::Current,version};};
    Window w(nullptr,[&]{
        ++calls;
        assert(resume.try_acquire_for(std::chrono::seconds(8)));
        return drives;
    },{},bus,setup);
    w.resize(840,680);
    w.show();
    auto button=[&](const char *name){return w.findChild<QPushButton*>(name);};
    auto adminButton=button("admin");
    assert(QTest::qWaitFor([&]{return adminButton->isVisible();}));
    adminButton->click();
    const auto retainedIcon=button("target")->icon();
    const auto original=retainedIcon.pixmap(30,30).toImage();
    edit(w,[&](QDialog *d,QButtonGroup *group){
        checkSplit(d,group);
        group->checkedButton()->setFocus(Qt::TabFocusReason);
        for (auto id:{Theme::Dark,Theme::Light,Theme::Terminal,Theme::Glacier,
                      Theme::Solar,Theme::Ultraviolet,Theme::Contrast,
                      Theme::Skyline,Theme::Atlas,Theme::Aurora,
                      Theme::Graphite,Theme::SeaGlass,Theme::Developer}) {
            if (id!=Theme::Dark) QTest::keyClick(group->checkedButton(),Qt::Key_Right);
            checkContrast(id);
            checkTheme(w,group,id);
            assert(group->checkedButton()->hasFocus());
            for (auto area:d->findChildren<QScrollArea*>()) if (area->isVisible()) {
                assert(!area->horizontalScrollBar()->maximum());
                assert(!area->verticalScrollBar()->maximum());
            }
            assert((retainedIcon.pixmap(30,30).toImage()==original)==(id==Theme::Dark));
        }
        QTest::keyClick(group->checkedButton(),Qt::Key_Left);
        assert(theme::current()==Theme::SeaGlass);
        QTest::keyClick(group->checkedButton(),Qt::Key_Up);
        assert(theme::current()==Theme::Atlas);
        QTest::keyClick(group->checkedButton(),Qt::Key_Down);
        assert(theme::current()==Theme::SeaGlass);
        QTest::keyClick(group->checkedButton(),Qt::Key_Home);
        assert(theme::current()==Theme::Dark);
        QTest::keyClick(group->checkedButton(),Qt::Key_End);
        assert(theme::current()==Theme::Developer);
        QTest::keyClick(group->checkedButton(),Qt::Key_Tab);
        auto custom=d->findChild<QPushButton*>("customizeHighlight");
        assert(custom->isVisible() && custom->hasFocus());
        checkHighlights(w,custom);
        // The offscreen plugin has no window manager to reactivate the parent.
        assert(QApplication::activeModalWidget()==d && d->focusWidget()==custom);
        if (QApplication::platformName()=="offscreen") d->activateWindow();
        assert(QTest::qWaitFor([&]{return custom->hasFocus();}));
        group->button(int(Theme::Dark))->click();
        assert(!custom->isVisible());
        group->button(int(Theme::Developer))->click();
        assert(custom->isVisible() && custom->text().contains("#24B38F"));
        d->findChild<QListWidget*>("settingsSections")->setCurrentRow(0);
        auto style=d->findChild<QComboBox*>("progressStyle");
        auto preview=d->findChild<QWidget*>("indicatorPreview");
        style->setFocus(Qt::TabFocusReason);
        assert(style->hasFocus() && style->currentText()=="Circular" && preview->isVisible());
        style->setCurrentIndex(int(Indicator::Pyramid));
        assert(preview->accessibleName()=="Pyramid (experimental) preview");
        style->setCurrentIndex(int(Indicator::DiskStack));
        assert(preview->accessibleName()=="Disk Stack (experimental) preview");
        auto pose=preview->grab().toImage();
        QTest::qWait(90);
        assert(pose!=preview->grab().toImage());
        d->findChild<QCheckBox*>("reducedMotion")->click();
        pose=preview->grab().toImage();
        QTest::qWait(80);
        assert(pose==preview->grab().toImage());
        group->button(int(Theme::Solar))->click();
        assert(pose!=preview->grab().toImage());
        style->setCurrentIndex(int(Indicator::Classic));
        assert(!preview->isVisible());
        QTest::keyClick(d,Qt::Key_Escape);
    });
    assert(theme::current()==Theme::Dark && retainedIcon.pixmap(30,30).toImage()==original);
    choose(w,Theme::Contrast);
    edit(w,[&](QDialog *d,QButtonGroup *group){
        d->resize(670,395);
        auto pages=d->findChild<QListWidget*>("settingsSections");
        pages->setCurrentRow(0);
        auto style=d->findChild<QComboBox*>("progressStyle");
        style->setCurrentIndex(int(Indicator::DiskStack));
        QApplication::processEvents();
        QStyleOptionComboBox option;
        option.initFrom(style);
        const auto field=style->style()->subControlRect(QStyle::CC_ComboBox,&option,QStyle::SC_ComboBoxEditField,style);
        for (int i=0;i<style->count();++i)
            assert(style->fontMetrics().horizontalAdvance(style->itemText(i))<=field.width());
        for (auto area:d->findChildren<QScrollArea*>()) if (area->isVisible())
            assert(!area->horizontalScrollBar()->maximum());
        pages->setCurrentRow(1);
        checkSplit(d,group);
        group->button(int(Theme::Skyline))->click();
        d->findChild<QPushButton*>("restoreDefaults")->click();
        checkTheme(w,group,Theme::Dark);
        for (auto area:d->findChildren<QScrollArea*>()) if (area->isVisible()) {
            assert(!area->horizontalScrollBar()->maximum());
            assert(area->verticalScrollBar()->maximum()>0);
        }
        d->findChild<QPushButton*>("cancelSettings")->click();
    });
    assert(theme::current()==Theme::Contrast);
    edit(w,[&](QDialog *d,QButtonGroup *group){
        group->button(int(Theme::Solar))->click();
        d->close();
    });
    assert(!calls && !locks && theme::current()==Theme::Contrast && w.size()==QSize(840,680));
    preview(w);
    adminButton->click();
    // A real scan of the fixture is the only action allowed to touch the
    // provider or the lock API. Exercise live changes with populated views.
    w.resize(1260,820);
    edit(w,[&](QDialog *d,QButtonGroup *group){
        group->button(int(Theme::Ultraviolet))->click();
        d->findChild<QComboBox*>("progressStyle")->setCurrentIndex(1);
        d->findChild<QPushButton*>("saveSettings")->click();
    });
    assert(!calls && !locks);
    button("scan")->click();
    auto dial=w.findChild<QWidget*>("scanDial");
    assert(QTest::qWaitFor([&]{return calls==1 && dial->isVisible();}));
    assert(button("settings")->menu());
    QTest::qWait(120);
    QLabel *power=nullptr;
    for (auto label:w.findChildren<QLabel*>("subtle"))
        if (label->text().contains("locks held")) power=label;
    assert(power && power->palette().color(QPalette::WindowText)==colors.good);
    preview(w);
    resume.release();
    assert(QTest::qWaitFor([&]{return button("details")->isEnabled();}));
    assert(calls==1 && locks==2);
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto types=w.findChild<QTreeWidget*>("typeTable");
    auto mounts=w.findChild<QTreeWidget*>("driveMounts");
    auto search=w.findChild<QLineEdit*>("search");
    auto tree=w.findChild<QTreeView*>("tree");
    auto map=w.findChild<QListView*>("mapList");
    const auto summary=w.findChild<QWidget*>("summary")->accessibleName();
    auto card=w.findChild<QAbstractButton*>("driveCard0");
    card->click();
    assert(card->isChecked() && mounts->topLevelItemCount());
    auto row=mounts->topLevelItem(0);
    mounts->setCurrentItem(row);
    choose(w,Theme::Terminal);
    assert(card->isChecked() && row==mounts->currentItem() && row->foreground(0).color()==colors.drive);
    card->click();
    preview(w);
    tabs->setCurrentIndex(1);
    auto root=tree->model()->index(0,0);
    tree->expand(root);
    tree->setCurrentIndex(root);
    choose(w,Theme::Light);
    assert(tree->isExpanded(root) && tree->currentIndex()==root && tabs->currentIndex()==1);
    preview(w);
    tabs->setCurrentIndex(2);
    search->setText("Aurora");
    auto items=w.findChild<QTreeView*>("items");
    assert(QTest::qWaitFor([&]{return items->model()->rowCount()==1;}));
    const QPersistentModelIndex match=items->model()->index(0,0);
    items->setCurrentIndex(match);
    choose(w,Theme::Dark);
    assert(search->text()=="Aurora" && match.isValid() && items->currentIndex()==match);
    tabs->setCurrentIndex(3);
    assert(map->model()->rowCount()>1);
    map->setCurrentIndex(map->model()->index(1,0));
    const QPersistentModelIndex selected=map->currentIndex();
    choose(w,Theme::Solar);
    assert(selected.isValid() && map->currentIndex()==selected && tabs->currentIndex()==3);
    assert(w.findChild<QLabel*>("mapBreadcrumbs")->text().contains(colors.link.name()));
    preview(w);
    tabs->setCurrentIndex(4);
    assert(types->topLevelItemCount()>2);
    auto first=types->topLevelItem(0);
    auto second=types->topLevelItem(1);
    types->setCurrentItem(second);
    const auto video=unsigned(FileType::Video);
    assert(first->text(0)=="Video" && first->data(3,Qt::UserRole+1).value<QColor>()==colors.categories[video]);
    edit(w,[&](QDialog *d,QButtonGroup *group){
        group->button(int(Theme::Glacier))->click();
        assert(first->data(3,Qt::UserRole+1).value<QColor>()==colors.categories[video]);
        assert(types->currentItem()==second);
        d->reject();
    });
    assert(theme::current()==Theme::Solar && first->data(3,Qt::UserRole+1).value<QColor>()==colors.categories[video]);
    choose(w,Theme::Glacier);
    assert(types->currentItem()==second && tabs->currentIndex()==4);
    preview(w);
    tabs->setCurrentIndex(5);
    assert(button("compareAgain")->isVisible());
    for (int i=0;i<int(Theme::Count);++i) {
        choose(w,Theme(i));
        checkDial(Theme(i));
        assert(w.findChild<QWidget*>("summary")->accessibleName()==summary);
        assert(button("compareAgain")->isEnabled() && tabs->currentIndex()==5);
    }
    assert(calls==1 && locks==2 && !adminButton->isChecked());
    w.close();
    theme::apply();
}
