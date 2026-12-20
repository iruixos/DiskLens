#include "window.hpp"
#include "axi.hpp"
#include "background.hpp"
#include "wayland_repaints.hpp"
#include "updates.hpp"
#include "scandial.hpp"
#include "activity.hpp"
#include "logout.hpp"
#include "settings.hpp"
#include "profile.hpp"
#include "navigation.hpp"
#include "storage_map.hpp"
#include "type_view.hpp"
#include "change_view.hpp"
#include "dashboard.hpp"
#include "admin.hpp"
#include <QActionGroup>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QMessageBox>
#include "theme.hpp"
#include "header.hpp"
#include "brandcredit.hpp"
#include "desktop.hpp"
#include <QApplication>
#include <QAccessible>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSessionManager>
#include <QSet>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QThreadPool>
#include <QToolTip>
#include <QKeyEvent>
#include <QTreeView>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWindow>

namespace lens {
static constexpr int bodyMargin=24;
// A hidden page's minimum height must not make Home scroll. On a short
// display allow just the active page to scroll, keeping the footer in reach.
class PageStack final : public QStackedWidget {
public:
    QSize minimumSizeHint() const override {
        return currentWidget()?currentWidget()->minimumSizeHint():QSize();
    }
};
// One owner per scan. Destroying it closes both lock descriptors and
// disconnects pending replies, including when a scan ends during acquisition.
class ScanInhibitors final : public QObject {
    QDBusUnixFileDescriptor sleep, shutdown;
    std::unique_ptr<QObject> logout;
    QLabel *status;
    bool wantSleep,wantShutdown;
    bool plasmaWayland=false, registered=false;
    int pending;

    void updateStatus() {
        if (pending) return;
        auto state=[](bool requested,bool held) {
            return !requested?"off":held?"held":"unavailable";
        };
        QString locks;
        if (wantSleep==wantShutdown && sleep.isValid()==shutdown.isValid())
            locks=QString("Sleep and shutdown locks ")+state(wantSleep,sleep.isValid());
        else locks=QString("Sleep lock %1 · Shutdown lock %2")
                   .arg(state(wantSleep,sleep.isValid()),state(wantShutdown,shutdown.isValid()));
        if (plasmaWayland)
            locks+=registered?" · Plasma logout guard active":" · Plasma logout guard unavailable";
        const bool ready=sleep.isValid() && shutdown.isValid() && (!plasmaWayland || registered);
        theme::tone(status,ready?"good":"warning");
        status->setText(locks);
    }
public:
    ScanInhibitors(const SystemCall &request,QLabel *label,const Settings &choices,std::function<void()> cancelled)
        :status(label),wantSleep(choices.protectSleep),wantShutdown(choices.protectShutdown),
         pending(int(wantSleep)+int(wantShutdown)) {
        theme::tone(status,{});
        if (!pending) {updateStatus();return;}
        status->setText(pending==2?"Requesting sleep and shutdown protection…":
                        wantSleep?"Requesting sleep protection…":"Requesting shutdown protection…");
        plasmaWayland=wantShutdown && QGuiApplication::platformName().startsWith("wayland") &&
            (qEnvironmentVariableIsSet("KDE_SESSION_VERSION") ||
             qgetenv("XDG_CURRENT_DESKTOP").split(':').contains("KDE"));
        if (plasmaWayland) {
            logout=watchLogout(qgetenv("SESSION_MANAGER"),std::move(cancelled),[this]{
                registered=false;
                updateStatus();
            });
            registered=bool(logout);
        }
        // Separate requests allow one protection to work if policy denies the other.
        for (bool powerOff:{false,true}) {
            if (!(powerOff?wantShutdown:wantSleep)) continue;
            auto call=QDBusMessage::createMethodCall("org.freedesktop.login1","/org/freedesktop/login1",
                "org.freedesktop.login1.Manager","Inhibit");
            call<<QString(powerOff?"shutdown":"sleep")<<QString("iruixos DiskLens")
                <<QString("Disk scan in progress. Press Stop in DiskLens before sleeping, restarting or shutting down.")
                <<QString("block");
            auto *watch=new QDBusPendingCallWatcher(request(call),this);
            connect(watch,&QDBusPendingCallWatcher::finished,this,[this,watch,powerOff]{
                if (!watch->isError())
                    (powerOff?shutdown:sleep)=watch->reply().arguments().value(0).value<QDBusUnixFileDescriptor>();
                watch->deleteLater();
                --pending;
                updateStatus();
            });
        }
    }
};

namespace {
enum Page { Overview, DriveTree, AllItems, Map, Types, Changes, Scanning, Ready };
class RooftopPanel final : public QFrame {
    void paintEvent(QPaintEvent *event) override {
        QFrame::paintEvent(event);
        if (theme::current()!=Theme::Skyline) return;
        static const QImage roof(QStringLiteral(":/skyline-rooftops.png"));
        if (roof.isNull() || width()<3 || height()<3) return;
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const auto room=rect().adjusted(1,1,-1,-1);
        const double h=room.height();
        const double view=std::min(h,room.width()*.61);
        const double sourceH=std::clamp(view*roof.width()/room.width(),roof.height()*.79,double(roof.height()));
        p.drawImage(QRectF(room.left(),room.top()+h-view,room.width(),view),roof,
                    QRectF(0,roof.height()-sourceH,roof.width(),sourceH));
    }
};

class StatusLabel final : public QLabel {
    void paintEvent(QPaintEvent *event) override {
        const auto rect=contentsRect();
        if (fontMetrics().horizontalAdvance(text())<=rect.width())
            return QLabel::paintEvent(event);
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        const auto mode=objectName()=="scopeLabel"?Qt::ElideMiddle:Qt::ElideRight;
        const auto compact=property("compactText").toString();
        painter.drawText(rect,Qt::AlignLeft|Qt::AlignVCenter,
            fontMetrics().elidedText(compact.isEmpty()?text():compact,mode,rect.width()));
    }
};

// Keep the full description in the popup. In a narrow toolbar first drop
// the filesystem suffix, then elide the middle of a long mount path.
class MountChoice final : public QComboBox {
    void initStyleOption(QStyleOptionComboBox *option) const override {
        QComboBox::initStyleOption(option);
        const auto field=style()->subControlRect(QStyle::CC_ComboBox,option,QStyle::SC_ComboBoxEditField,this);
        const int available=field.width()-(option->currentIcon.isNull()?0:option->iconSize.width()+6)-4;
        const auto shortName=currentIndex()==0?(currentData().isValid()?currentData().toString():QStringLiteral("All mounts")):
            currentData().toString();
        if (!shortName.isEmpty() && option->fontMetrics.horizontalAdvance(option->currentText)>available)
            option->currentText=option->fontMetrics.elidedText(shortName,Qt::ElideMiddle,qMax(1,available));
    }
};

class ResultsView : public QTreeView {
protected:
    void fitColumn(int column,int normal,int compact) {
        const int current=columnWidth(column);
        if (current==normal || current==compact)
            setColumnWidth(column,viewport()->width()<925?compact:normal);
    }
public:
    void setSizeModel(SizeModel *sizes) {
        setModel(sizes);
        header()->setSortIndicatorShown(false);
        header()->setSectionsClickable(true);
        connect(header(),&QHeaderView::sectionClicked,sizes,&SizeModel::sortBy);
        connect(sizes,&QAbstractItemModel::layoutChanged,this,[this]{
            if (selectionModel()->hasSelection()) scrollTo(currentIndex());
            else scrollToTop();
        });
    }
    QSet<Id> expandedNodes;
    void reset() override {
        expandedNodes.clear();
        QTreeView::reset();
    }
    ResultsView() {
        connect(this,&QTreeView::expanded,this,[this](const QModelIndex &i){expandedNodes.insert(i.internalId());});
        setAlternatingRowColors(true);
        setUniformRowHeights(true);
        setEditTriggers(NoEditTriggers);
        setSelectionMode(SingleSelection);
        setSelectionBehavior(SelectRows);
        setIndentation(22);
        setTextElideMode(Qt::ElideMiddle);
        header()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        header()->setStretchLastSection(false);
        // Keep location actions on a visible row after closing a branch.
        connect(this,&QTreeView::collapsed,this,[this](const QModelIndex &folder){
            expandedNodes.remove(folder.internalId());
            const bool follow=selectionMode()!=ExtendedSelection ||
                    (singleSelection(this).isValid() && selectionModel()->isSelected(currentIndex()));
            if (!follow) {
                // Never leave hidden descendants in the subtotal or silently
                // replace a group with the whole folder on collapse.
                QItemSelection hidden;
                for (const auto &range:selectionModel()->selection()) {
                    for (auto p=range.parent();p.isValid();p=p.parent()) {
                        if (p==folder) {hidden.append(range);break;}
                    }
                }
                if (!hidden.isEmpty()) selectionModel()->select(hidden,QItemSelectionModel::Deselect);
            }
            for (auto p=currentIndex().parent();p.isValid();p=p.parent()) {
                if (p==folder) {
                    if (!follow)
                        selectionModel()->setCurrentIndex(folder,QItemSelectionModel::NoUpdate);
                    else setCurrentIndex(folder);
                    break;
                }
            }
        });
    }
    void drawBranches(QPainter *p,const QRect &area,const QModelIndex &index) const override {
        QTreeView::drawBranches(p,area,index);
        if (!index.parent().isValid()) return;
        p->save();
        auto guide=colors.muted;
        if (theme::developer()) p->setPen(QPen(axi::rule,axi::hairline));
        else {guide.setAlpha(95);p->setPen(guide);}
        const int step=indentation(),mid=area.center().y();
        const int direction=isRightToLeft()?-1:1;
        const int arrow=(isRightToLeft()?area.left():area.right())-direction*(step/2);
        int x=arrow-direction*step;
        for (auto row=index;row.parent().isValid();row=row.parent(),x-=direction*step) {
            const bool last=row.row()+1==model()->rowCount(row.parent());
            if (!last || row==index) p->drawLine(x,area.top(),x,last?mid:area.bottom());
            if (row==index) p->drawLine(x,mid,arrow-direction*(model()->hasChildren(row)?6:0),mid);
        }
        p->restore();
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (selectionMode()==ExtendedSelection && event->key()==Qt::Key_Escape && selectionModel()->hasSelection()) {
            clearSelection();
            event->accept();
            return;
        }
        if (event->modifiers()==Qt::AltModifier && (event->key()==Qt::Key_1 || event->key()==Qt::Key_2)) {
            const auto by=event->key()==Qt::Key_1?SizeMetric::Allocated:SizeMetric::Apparent;
            auto sizes=static_cast<SizeModel*>(model());
            sizes->sortBy(sizes->sizeColumn(by));
            event->accept();
            return;
        }
        if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) {
            const auto row=currentIndex().siblingAtColumn(0);
            if (row.isValid() && model()->hasChildren(row)) setExpanded(row,!isExpanded(row));
            event->accept();
            return;
        }
        QTreeView::keyPressEvent(event);
    }
};

class DriveView final : public ResultsView {
    void resizeEvent(QResizeEvent *event) override {
        ResultsView::resizeEvent(event);
        if (!header()->count()) return;
        // Leave room for the arrow with the wider fonts on the portable build.
        fitColumn(TreeModel::Drive,156,130);
        fitColumn(TreeModel::Type,144,124);
        fitColumn(TreeModel::Share,128,116);
        fitColumn(TreeModel::Size,122,109);
        fitColumn(TreeModel::Apparent,122,109);
    }
};

class ItemsView final : public ResultsView {
    QMap<int,int> expandedLevels;
    int lastWidth=0, manualWidth=0;

    void drawRow(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &idx) const override {
        QTreeView::drawRow(p,opt,idx);
        // Accent marks keep disjoint selections visible even when the user
        // chose a colour close to the alternating row background.
        if (selectionModel()->isSelected(idx)) {
            const int x=isRightToLeft()?viewport()->width()-4:0;
            p->fillRect(x,opt.rect.top()+2,4,opt.rect.height()-4,colors.link);
        }
    }

    void fitName() {
        if (!header()->count()) return;
        const int current=columnWidth(ItemModel::Name);
        if (lastWidth && current!=lastWidth) manualWidth=current;
        const int normal=manualWidth?manualWidth:qMax(215,viewport()->width()*(viewport()->width()<925?29:34)/100);
        // Keep the disclosure arrow, icon and filename reachable even when
        // indentation alone would exceed the original column width.
        int depth=1;
        while (expandedLevels.contains(depth)) ++depth;
        const int available=viewport()->width()-columnWidth(ItemModel::Drive)
            -columnWidth(ItemModel::Type)-columnWidth(ItemModel::Size)-columnWidth(ItemModel::Apparent)-96;
        const int step=qBound(11,(qMax(normal,available)-134)/depth,22);
        if (indentation()!=step) setIndentation(step);
        lastWidth=qMax(normal,depth*step+134);
        if (current!=lastWidth) setColumnWidth(ItemModel::Name,lastWidth);
    }
    void trackBranch(QModelIndex index,int delta) {
        int depth=1;
        while ((index=index.parent()).isValid()) ++depth;
        if ((expandedLevels[depth]+=delta)<=0) expandedLevels.remove(depth);
        fitName();
    }
    void resizeEvent(QResizeEvent *event) override {
        ResultsView::resizeEvent(event);
        if (!header()->count()) return;
        fitColumn(ItemModel::Drive,156,130);
        fitColumn(ItemModel::Type,125,96);
        fitColumn(ItemModel::Size,122,109);
        fitColumn(ItemModel::Apparent,122,109);
        fitName();
    }
public:
    ItemsView() {
        setSelectionMode(ExtendedSelection);
        connect(this,&QTreeView::expanded,this,[this](const QModelIndex &i){trackBranch(i,1);});
        connect(this,&QTreeView::collapsed,this,[this](const QModelIndex &i){trackBranch(i,-1);});
    }
    void reset() override {
        ResultsView::reset();
        expandedLevels.clear();
        fitName();
    }
};

class ShareDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override {
        QStyleOptionViewItem item=opt;
        initStyleOption(&item,index);
        const auto text=item.text;
        item.text.clear();
        item.widget->style()->drawControl(QStyle::CE_ItemViewItem,&item,p,item.widget);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const auto ratio=index.data(Qt::UserRole);
        if (ratio.isValid() && opt.rect.width()>105) {
            QRectF track(opt.rect.left()+8,opt.rect.center().y()-2,opt.rect.width()-80,5);
            p->setPen(Qt::NoPen);
            p->setBrush(theme::track());
            p->drawRoundedRect(track,theme::radius(2),theme::radius(2));
            if (ratio.toDouble()>0) {
                track.setWidth(qMax(2.,track.width()*ratio.toDouble()));
                p->setBrush(theme::developer()?colors.accent:item.palette.color(QPalette::Text));
                p->drawRoundedRect(track,theme::radius(2),theme::radius(2));
            }
        }
        auto font=item.font;
        font.setPixelSize(12);
        p->setFont(font);
        p->setPen(item.state & QStyle::State_Selected ? colors.ink : colors.secondary);
        p->drawText(opt.rect.adjusted(4,0,-10,0),Qt::AlignVCenter|Qt::AlignRight,text);
        p->restore();
    }
};
QLabel *label(const QString &text,const QString &style) {
    auto value=new QLabel(text);
    value->setTextFormat(Qt::PlainText);
    value->setObjectName(style);
    return value;
}
QPushButton *button(const QString &text,const QString &name,Symbol symbol,Tint color) {
    auto b=new QPushButton(icon(symbol,color),text);
    b->setCursor(Qt::PointingHandCursor);
    b->setObjectName(name);
    b->setIconSize(QSize(18,18));
    return b;
}
class Switch : public QCheckBox {
public:
    Switch(const QString &name,const QString &text,const QString &tip):QCheckBox(text) {
        setCursor(Qt::PointingHandCursor);
        setObjectName(name);
        setToolTip(tip);
    }
    QSize sizeHint() const override {return QSize(fontMetrics().horizontalAdvance(text())+54,34);}
    bool hitButton(const QPoint &pos) const override {return rect().contains(pos);}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (theme::developer()) {
            const int y=height()/2;
            p.fillRect(0,y-13,46,26,hasFocus()?colors.ink:axi::outline);
            p.fillRect(3,y-10,40,20,isChecked()?(isEnabled()?colors.accent:axi::faint):colors.raised);
            p.fillRect(isChecked()?25:5,y-8,16,16,axi::outline);
            p.setPen(!isEnabled()?colors.muted:underMouse()?colors.link:colors.ink);
            p.drawText(rect().adjusted(53,0,0,0),Qt::AlignVCenter|Qt::AlignLeft,text());
            return;
        }
        if (!isEnabled()) p.setOpacity(.58);
        if (hasFocus()) {
            p.setPen(colors.warning);
            p.drawRoundedRect(0,height()/2-12,41,24,theme::radius(12),theme::radius(12));
        }
        p.setPen(isChecked()?colors.accent:colors.control);
        p.setBrush(isChecked()?colors.accent:colors.raised);
        int y=height()/2;
        p.drawRoundedRect(2,y-10,37,20,theme::radius(10),theme::radius(10));
        p.setBrush(isChecked()?colors.page:colors.secondary);
        const auto x=isChecked()?29:12;
        p.drawEllipse(QPoint(x,y),7,7);
        p.setPen(underMouse() && isEnabled()?colors.link:colors.ink);
        p.drawText(rect().adjusted(49,0,0,0),Qt::AlignVCenter|Qt::AlignLeft,text());
    }
};
}

void configureApp() {
    QApplication::setApplicationName("disklens");
    QApplication::setApplicationVersion(version);
    QApplication::setOrganizationName("iruixos");
    QApplication::setDesktopFileName("disklens");
    WaylandRepaints::install();
    theme::apply();
}

// Only a standard report can be kept while the other mode is in use.
// The index and any filtered rows move here without copying or rescanning.
struct Window::StandardView {
    std::shared_ptr<Report> report;
    std::shared_ptr<Comparison> comparison;
    Selection selection;
    ScanProfile profile;
    bool snapshots,searching;
    unsigned unknown;
    int tab;
    QString status,tone;
    Navigation view;
};

// Helper versions are local package metadata. Service discovery controls the
// Admin mode button independently, including while the bus reloads its rules.
struct Window::HelperNotice final : QFrame {
    QLabel *title=label("Admin helper update available","helperUpdateTitle");
    QLabel *versions=label({},"helperVersions");
    QPushButton *review=new QPushButton("Review update…");
    QThreadPool worker;
    unsigned generation=0;

    HelperNotice() {
        setObjectName("helperNotice");
        auto row=new QHBoxLayout(this);
        row->setContentsMargins(15,10,12,10);
        row->setSpacing(12);
        row->addWidget(picture(icon(Symbol::Shield,&Palette::folder),24));
        auto text=new QVBoxLayout;
        text->setSpacing(3);
        text->addWidget(title);
        text->addWidget(versions);
        row->addLayout(text);
        row->addSpacing(10);
        review->setObjectName("reviewHelperUpdate");
        review->setAccessibleName("Review admin helper update");
        review->setCursor(Qt::PointingHandCursor);
        review->setToolTip("Review the helper update before installing it. Standard scans work without it.");
        row->addWidget(review);
        worker.setMaxThreadCount(1);
        hide();
    }

    ~HelperNotice() override {
        worker.clear();
        worker.waitForDone();
    }

    void leaveHome() {
        ++generation;
        worker.clear();
        hide();
    }

    void refresh(const HelperSetup &setup) {
        // Keep rpm-ostree status and legacy pacman queries off the GUI
        // thread. Supersede any pending reply after a focus change.
        const auto ticket=++generation;
        worker.clear();
        worker.start([this,ticket,inspect=setup.inspect] {
            const auto state=inspect();
            QMetaObject::invokeMethod(this,[this,ticket,state] {
                if (ticket!=generation) return;
                const bool restart=state.state==HelperSetup::Pending || state.state==HelperSetup::PendingRemoval;
                if (state.state!=HelperSetup::Older && !restart) {
                    hide();
                    versions->clear();
                    review->setAccessibleDescription({});
                    return;
                }
                const auto message=!restart?QString("Installed %1   →   Available %2").arg(state.version,version):
                    state.state==HelperSetup::PendingRemoval?QString("Restart your computer to finish removing the admin helper."):
                    QString("Restart your computer to activate admin helper %1.").arg(state.version);
                if (!isHidden() && versions->text()==message) return;
                title->setText(restart?"Restart required":"Admin helper update available");
                review->setVisible(!restart);
                versions->setText(message);
                review->setAccessibleDescription(message);
                show();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
                if (isVisible() && QAccessible::isActive()) {
                    QAccessibleAnnouncementEvent announcement(this,title->text()+". "+message);
                    QAccessible::updateAccessibility(&announcement);
                }
#endif
            },Qt::QueuedConnection);
        });
    }
};

Window::Window(Preferences *preference,std::function<Inventory()> getVolumes, Desktop::Sender send,SystemCall request,
               HelperSetup installer)
    :desktop(std::move(send)),preferences(preference),choices(preference?preference->load():Settings{}),
     activeScale(QApplication::arguments().contains("--system-scale")?100:choices.scale),
     setup(std::move(installer)),systemCall(std::move(request)),provider(std::move(getVolumes)) {
    axi::setReducedMotion(choices.reducedMotion);
    theme::apply(choices.theme,choices.highlight);
    if (!systemCall) systemCall=[](const QDBusMessage &call){
        return QDBusConnection::systemBus().asyncCall(call,call.isInteractiveAuthorizationAllowed()?125000:3000);
    };
    setWindowTitle(QString("iruixos DiskLens  ·  ")+version);
    setObjectName("window");
    auto base=new QVBoxLayout(this);
    base->setContentsMargins(0,0,0,0);
    base->setSpacing(0);
    brand=new BrandHeader;
    base->addWidget(brand);
    auto body=new QVBoxLayout;
    body->setContentsMargins(bodyMargin,12,bodyMargin,13);
    body->setSpacing(14);
    base->addLayout(body,1);
    nav=new QHBoxLayout;
    nav->setSpacing(13);
    homeButton=button("Home","home",Symbol::Home,&Palette::link);
    homeButton->setAccessibleName("Home");
    homeButton->setToolTip("Home · Choose scan options without closing the current report");
    nav->addWidget(homeButton);
    connect(homeButton,&QPushButton::clicked,this,[this]{
        if (progress || authorizing || atHome) return;
        notify({});
        setReady(true);
        resetControls();
        checkHelper();
        profileButton->setFocus();
    });
    tabs=new QTabBar;
    tabs->setObjectName("tabs");
    tabs->setIconSize({16,16});
    tabs->setDrawBase(false);
    tabs->setExpanding(false);
    tabs->setCursor(Qt::PointingHandCursor);
    tabs->addTab(navigationIcon(Symbol::Layers,&Palette::link),"Overview");
    tabs->addTab(navigationIcon(Symbol::Disk,&Palette::drive),"Drive tree");
    tabs->addTab(navigationIcon(Symbol::Search,&Palette::folder),"All items");
    tabs->addTab(navigationIcon(Symbol::Map,&Palette::snapshot),"Storage map");
    tabs->addTab(navigationIcon(Symbol::Types,&Palette::link),"File types");
    tabs->addTab(navigationIcon(Symbol::Changes,&Palette::good),"Changes");
    for (int i=0;i<tabs->count();++i) {
        tabs->setTabToolTip(i,i==Changes?"What changed since your last scan?":tabs->tabText(i));
        tabs->setAccessibleTabName(i,tabs->tabText(i));
    }
    tabs->setUsesScrollButtons(false);
    tabs->setElideMode(Qt::ElideNone);
    nav->addWidget(tabs);
    nav->addStretch();
    driveButton=button("Drives","driveFilter",Symbol::Filter,&Palette::drive);
    driveButton->hide();
    connect(driveButton,&QPushButton::clicked,this,&Window::chooseDrives);
    nav->addWidget(driveButton);
    external=new Switch("external","Include external drives","Include mounted external drives in the next scan.");
    external->setAccessibleName("Include external drives");
    external->setFixedHeight(31);
    nav->addWidget(external);
    targetButton=button("Scan target","target",Symbol::Folder,&Palette::folder);
    targetButton->setAccessibleName("Choose scan target");
    targetButton->setToolTip("Choose drives, mount points, home or a specific folder");
    connect(targetButton,&QPushButton::clicked,this,&Window::pickTarget);
    nav->addWidget(targetButton);
    scanButton=button("Start scan","scan",Symbol::Search,&Palette::page);
    scanButton->setMinimumWidth(118);
    nav->addWidget(scanButton);
    body->addLayout(nav);
    scopeLabel=new StatusLabel;
    scopeLabel->setObjectName("scopeLabel");
    scopeLabel->setTextFormat(Qt::PlainText);
    scopeLabel->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    scopeLabel->hide();
    body->addWidget(scopeLabel);
    summary=new Summary;
    body->addWidget(summary);
    pages=new PageStack;
    pages->addWidget(overview());
    pages->addWidget(driveTree());
    pages->addWidget(allItems());
    storageMap=new StorageMap;
    storageMap->showInTree=[this](Id id){showItem(id);};
    storageMap->open=[this](Id id){reveal(id);};
    storageMap->menu=[this](Id id,QPoint point){locationMenu(id,point);};
    pages->addWidget(storageMap);
    typeView=new TypeView;
    typeView->showFiles=[this](FileSelection selection) {
        if (!report || progress || !selection.active()) return;
        {
            QSignalBlocker names(search),mounts(volume),types(kind);
            search->clear();
            volume->setCurrentIndex(0);
            setItemFilter({ItemModel::Files,selection});
        }
        tabs->setCurrentIndex(AllItems);
        filter();
        items->setFocus();
    };
    pages->addWidget(typeView);
    changeView=new ChangeView;
    changeView->showInTree=[this](Id id){
        if (report && !progress && !authorizing && id<report->items.size()) showItem(id);
    };
    changeView->compareAgain=[this]{
        if (!progress && !authorizing && !atHome) scanButton->click();
    };
    pages->addWidget(changeView);
    pages->addWidget(busyPage());
    pages->addWidget(readyPage());
    settings=settingsButton();
    nav->addWidget(settings);
    auto pageScroll=new QScrollArea;
    pageScroll->setObjectName("pageScroll");
    pageScroll->setFrameShape(QFrame::NoFrame);
    pageScroll->setWidgetResizable(true);
    pageScroll->setFocusPolicy(Qt::NoFocus);
    pageScroll->setWidget(pages);
    pages->setAutoFillBackground(false);
    pageScroll->viewport()->setAutoFillBackground(false);
    connect(pages,&QStackedWidget::currentChanged,pageScroll,[this,pageScroll]{
        pages->updateGeometry();
        pageScroll->verticalScrollBar()->setValue(0);
        pageScroll->horizontalScrollBar()->setValue(0);
    });
    body->addWidget(pageScroll,1);
    auto foot=new QHBoxLayout;
    foot->setSpacing(7);
    credit=new BrandCredit;
    foot->addWidget(credit);
    connect(credit,&QAbstractButton::clicked,this,[this]{desktop.openWebsite(this);});
    updates=new Updates(this);
    foot->addWidget(updates->button());
    foot->addSpacing(10);
    foot->addWidget(picture(icon(Symbol::Shield,&Palette::good),18));
    foot->addWidget(label("Read-only","safe"));
    foot->addSpacing(10);
    status=new StatusLabel;
    status->setObjectName("status");
    status->setTextFormat(Qt::PlainText);
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    foot->addWidget(status,1);
    adminButton=button("Admin mode","admin",Symbol::Shield,&Palette::link);
    adminButton->setCheckable(true);
    adminButton->hide();
    adminButton->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Preferred);
    foot->addWidget(adminButton);
    connect(adminButton,&QPushButton::toggled,this,&Window::changeMode);
    connect(qApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state){
        if (state==Qt::ApplicationActive) checkHelper();
    });
#ifndef QT_NO_SESSIONMANAGER
    // Some desktops ask applications to exit before requesting power-off.
    connect(qApp,&QGuiApplication::commitDataRequest,this,[this](QSessionManager &session){
        if (!progress || !choices.protectShutdown || !session.allowsInteraction()) return;
        if (progress) {
            session.cancel();
            warnBeforeClose(true);
        } else session.release();
    },Qt::DirectConnection);
#endif
    detailsButton=button("Scan details","details",Symbol::Info,&Palette::secondary);
    // Centre the button text in the same row as the credit and status labels.
    detailsButton->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Preferred);
    foot->addWidget(detailsButton);
    body->addLayout(foot);

    // Keep the short reminder out of the results and keyboard focus order.
    auto notices=new QVBoxLayout(brand);
    notices->setContentsMargins(0,5,0,0);
    scanNotice=label({},"scanNotice");
    notices->addWidget(scanNotice,0,Qt::AlignHCenter|Qt::AlignTop);
    scanNotice->setAttribute(Qt::WA_TransparentForMouseEvents);
    scanNotice->hide();
    noticeTimer.setSingleShot(true);
    connect(&noticeTimer,&QTimer::timeout,scanNotice,&QWidget::hide);
    connect(tabs,&QTabBar::currentChanged,this,[this](int index){
        if (!atHome && !progress) pages->setCurrentIndex(index);
    });
    connect(detailsButton,&QPushButton::clicked,this,&Window::showDetails);
    connect(external,&QCheckBox::toggled,this,[this](bool enabled){
        updateOptions();
        if (report && enabled==active.external) notify("External drives match the current scan.");
        else notify(QString("Select %1 to %2 external drives.").arg(scanButton->text(),enabled?"include":"exclude"));
    });
    connect(snapshots,&QCheckBox::toggled,this,[this](bool enabled){
        updateOptions();
        if (report && enabled==scannedSnapshots) notify("Snapshots match the current scan.");
        else notify(QString("Select %1 to %2 snapshots.").arg(scanButton->text(),enabled?"include":"exclude"));
    });
    connect(scanButton,&QPushButton::clicked,this,[this]{
        if (!progress) {requestScan({active.target,external->isChecked()});return;}
        worker.request_stop();
        progress->setPaused(false);
        dial->setRunning(true);
        busy->setRange(0,0);
        pauseButton->setText("Pause");
        pauseButton->setEnabled(false);
        updateProgress();
        refresh.start();
        scanButton->setEnabled(false);
        scanButton->setText("Stopping");
        scanButton->setToolTip("Stop requested. Waiting for the current operation to finish.");
        status->setText(report?"Keeping previous results":"Keeping partial results");
        status->setToolTip(status->text());
    });
    connect(&refresh,&QTimer::timeout,this,&Window::updateProgress);
    resize(1120,820);
    fitDisplay();
    auto watchDisplay=[this](QScreen *display){
        connect(display,&QScreen::availableGeometryChanged,this,[this,display]{
            if (screen()==display) fitDisplay();
        });
    };
    for (auto display:qApp->screens()) watchDisplay(display);
    connect(qApp,&QGuiApplication::screenAdded,this,watchDisplay);
    applySettings();
    setReady(true);
    resetControls();
    checkHelper();
    if (QApplication::arguments().contains("--choose-target"))
        QTimer::singleShot(0,this,&Window::pickTarget);
}

void Window::startUpdates() {
    updates->start();
}

Window::~Window() {
    cancelSearch();
    if (searchWorker.joinable()) searchWorker.join();
    worker.request_stop();
    if (progress) progress->closing=true;
    if (worker.joinable()) worker.join();
    inhibitors.reset();
    if (closeNotice) closeNotice->reject();
    treeModel->setReport(nullptr);
    model->setReport(nullptr);
    changeView->setReport(nullptr,nullptr);
}

void Window::closeEvent(QCloseEvent *event) {
    if (!progress) return QWidget::closeEvent(event);
    // A compositor's logout request can look exactly like the title-bar X.
    // Keep the window and the logind descriptors until the scan really ends.
    event->ignore();
    warnBeforeClose(false);
}

void Window::warnBeforeClose(bool logoutCancelled) {
    if (isMinimized()) showNormal();
    if (!closeNotice) {
        auto *box=new QMessageBox(QMessageBox::Warning,"Disk scan in progress",{},QMessageBox::NoButton,this);
        closeNotice=box;
        box->setObjectName("scanCloseNotice");
        box->setAttribute(Qt::WA_DeleteOnClose);
        auto keep=box->addButton("Keep scanning",QMessageBox::RejectRole);
        box->setDefaultButton(keep);
        box->setEscapeButton(keep);
        auto stop=box->addButton("Stop scan",QMessageBox::DestructiveRole);
        stop->setObjectName("stopFromNotice");
        connect(stop,&QPushButton::clicked,box,[this]{
            if (progress && scanButton->isEnabled()) scanButton->click();
        });
        connect(box,&QDialog::finished,this,[this]{closeNotice.clear();});
    }
    const bool stopping=worker.get_stop_token().stop_requested();
    closeNotice->setText(logoutCancelled?"DiskLens asked the desktop to cancel logout.":
        "A disk scan is still in progress.");
    closeNotice->setInformativeText(stopping?"Stop has already been requested. Wait for the current operation to finish before closing DiskLens.":
        "Wait for the scan to finish or select Stop scan before closing DiskLens, restarting or shutting down.\n\n"
        "If Plasma offers Cancel Logout, select it to stay signed in.");
    closeNotice->defaultButton()->setText(stopping?"OK":"Keep scanning");
    auto *stop=closeNotice->findChild<QPushButton*>("stopFromNotice");
    stop->setEnabled(!stopping);
    stop->setVisible(!stopping);
    if (!closeNotice->isVisible()) closeNotice->open();
    closeNotice->raise();
    closeNotice->activateWindow();
}

void Window::fitDisplay() {
    if (!screen()) return;
    const auto room=(screen()->availableGeometry().size()-QSize(30,60)).expandedTo(QSize(1,1));
    setMinimumSize(QSize(840,680).boundedTo(room));
    if (!isMaximized() && !isFullScreen()) resize(size().boundedTo(room));
}

void Window::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (auto handle=windowHandle())
        connect(handle,&QWindow::screenChanged,this,&Window::fitDisplay,Qt::UniqueConnection);
}

void Window::resizeEvent(QResizeEvent *event) {
    readyMark->setVisible(event->size().height()>=610);
    brand->fit(event->size().height());
    dashboard->fit(event->size().height());
    updateToolbar();
    QWidget::resizeEvent(event);
}

void Window::updateToolbar() {
    const bool byMount=driveScope && driveScope->splitDrive;
    const auto total=byMount?driveScope->position.size():driveCount;
    const auto fraction=driveScope?QString("%1/%2").arg(byMount?driveScope->mounts.size():driveScope->visibleDrives)
                                                   .arg(total):QString();
    const auto compactDrives=driveScope?fraction:QStringLiteral("Drives");
    driveButton->setText(driveScope?(byMount?"Mounts  ":"Drives  ")+fraction:compactDrives);
    const bool narrowResults=!atHome && !driveButton->isHidden() && width()<960;
    theme::tone(tabs,narrowResults?"compact":"");
    theme::tone(scanButton,narrowResults?"compact":"");
    scanButton->setMinimumWidth(narrowResults?98:118);
    nav->setSpacing(width()<1140?5:10);
    homeButton->setText(width()<1080?"":"Home");
    external->setText(atHome || width()>=1340?"Include external drives":
                      width()>=1280?"External drives":"External");
    targetButton->setText(!atHome && width()<1100 && !external->isHidden()?"":"Scan target");
    auto labels=[&](bool narrow) {
        if (narrow==(tabs->tabText(Map)=="Map")) return;
        tabs->setTabText(DriveTree,narrow?"Tree":"Drive tree");
        tabs->setTabText(AllItems,narrow?"Items":"All items");
        tabs->setTabText(Map,narrow?"Map":"Storage map");
        tabs->setTabText(Types,narrow?"Types":"File types");
    };
    auto icons=[&](bool compact) {
        if (compact==tabs->tabIcon(0).isNull()) return;
        tabs->setTabIcon(0,compact?QIcon():navigationIcon(Symbol::Layers,&Palette::link));
        tabs->setTabIcon(1,compact?QIcon():navigationIcon(Symbol::Disk,&Palette::drive));
        tabs->setTabIcon(2,compact?QIcon():navigationIcon(Symbol::Search,&Palette::folder));
        tabs->setTabIcon(3,compact?QIcon():navigationIcon(Symbol::Map,&Palette::snapshot));
        tabs->setTabIcon(4,compact?QIcon():navigationIcon(Symbol::Types,&Palette::link));
        tabs->setTabIcon(5,compact?QIcon():navigationIcon(Symbol::Changes,&Palette::good));
    };
    // Account for differences between desktop fonts and Qt styles.
    labels(!atHome && width()<920);
    icons(!atHome && width()<(external->isHidden()?1120:1240));
    if (!atHome) {
        auto crowded=[&]{nav->invalidate();return nav->sizeHint().width()>width()-2*bodyMargin;};
        if (crowded()) icons(true);
        if (crowded()) driveButton->setText(compactDrives);
        if (crowded()) external->setText("External");
        if (crowded()) targetButton->setText({});
        if (crowded()) homeButton->setText({});
        if (crowded()) labels(true);
        if (crowded()) driveButton->setText(fraction);
        if (crowded() && total>9) driveButton->setText({});
    }
    if (atHome) {
        const auto scope=active.target.all()?(external->isChecked()?
            QString("All mounted internal and external drives are selected."):
            QString("All mounted internal drives are selected.")):scopeName(active);
        readyScope->setText(readyScope->fontMetrics().elidedText(scope,Qt::ElideMiddle,width()-145));
        readyScope->setToolTip(scope);
    }
}

QWidget *Window::overview() {
    auto page=new QWidget;
    auto layout=new QVBoxLayout(page);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(8);
    dashboard=new DriveDashboard;
    layout->addWidget(dashboard);
    auto controls=new QHBoxLayout;
    rankScope=new QTabBar;
    rankScope->setObjectName("rankScope");
    rankScope->setAccessibleName("Rank live items or historical snapshot references");
    rankScope->setDrawBase(false);
    rankScope->setExpanding(false);
    rankScope->setUsesScrollButtons(false);
    rankScope->setCursor(Qt::PointingHandCursor);
    rankScope->addTab("Live");
    rankScope->addTab("Snapshots");
    rankScope->hide();
    controls->addWidget(rankScope);
    rankMetric=new QComboBox;
    rankMetric->setObjectName("rankMetric");
    rankMetric->setFixedHeight(29);
    rankMetric->setAccessibleName("Rank folders and files by");
    rankMetric->setCursor(Qt::PointingHandCursor);
    rankMetric->addItems({"Allocated","Apparent"});
    rankMetric->setItemData(0,"Rank by disk blocks, including shared blocks.",Qt::ToolTipRole);
    rankMetric->setItemData(1,"Rank by file lengths, including sparse regions.",Qt::ToolTipRole);
    rankMetric->setEnabled(false);
    controls->addWidget(rankMetric);
    rankNote=new StatusLabel;
    rankNote->setObjectName("rankNote");
    rankNote->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    controls->addWidget(rankNote,1);
    snapshots=new Switch("snapshots","Include snapshots",
        "Include nested Btrfs snapshots in the next scan. This can take longer.\n"
        "Snapshots get separate rankings. Only whole-filesystem usage includes their storage.");
    snapshots->hide();
    snapshotSlot=new QHBoxLayout;
    controls->addLayout(snapshotSlot);
    snapshotSlot->addWidget(snapshots);
    controls->addSpacing(12);
    snapshots->setFixedHeight(31);
    rankLimit=new QTabBar;
    rankLimit->setObjectName("rankLimit");
    rankLimit->setAccessibleName("Number of top folders and files");
    rankLimit->setDrawBase(false);
    rankLimit->setExpanding(false);
    rankLimit->setUsesScrollButtons(false);
    rankLimit->setCursor(Qt::PointingHandCursor);
    static_assert(Settings::limits.back()==maxRanks);
    for (auto count:Settings::limits) rankLimit->addTab(QString("Top %1").arg(count));
    rankLimit->setTabToolTip(2,"For complete rankings in all modes on condensed admin scans, use helper 0.8.0alpha2 or newer.");
    controls->addWidget(rankLimit);
    layout->addLayout(controls);
    auto row=new QHBoxLayout;
    row->setContentsMargins(0,0,0,0);row->setSpacing(16);
    layout->addLayout(row,1);
    for (bool dir:{true,false}) {
        auto card=new QFrame;
        card->setObjectName("card");
        auto panel=new QVBoxLayout(card);
        panel->setContentsMargins(15,10,15,8);
        panel->setSpacing(0);
        auto heading=new QHBoxLayout;
        heading->setSpacing(9);
        // Match both header heights before the combo receives its stylesheet.
        constexpr int headingHeight=26;
        heading->addStrut(headingHeight);
        heading->addWidget(picture(icon(dir?Symbol::Folder:Symbol::File,dir?&Palette::folder:&Palette::link),22));
        heading->addWidget(label(dir?"Directories":"Largest files","heading"));
        heading->addStretch();
        if (dir) {
            directoryMode=new QComboBox;
            directoryMode->setObjectName("directoryMode");
            directoryMode->setFixedHeight(headingHeight);
            directoryMode->setAccessibleName("Directory ranking");
            directoryMode->setCursor(Qt::PointingHandCursor);
            directoryMode->addItems({"Largest overall","Independent folders","Direct contents"});
            directoryMode->setItemData(int(DirectoryMode::Overall),
                "Rank whole folders, including nested folders.",Qt::ToolTipRole);
            directoryMode->setItemData(int(DirectoryMode::Independent),
                "Skip folders already included in another result. Each snapshot starts a separate tree.",Qt::ToolTipRole);
            directoryMode->setItemData(int(DirectoryMode::Direct),
                "Rank only the files directly inside each folder. Exclude subfolders and directory blocks.",Qt::ToolTipRole);
            directoryMode->setEnabled(false);
            heading->addWidget(directoryMode);
        }
        panel->addLayout(heading);
        panel->addSpacing(4);
        auto scroll=new QScrollArea;
        if (dir) folderScroll=scroll;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setFocusPolicy(Qt::NoFocus);
        auto content=new QWidget;
        auto rows=new QVBoxLayout(content);
        rows->setContentsMargins(0,0,0,0);
        rows->setSpacing(0);
        rows->setSizeConstraint(QLayout::SetMinimumSize);
        auto &list=dir?folders:files;
        for (unsigned i=0;i<maxRanks;++i) {
            auto rank=list[i]=new Rank(dir,i+1);
            // Do not let the scroll area measure all twenty rows on its first
            // layout. Only the requested rows should influence its height.
            if (i>=unsigned(choices.rankCount)) rank->hide();
            rank->setObjectName((dir?"directory":"file")+QString::number(i+1));
            connect(rank,&Rank::clicked,this,[this,rank]{ showItem(rank->id); });
            rank->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(rank,&QWidget::customContextMenuRequested,this,[this,rank](QPoint pos){
                locationMenu(rank->id,rank->mapToGlobal(pos));
            });
            rows->addWidget(rank,1);
        }
        scroll->setWidget(content);
        content->setAutoFillBackground(false);
        scroll->viewport()->setAutoFillBackground(false);
        panel->addWidget(scroll,1);
        row->addWidget(card,1);
    }
    connect(rankLimit,&QTabBar::currentChanged,this,[this](int index){
        auto next=choices;
        next.rankCount=Settings::limits.at(index);
        if (!saveSettings(next)) notify("Couldn’t save the ranking limit. This choice applies only to this window.");
        showRanks();
    });
    connect(rankScope,&QTabBar::currentChanged,this,[this]{showRanks();});
    connect(rankMetric,&QComboBox::currentIndexChanged,this,[this]{showRanks();});
    connect(directoryMode,&QComboBox::currentIndexChanged,this,[this]{showRanks(true);});
    return page;
}

void Window::showRanks(bool directoriesOnly) {
    if (!report) return;
    const auto &r=*report;
    const bool history=rankScope->currentIndex()==1;
    const auto metric=rankMetric->currentIndex()==1?SizeMetric::Apparent:SizeMetric::Allocated;
    const auto &scope=visibleStats(r,driveScope).ranking(history,metric);
    const auto mode=DirectoryMode(directoryMode->currentIndex());
    const bool limited=!r.totalsOnly() && (driveScope?driveScope->indexedRanking(mode):r.indexedRanking(mode));
    const auto explanation=directoryMode->currentData(Qt::ToolTipRole).toString();
    QStringList notes;
    QString compact;
    auto note=[&](const QString &text,const QString &shortText) {
        notes<<text;
        if (compact.isEmpty()) compact=shortText;
    };
    if (r.totalsOnly()) note("Stopped · Totals only","Totals only");
    else {
        if (limited) note("Indexed only","Indexed only");
        if (r.snapshotInfoUnavailable) note("Snapshots uncertain","Check details");
        if (limited) notes<<"Update helper";
        else if (r.legacySizes) note("Update helper for apparent sizes.","Update helper");
        else if (metric==SizeMetric::Apparent && r.missingSizes) note("Unknown lengths excluded.","Known only");
        else if (history) note("Shared blocks can repeat.","Snapshots");
        else if (mode==DirectoryMode::Direct)
            note(scope.direct.empty()?"No folders with direct files.":"Files directly in each folder.","Direct files");
        else if (mode==DirectoryMode::Independent) note("Nested folders count once.","Top level");
        else if (metric==SizeMetric::Apparent) note("File lengths include sparse regions.","File lengths");
        else if (!rankScope->isHidden()) note("Snapshot sizes excluded.","Live only");
        else note("Folder sizes include subfolders and shared blocks.","Disk blocks");
    }
    QString hint=explanation;
    if (limited) hint+="\nOnly retained entries are ranked. Update the admin helper in Settings → About and scan again for complete rankings.";
    if (r.snapshotInfoUnavailable) hint+="\nUnidentified Btrfs subvolumes may contribute to live sizes.";
    if (history) hint+="\nSnapshot references can share blocks.";
    const auto sizeHint=r.legacySizes?QString("Update the admin helper and rescan to compare apparent sizes."):
        rankMetric->currentData(Qt::ToolTipRole).toString();
    rankMetric->setToolTip(sizeHint);
    rankMetric->setAccessibleDescription(sizeHint);
    hint+="\n"+sizeHint;
    rankNote->setProperty("compactText",compact);
    rankNote->setText(notes.join("  ·  "));
    theme::tone(rankNote,limited || r.snapshotInfoUnavailable?"warning":"");
    rankNote->setToolTip(hint);
    directoryMode->setToolTip(hint);
    directoryMode->setAccessibleDescription(hint);
    for (bool dir:{true,false}) {
        if (!dir && directoriesOnly) break;
        const bool direct=dir && mode==DirectoryMode::Direct;
        const auto &top=!dir?scope.files:mode==DirectoryMode::Independent?scope.independent:scope.dirs;
        auto &rows=dir?folders:files;
        const auto count=direct?scope.direct.size():top.size();
        const auto peak=!count?0:direct?scope.direct[0].bytes:r.items[top[0]].size(metric);
        for (unsigned i=0;i<maxRanks;++i) {
            rows[i]->setVisible(i<5 || (i<unsigned(choices.rankCount) && i<count));
            if (i>=count) {rows[i]->fill(nullptr,none,0);continue;}
            if (direct) {
                const auto &f=scope.direct[i];
                rows[i]->fill(&r,f.id,peak,0,choices.sizes,f.bytes,metric);
                continue;
            }
            int ancestor=0;
            if (dir && mode==DirectoryMode::Overall) {
                for (Id child=top[i];!ancestor && r.items[child].countsInParent();) {
                    const auto parent=r.items[child].parent;
                    if (parent==none) break;
                    for (unsigned j=0;j<i;++j)
                        if (top[j]==parent) {ancestor=j+1;break;}
                    child=parent;
                }
            }
            rows[i]->fill(&r,top[i],peak,ancestor,choices.sizes,{},metric);
        }
    }
    for (auto scroll:pages->widget(Overview)->findChildren<QScrollArea*>()) {
        if (directoriesOnly && scroll!=folderScroll) continue;
        scroll->widget()->layout()->activate();
        scroll->verticalScrollBar()->setValue(0);
    }
}

QWidget *Window::driveTree() {
    auto page=new QWidget;
    auto layout=new QVBoxLayout(page);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(8);
    auto top=new QHBoxLayout;
    auto note=new StatusLabel;
    note->setObjectName("subtle");
    note->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    top->addWidget(note,1);
    auto reset=button("Collapse all","details",Symbol::Layers,&Palette::drive);
    reset->setObjectName("collapse");
    top->addWidget(reset);
    layout->addLayout(top);
    auto view=new DriveView;
    tree=view;
    tree->setObjectName("tree");
    tree->setAccessibleName("Drives, mounts and their contents");
    treeModel=new TreeModel(tree);
    view->setSizeModel(treeModel);
    auto refresh=[this,note]{
        QString text="Click a heading to sort within each folder. Nested snapshots stay separate.";
        if (report && report->legacySizes) text="Update the admin helper and rescan to compare apparent sizes.";
        else if (!tree->isColumnHidden(TreeModel::Share))
            text=treeModel->sortMetric()==SizeMetric::Allocated?
                "Parent shares use allocated size. Click any heading to sort.":
                "Parent shares use apparent size. Click any heading to sort.";
        note->setText(text);
        note->setToolTip(text+"\nFolders include subfolders. Nested snapshots stay separate.");
    };
    connect(treeModel,&QAbstractItemModel::modelReset,page,refresh);
    connect(treeModel,&QAbstractItemModel::headerDataChanged,page,refresh);
    connect(tree->header(),&QHeaderView::geometriesChanged,page,refresh);
    refresh();
    auto header=tree->header();
    header->setSectionResizeMode(TreeModel::Name,QHeaderView::Stretch);
    header->resizeSection(TreeModel::Drive,156);
    header->resizeSection(TreeModel::Type,144);
    header->resizeSection(TreeModel::Share,128);
    header->resizeSection(TreeModel::Size,122);
    header->resizeSection(TreeModel::Apparent,122);
    tree->setItemDelegateForColumn(TreeModel::Share,new ShareDelegate(tree));
    connect(reset,&QPushButton::clicked,tree,&QTreeView::collapseAll);
    layout->addWidget(tree,1);
    layout->addWidget(itemActions(tree));
    return page;
}

bool Window::canOpen(Id id) const {
    return report && id!=none && id<report->items.size()+report->volumes.size() &&
        (!driveScope || driveScope->contains(*report,id));
}
QString Window::locationAction(Id id) const {
    if (!canOpen(id)) return "Open location";
    if (id>=report->items.size() || report->items[id].has(Directory)) return "Open folder location";
    return "Open file location";
}
void Window::reveal(Id id) {
    if (!canOpen(id)) return;
    if (id>=report->items.size()) {
        const auto &m=report->volumes[id-report->items.size()];
        desktop.openLocation(this,report->scanRoot(id-report->items.size()),m.id,true);
    } else {
        const auto &e=report->items[id];
        desktop.openLocation(this,report->path(id),report->volumes[e.volume].id,e.has(Directory));
    }
}

void Window::locationMenu(Id id,QPoint pos) {
    if (!canOpen(id) || authorizing || progress) return;
    QMenu menu(this);
    auto action=menu.addAction(icon(Symbol::Folder,&Palette::folder),locationAction(id));
    QAction *show=nullptr;
    if (tabs->currentIndex()!=DriveTree)
        show=menu.addAction(icon(Symbol::Layers,&Palette::drive),"Show in drive tree");
    const bool root=id>=report->items.size();
    QAction *focus=nullptr;
    if (root || report->items[id].has(Directory)) {
        menu.addSeparator();
        focus=menu.addAction(icon(Symbol::Scan,&Palette::link),"Rescan this folder");
        focus->setObjectName("focusFolder");
        if (!root && report->items[id].has(InSnapshot)) {
            focus->setText("Scan snapshots from their mount");
            focus->setEnabled(false);
        }
    }
    auto picked=menu.exec(pos);
    if (picked==action) reveal(id);
    else if (picked && picked==show) showItem(id);
    else if (picked && picked==focus) {
        const auto index=root?id-report->items.size():report->items[id].volume;
        const auto &mount=report->volumes[index];
        const auto path=root?report->scanRoot(index):report->path(id);
        requestScan({{{MountRef(mount)},path==mount.path?std::string():path},mount.external});
    }
}

QWidget *Window::itemTotalBar() {
    auto bar=new QFrame;
    bar->setObjectName("itemTotals");
    auto layout=new QHBoxLayout(bar);
    layout->setContentsMargins(12,4,8,4);
    layout->setSpacing(8);
    auto field=[&](const char *name) {
        auto value=new StatusLabel;
        value->setObjectName(name);
        value->setTextFormat(Qt::PlainText);
        value->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        layout->addWidget(value,1);
        return value;
    };
    resultTotal=field("resultTotal");
    auto divider=new QFrame;
    divider->setObjectName("totalsDivider");
    divider->setFixedSize(1,22);
    layout->addWidget(divider);
    selectionTotal=field("selectionTotal");
    clearSelection=new QPushButton("Clear");
    clearSelection->setObjectName("clearSelection");
    clearSelection->setAccessibleName("Clear selection");
    clearSelection->setToolTip("Clear selection  ·  Esc");
    layout->addWidget(clearSelection);
    connect(clearSelection,&QPushButton::clicked,items,[this]{
        items->clearSelection();
        items->setFocus(Qt::TabFocusReason);
    });
    connect(items->selectionModel(),&QItemSelectionModel::selectionChanged,this,&Window::refreshItemTotals);
    connect(model,&QAbstractItemModel::modelReset,this,[this,bar]{
        totalsPending=false;
        bar->setVisible(report && !report->totalsOnly());
        refreshItemTotals();
    });
    bar->hide();
    return bar;
}

void Window::refreshItemTotals() {
    auto fill=[&](QLabel *label,const QString &text,const QString &tip,const QString &shortText={}) {
        label->setProperty("compactText",shortText);
        label->setText(text);
        label->setAccessibleDescription(tip);
        label->setToolTip(tip);
    };
    auto displayTotal=[&](QLabel *label,const ItemTotals &total,bool selection) {
        fill(label,total.summary(choices.sizes,selection),total.details(selection),
             total.summary(choices.sizes,selection,true));
    };
    const bool available=report && !report->totalsOnly() && !totalsPending;
    if (available) displayTotal(resultTotal,model->totals(),false);
    else if (report && totalsPending) fill(resultTotal,"Results pending","The previous list stays visible during a search.");
    else fill(resultTotal,{},{});
    selectedItems=available?model->selectedTotals(items->selectionModel()->selection()):ItemTotals{};
    clearSelection->setEnabled(selectedItems.count()!=0);
    if (selectedItems.count()) displayTotal(selectionTotal,selectedItems,true);
    else fill(selectionTotal,"Ctrl or Shift to select multiple rows",
              "Ctrl-click to add or remove a row. Shift-click to select a range. Esc clears the selection.");
    theme::tone(selectionTotal,selectedItems.count()?"active":"");
}

QWidget *Window::itemActions(QTreeView *view) {
    const bool driveView=view==tree;
    auto result=new QWidget;
    auto bar=new QHBoxLayout(result);
    bar->setContentsMargins(0,0,0,0);
    bar->setSpacing(8);
    if (!driveView) {
        matches=label({},"matches");
        bar->addWidget(matches);
        auto limited=label("Indexed only","indexedOnly");
        limited->setToolTip("This scan was condensed. Search covers only retained rows. See Scan details.");
        limited->hide();
        bar->addWidget(limited);
        connect(model,&QAbstractItemModel::modelReset,this,[this,limited]{
            limited->setVisible(condensedView() && !report->totalsOnly());
        });
    }
    auto path=label({},"subtle");
    path->setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
    path->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    bar->addWidget(path,1);
    auto show=driveView?nullptr:button("Show in tree","showTree",Symbol::Layers,&Palette::drive);
    if (show) bar->addWidget(show);
    auto open=button("Open location",driveView?"openTree":"openItem",Symbol::Folder,&Palette::folder);
    bar->addWidget(open);

    auto node=[](const QModelIndex &index)->Id {
        return index.isValid()?Id(index.internalId()):none;
    };
    auto updateActions=[this,driveView,path,show,open](Id id) {
        const bool usable=canOpen(id);
        open->setEnabled(usable);
        open->setText(locationAction(id));
        if (show) show->setEnabled(usable);
        QString text;
        if (usable) {
            if (id<report->items.size()) text=display(report->path(id));
            else text=display(report->scanRoot(id-report->items.size()));
        } else if (id!=none && report && id>=report->items.size()+report->volumes.size() &&
                   id<report->items.size()+report->volumes.size()+report->excluded.size()) {
            const auto &excluded=report->excluded[id-report->items.size()-report->volumes.size()];
            text=display(excluded.mount.path)+"  ·  "+display(excluded.reason);
        } else if (!report) text="Start a scan to browse this view.";
        else if (report->totalsOnly()) text="Stopped before the item list was ready. Rescan to browse individual items.";
        else if (!driveView && selectedItems.count()>1) {
            text=selectedItems.breakdown();
            if (selectedItems.duplicates) text+="  ·  Duplicate paths add no extra bytes.";
            else if (selectedItems.covered) text+="  ·  Nested rows count once.";
            else if (selectedItems.folders) text+="  ·  Folders include their contents.";
            else text+="  ·  Esc clears the selection.";
        }
        else if (!driveView && !model->rowCount()) text="No matches. Check filters or scan details.";
        else if (!driveView && report->legacySizes) text="Update the admin helper and rescan to compare apparent sizes.";
        else if (condensedView()) text="Condensed list. Sizes include unlisted entries.";
        else if (driveView) text="Expand a mount or folder to see its contents.";
        else if (advanced.active()) text="Select a match to see its path. Click any heading to sort.";
        else if (itemFilter().category.active()) text="Files in this category. Choose All types to clear the category filter.";
        else if (kind->currentIndex()==ItemModel::Files) text="Files from all folders in the selected drives.";
        else if (!search->text().isEmpty()) text="Expand matching folders to browse their contents.";
        else text="Expand a folder to see what its size includes.";
        path->setText(text);
        path->setToolTip(text);
    };
    updateActions(none);
    auto active=[node,view]{return node(singleSelection(view));};
    connect(view->selectionModel(),&QItemSelectionModel::currentChanged,this,[=]{updateActions(active());});
    connect(view->selectionModel(),&QItemSelectionModel::selectionChanged,this,[=]{updateActions(active());});
    connect(view->model(),&QAbstractItemModel::modelReset,this,[=]{updateActions(none);});
    connect(open,&QPushButton::clicked,this,[this,active]{reveal(active());});
    if (show) connect(show,&QPushButton::clicked,this,[this,active]{showItem(active());});
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view,&QWidget::customContextMenuRequested,this,[this,view,node](QPoint pos){
        auto index=view->indexAt(pos);
        if (!index.isValid()) return;
        if (view->selectionModel()->isSelected(index) && !singleSelection(view).isValid()) return;
        view->setCurrentIndex(index);
        locationMenu(node(index),view->viewport()->mapToGlobal(pos));
    });
    return result;
}

QWidget *Window::allItems() {
    auto page=new QWidget;
    auto layout=new QVBoxLayout(page);
    layout->setContentsMargins(0,0,0,0);layout->setSpacing(10);
    auto filters=new QHBoxLayout;
    filters->setSpacing(10);
    search=new QLineEdit;
    search->setObjectName("search");
    search->setPlaceholderText("Name, terms or *.mkv…");
    search->setMinimumWidth(194);
    search->setMaxLength(512);
    search->setAccessibleName("Search by name");
    search->setToolTip("Match all terms in a name, in any order. Use quotes for an exact phrase.\n"
                       "Patterns match the whole name. * matches any text and ? matches one character.");
    search->setAccessibleDescription(search->toolTip());
    search->setClearButtonEnabled(true);
    search->addAction(icon(Symbol::Search,&Palette::muted),QLineEdit::LeadingPosition);
    filters->addWidget(search,1);
    kind=new QComboBox;
    kind->setObjectName("kind");
    kind->setAccessibleName("Item type");
    kind->addItems({"All types","Files","Directories"});
    kind->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    filters->addWidget(kind);
    volume=new MountChoice;
    volume->setObjectName("volumes");
    volume->setAccessibleName("Drive and mount");
    volume->setMinimumWidth(138);
    volume->setMaximumWidth(246);
    volume->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    volume->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    volume->setMinimumContentsLength(20);
    filters->addWidget(volume);
    filterButton=button("Filters","filters",Symbol::Filter,&Palette::link);
    filterButton->setToolTip("Filter by allocated or apparent size, extension, modification date, hidden items or snapshots.");
    filters->addWidget(filterButton);
    auto collapse=button("Collapse all","collapseItems",Symbol::Layers,&Palette::drive);
    filters->addWidget(collapse);
    layout->addLayout(filters);
    auto applied=new QHBoxLayout;
    filterSummary=new StatusLabel;
    filterSummary->setObjectName("filterSummary");
    filterSummary->setTextFormat(Qt::PlainText);
    filterSummary->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    applied->addWidget(filterSummary,1);
    clearFilters=new QPushButton("Clear all");
    clearFilters->setObjectName("clearFilters");
    clearFilters->setToolTip("Clear the search, type, drive and advanced filters.");
    applied->addWidget(clearFilters);
    layout->addLayout(applied);
    filterSummary->hide();
    clearFilters->hide();
    connect(filterButton,&QPushButton::clicked,this,[this]{
        if (!report || progress) return;
        const auto current=report;
        auto next=editFilters(this,*current,itemFilter());
        if (!next || report!=current || progress) return;
        setItemFilter(*next);
        filter();
    });
    connect(clearFilters,&QPushButton::clicked,this,[this]{
        QSignalBlocker names(search),mounts(volume);
        search->clear();
        volume->setCurrentIndex(0);
        setItemFilter(ItemModel::All);
        filter();
        search->setFocus();
    });

    auto view=new ItemsView;
    items=view;
    items->setObjectName("items");
    items->setAccessibleName("Items grouped by folder");
    model=new ItemModel(items);
    view->setSizeModel(model);
    auto header=items->header();
    header->setSectionResizeMode(ItemModel::Location,QHeaderView::Stretch);
    header->resizeSection(ItemModel::Drive,156);
    header->resizeSection(ItemModel::Type,125);
    header->resizeSection(ItemModel::Size,122);
    header->resizeSection(ItemModel::Apparent,122);
    connect(collapse,&QPushButton::clicked,this,[this]{
        items->collapseAll();
        items->scrollToTop();
    });
    layout->addWidget(items,1);
    layout->addWidget(itemTotalBar());
    layout->addWidget(itemActions(items));
    connect(model,&QAbstractItemModel::modelReset,this,[this,collapse]{
        const auto [type,category,criteria]=itemFilter();
        const bool searching=!search->text().trimmed().isEmpty() || criteria.active();
        const bool flat=type==ItemModel::Files || criteria.active();
        items->setRootIsDecorated(!flat);
        items->setAccessibleName(flat?"Matching items":"Items grouped by folder");
        collapse->setVisible(!category.active() && !criteria.active());
        collapse->setEnabled(!flat && model->rowCount()>0);
        uint64_t count=model->rowCount();
        if (!searching && !category.active() && report && model->rowCount()>0) {
            const int mount=selectedMount();
            const Totals &totals=mount<0?(driveScope?driveScope->summary.counts:report->total):report->perVolume[mount];
            auto files=totals.files,dirs=totals.dirs;
            for (size_t i=0;i<report->perVolume.size();++i) {
                if (driveScope && !driveScope->includes(i)) continue;
                if (mount>=0 && int(i)!=mount) continue;
                files-=report->perVolume[i].hiddenFiles;
                dirs-=report->perVolume[i].hiddenDirs;
            }
            count=type==ItemModel::Files?files:type==ItemModel::Directories?dirs:files+dirs;
        }
        matches->setText(number(count)+(searching?(count==1?" result":" results"):(count==1?" item":" items")));
        matches->setToolTip(condensedView()?"Search and browsing cover retained rows only. See Scan details."
                            :category.active()?"Matching files, with hard links counted once."
                            :flat?"Each matching item is listed separately."
                            :searching?"Matches inside a matching folder are grouped under it."
                                     :"Includes items inside collapsed folders.");
    });
    debounce.setSingleShot(true);
    connect(search,&QLineEdit::textChanged,this,[this]{
        cancelSearch();
        if (search->text().isEmpty()) filter();
        else {
            debounce.start(220);
            totalsPending=true;
            refreshItemTotals();
        }
    });
    connect(&debounce,&QTimer::timeout,this,&Window::filter);
    connect(kind,&QComboBox::currentIndexChanged,this,[this](int index){
        if (index>=0 && index<=ItemModel::Directories) {
            if (index==ItemModel::Directories) advanced.extensions.clear();
            setItemFilter({index,{},advanced});
        }
        filter();
    });
    connect(volume,&QComboBox::currentIndexChanged,this,&Window::filter);
    return page;
}

QPushButton *Window::settingsButton() {
    auto gear=button({},"settings",Symbol::Settings,&Palette::secondary);
    gear->setFixedSize(41,41);
    gear->setIconSize({21,21});
    gear->setAccessibleName("Settings");
    auto menu=new QMenu(gear);
    menu->setObjectName("progressMenu");
    gear->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(gear,&QWidget::customContextMenuRequested,menu,[gear,menu](QPoint point){
        menu->popup(gear->mapToGlobal(point));
    });
    profileAction=menu->addAction(icon(Symbol::Gauge,&Palette::link),QString());
    profileAction->setObjectName("scanProfile");
    connect(profileButton,&QPushButton::clicked,profileAction,&QAction::trigger);
    connect(profileAction,&QAction::triggered,this,[this]{
        if (progress || authorizing) return;
        notify({});
        auto choice=chooseProfile(this,choices.profile);
        if (!choice) return;
        auto next=choices;
        next.profile=*choice;
        bool saved=saveSettings(next);
        applySettings();
        if (!saved) notify("Couldn’t save the profile. This choice applies only to this window.");
        else notify(profileName(choices.profile.mode)+" selected for the next scan.");
    });
    menu->addSeparator();
    menu->addAction("Scan progress")->setEnabled(false);
    auto group=new QActionGroup(menu);
    const auto args=QApplication::arguments();
    for (size_t i=0;i<indicators.size();++i) {
        const auto &indicator=indicators[i];
        auto action=menu->addAction(indicator.title);
        action->setObjectName(indicator.id);
        action->setData(int(i));
        action->setCheckable(true);
        group->addAction(action);
        if (args.contains(QString("--progress=")+indicator.id)) choices.indicator=Indicator(i);
    }
    connect(group,&QActionGroup::triggered,this,[this](QAction *choice){
        auto next=choices;
        next.indicator=Indicator(choice->data().toInt());
        const bool saved=saveSettings(next,true);
        applyIndicator();
        if (!saved) {
            const QString message="Couldn’t save the scan animation. This choice applies only to this window.";
            settings->setToolTip(message);
            QToolTip::showText(settings->mapToGlobal(settings->rect().bottomRight()),message,settings);
        }
    });
    connect(gear,&QPushButton::clicked,this,[this]{
        if (progress || authorizing) return;
        notify({});
        auto edit=editSettings(this,choices,desktop,setup,[this]{return !adminButton->isHidden();},
                               !preferences || preferences->writable(),activeScale);
        checkHelper();
        if (!edit) return;
        const bool resize=activeScale!=edit->values.scale;
        const bool refreshRanks=choices.rankCount!=edit->values.rankCount || choices.sizes!=edit->values.sizes;
        const bool saved=saveSettings(edit->values,edit->explicitAnimation);
        applySettings();
        if (refreshRanks) showRanks();
        if (!saved) notify("Couldn’t save preferences. Changes apply only to this window.");
        else if (!choices.remember) notify("Preferences are off. Changes apply only to this window.");
        else if (resize) notify("Settings saved. The new interface size takes effect next launch.");
        else notify("Settings saved.");
    });
    return gear;
}

bool Window::saveSettings(Settings next,bool explicitAnimation) {
    const bool saved=!preferences || preferences->save(choices,next,explicitAnimation);
    choices=next;
    return saved;
}

void Window::applyIndicator() {
    settings->findChild<QAction*>(indicators[size_t(choices.indicator)].id)->setChecked(true);
    const bool classic=choices.indicator==Indicator::Classic;
    if (!classic) dial->setIndicator(choices.indicator);
    dial->setVisible(!classic);
    scanMark->setVisible(classic);
    barArea->setVisible(classic && !choices.reducedMotion);
}

void Window::applySettings() {
    const auto name=profileName(choices.profile.mode);
    profileButton->setText(name);
    profileButton->setAccessibleName("Scan profile · "+name);
    profileButton->setToolTip("Choose scan profile\n"+profileSummary(choices.profile));
    profileAction->setText("Scan profile  ·  "+name+"…");
    credit->setReducedMotion(choices.reducedMotion);
    updates->setReducedMotion(choices.reducedMotion);
    applyIndicator();
    QSignalBlocker block(rankLimit);
    rankLimit->setCurrentIndex(std::find(Settings::limits.begin(),Settings::limits.end(),choices.rankCount)
                               -Settings::limits.begin());
    if (!choices.percentages && treeModel->sortColumn()==TreeModel::Share)
        treeModel->sort(treeModel->sizeColumn(treeModel->sortMetric()),
                        treeModel->isAscending()?Qt::AscendingOrder:Qt::DescendingOrder);
    tree->setColumnHidden(TreeModel::Share,!choices.percentages);
    treeModel->format=model->format=summary->format=choices.sizes;
    refreshItemTotals();
    dashboard->setFormat(choices.sizes);
    storageMap->setFormat(choices.sizes);
    typeView->setFormat(choices.sizes);
    changeView->setFormat(choices.sizes);
    tree->viewport()->update();
    items->viewport()->update();
    if (report) summary->set(driveScope?driveScope->summary:report->summary());
    updateOptions();
}

void Window::setProfileEnabled(bool enabled) {
    updates->setBusy(!enabled);
    profileButton->setEnabled(enabled);
    profileAction->setEnabled(enabled);
    helperNotice->setEnabled(enabled);
    // Only the indicator can change during a scan. Settings affecting the
    // worker, privacy and power locks are edited between scans.
    settings->setMenu(enabled?nullptr:settings->findChild<QMenu*>("progressMenu"));
    settings->setToolTip(enabled?"Settings · Admin helper setup is under About\nRight-click for quick choices":"Scan progress style");
}

QWidget *Window::readyPage() {
    auto panel=new RooftopPanel;
    panel->setObjectName("card");
    // Keep scan controls centred when an update appears or disappears.
    auto grid=new QGridLayout(panel);
    grid->setSpacing(0);
    grid->setRowStretch(0,1);
    grid->setRowStretch(2,1);
    auto layout=new QVBoxLayout;
    grid->addLayout(layout,1,0);
    layout->setAlignment(Qt::AlignCenter);
    layout->setSpacing(0);
    auto gap=[layout](int height){
        layout->addSpacerItem(new QSpacerItem(0,height,QSizePolicy::Minimum,QSizePolicy::Maximum));
    };
    readyMark=picture({},72);
    layout->addWidget(readyMark,0,Qt::AlignCenter);
    gap(16);
    layout->addWidget(label("Ready to scan","readyTitle"),0,Qt::AlignCenter);
    gap(10);
    readyScope=label({},"readyScope");
    layout->addWidget(readyScope,0,Qt::AlignCenter);
    gap(5);
    layout->addWidget(label("Use Scan target to choose drives, mounts, Home or a folder.","subtle"),0,Qt::AlignCenter);
    gap(22);
    readyOptions=new QHBoxLayout;
    readyOptions->setAlignment(Qt::AlignCenter);
    readyOptions->setSpacing(25);
    layout->addLayout(readyOptions);
    gap(23);
    readyActions=new QHBoxLayout;
    readyActions->setAlignment(Qt::AlignCenter);
    readyActions->setSpacing(12);
    profileButton=button({},"profile",Symbol::Gauge,&Palette::link);
    readyActions->addWidget(profileButton);
    layout->addLayout(readyActions);
    layout->addSpacing(8);
    backButton=button("Back to results","backToResults",Symbol::Back,&Palette::link);
    layout->addWidget(backButton,0,Qt::AlignHCenter);
    layout->addSpacing(6);
    connect(backButton,&QPushButton::clicked,this,[this]{
        if (progress || authorizing || !atHome || !report) return;
        notify({});
        setReady(false);
        resetControls();
        tabs->setFocus();
    });
    helperNotice=new HelperNotice;
    grid->addWidget(helperNotice,2,0,Qt::AlignCenter);
    connect(helperNotice->review,&QPushButton::clicked,this,[this]{
        if (!atHome || progress || authorizing || helperNotice->isHidden() || helperNotice->review->isHidden()) return;
        notify({});
        setup.install(this,true);
        checkHelper();
    });
    return panel;
}

void Window::setReady(bool ready) {
    // Use the same controls on the start screen and in the results toolbar.
    // Moving a control never changes its selection or emits a toggle.
    atHome=ready;
    if (ready) driveButton->hide();
    auto moveControl=[ready](QWidget *control,QHBoxLayout *setup,QHBoxLayout *results){
        (ready?results:setup)->removeWidget(control);
        (ready?setup:results)->addWidget(control);
        control->show();
    };
    moveControl(external,readyOptions,nav);
    moveControl(snapshots,readyOptions,snapshotSlot);
    moveControl(targetButton,readyActions,nav);
    moveControl(scanButton,readyActions,nav);
    moveControl(settings,readyActions,nav);
    tabs->setVisible(!ready);
    homeButton->setVisible(!ready);
    summary->setVisible(!ready);
    detailsButton->setVisible(!ready);
    if (ready) {
        pages->setCurrentIndex(Ready);
        scopeLabel->hide();
    } else {
        helperNotice->leaveHome();
        readyScope->clear();
        readyScope->setToolTip({});
    }
}

void Window::notify(const QString &text) {
    noticeTimer.stop();
    if (text.isEmpty()) {
        scanNotice->hide();
        return;
    }
    scanNotice->setText(text);
    scanNotice->show();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (QAccessible::isActive()) {
        QAccessibleAnnouncementEvent announcement(scanNotice,text);
        QAccessible::updateAccessibility(&announcement);
    }
#endif
    noticeTimer.start(3000);
}

void Window::updateOptions() {
    const bool admin=adminButton->isChecked();
    adminButton->setIcon(icon(Symbol::Shield,admin?&Palette::gold:&Palette::link));
    adminButton->setToolTip(administrator?(standard?
        "Turn off Admin mode to clear protected results and restore the previous standard scan.":
        "Turn off Admin mode to clear protected results and switch to standard mode."):
        admin?"Use standard permissions for the next scan.":
              "Use administrator permissions for the next scan. Authentication is requested when you start.");
    QString hint=admin?"Request authorization and start an administrator scan":"Start a standard scan";
    if (report && (scannedSnapshots!=snapshots->isChecked() || active.external!=external->isChecked() ||
        administrator!=admin || scannedProfile.mode!=choices.profile.mode || scannedProfile.pacing()!=choices.profile.pacing()))
        hint+=".\nYour changes apply to the next scan. The displayed results are unchanged.";
    scanButton->setToolTip(hint);
    if (report && !atHome) return;
    brand->setAdminBadge(admin?"Admin selected":"");
    theme::tone(status,{});
    status->setText(admin?"Admin mode  ·  Authentication required at start":"Standard mode");
    status->setToolTip(status->text());
    if (atHome) updateToolbar();
    else {
        const auto drives=external->isChecked()?"internal and external drives":"internal drives";
        scopeLabel->setText(QString("Select Start scan to see %1 results for %2.")
                            .arg(admin?"administrator":"standard",drives));
        scopeLabel->setToolTip({});
        scopeLabel->show();
    }
}

void Window::changeMode(bool admin) {
    if (admin && adminButton->isHidden()) {
        QSignalBlocker block(adminButton);
        adminButton->setChecked(false);
        return;
    }
    if (administrator && !admin) {
        restoreStandard();
        notify(report?"Previous standard results restored.":"Standard mode selected. Admin results cleared.");
        checkHelper();
        return;
    }
    updateOptions();
    if (admin) notify(QString("Select %1 to authenticate.").arg(scanButton->text()));
    else notify("Standard mode selected.");
}

void Window::updateProgress() {
    if (!progress) return;
    const auto sample=progress->activity();
    const auto stage=progress->stage.load();
    const bool paused=progress->isPaused(), stopping=worker.get_stop_token().stop_requested();
    summary->set(sample.summary);
    activity->present(sample,stage,elapsed.elapsed(),paused,stopping);
    const auto quiet=activity->quietMs()/1000;
    message->setText(stopping?"Stopping scan…":
        paused?"Scan paused":
        quiet>=5?QString("Counts unchanged for %1 s").arg(quiet):
        stage==Progress::Discovering?"Preparing scan…":
        stage==Progress::Ranking?"Ranking items by size…":
        stage==Progress::Comparing?"Comparing scans…":
        stage==Progress::Transferring?"Receiving scan results…":
        stage==Progress::Compacting?"Condensing item list…":
        stage==Progress::Restoring?"Preparing results…":
        "Scanning files and folders…");
    scanScope->setText(stopping?"Waiting for the current operation to finish.":
        quiet>=5?"Still scanning. You can pause or stop.":
        administrator?"Administrator scan  ·  Names and sizes only":"Standard scan  ·  Names and sizes only");
}

QWidget *Window::busyPage() {
    auto panel=new QFrame;
    panel->setObjectName("card");
    auto outer=new QVBoxLayout(panel);
    outer->setContentsMargins(24,12,24,14);
    outer->setSpacing(3);
    auto band=new QWidget;
    band->setMaximumWidth(940);
    auto columns=new QHBoxLayout(band);
    columns->setContentsMargins(0,0,0,0);
    columns->setSpacing(24);
    auto layout=new QVBoxLayout;
    layout->setAlignment(Qt::AlignCenter);
    layout->setSpacing(0);
    columns->addLayout(layout,4);
    auto divider=new QFrame;
    divider->setFixedWidth(1);
    divider->setMaximumHeight(244);
    divider->setObjectName("divider");
    columns->addWidget(divider);
    activity=new ActivityPanel;
    activity->setMaximumHeight(254);
    columns->addWidget(activity,5);
    auto centered=new QHBoxLayout;
    centered->setSpacing(0);
    centered->addStretch();
    centered->addWidget(band,1);
    centered->addStretch();
    outer->addLayout(centered,1);
    dial=new ScanDial;
    dial->hide();
    layout->addWidget(dial,0,Qt::AlignHCenter);
    scanMark=new QLabel;
    scanMark->setObjectName("scanMark");
    layout->addWidget(scanMark,0,Qt::AlignCenter);
    layout->addSpacing(10);
    message=label("Preparing scan…","heading");
    layout->addWidget(message,0,Qt::AlignCenter);
    layout->addSpacing(6);
    scanScope=label({},"subtle");
    layout->addWidget(scanScope,0,Qt::AlignCenter);
    barArea=new QWidget;
    auto barLayout=new QVBoxLayout(barArea);
    barLayout->setContentsMargins(0,20,0,0);
    busy=new QProgressBar;
    busy->setRange(0,0);busy->setFixedSize(300,6);busy->setTextVisible(false);
    busy->setAccessibleName("Scan in progress");
    barLayout->addWidget(busy);
    layout->addWidget(barArea,0,Qt::AlignCenter);
    layout->addSpacing(14);
    pauseButton=new QPushButton("Pause");
    pauseButton->setCursor(Qt::PointingHandCursor);
    pauseButton->setObjectName("pause");
    pauseButton->setMinimumWidth(120);
    connect(pauseButton,&QPushButton::clicked,this,[this]{
        if (!progress) return;
        bool pause=!progress->isPaused();
        progress->setPaused(pause);
        dial->setRunning(!pause);
        pauseButton->setText(pause?"Resume":"Pause");
        busy->setRange(0,pause?1:0);
        if (pause) refresh.stop();
        else refresh.start();
        updateProgress();
    });
    layout->addWidget(pauseButton,0,Qt::AlignCenter);
    outer->addSpacing(10);
    powerStatus=label({},"subtle");
    powerStatus->setAccessibleName("Power management");
    powerStatus->setToolTip("System locks cover sleep, shutdown and restart. Some desktops close windows first.\n"
        "If Plasma prompts, choose Cancel Logout. Forced actions and system policy can override these requests.");
    outer->addWidget(powerStatus,0,Qt::AlignCenter);
    outer->addWidget(label("Wait until the scan ends before sleeping, restarting or shutting down.","subtle"),
                      0,Qt::AlignCenter);
    return panel;
}

void Window::checkHelper() {
    if (authorizing) return;
    if (atHome) helperNotice->refresh(setup);
    if (administrator) return;
    // The service exits after every scan. Ask the bus what it can start
    // without activating the helper or requesting authentication.
    const auto sequence=++helperQuery;
    auto query=QDBusMessage::createMethodCall("org.freedesktop.DBus","/org/freedesktop/DBus",
                                             "org.freedesktop.DBus","ListActivatableNames");
    query.setAutoStartService(false);
    auto *pending=new QDBusPendingCallWatcher(systemCall(query),this);
    connect(pending,&QDBusPendingCallWatcher::finished,this,[this,pending,sequence]{
        pending->deleteLater();
        if (sequence!=helperQuery) return;
        const auto services=pending->reply().arguments().value(0).toStringList();
        const bool available=!pending->isError() && services.contains(admin::service);
        adminButton->setVisible(available);
        if (!available && adminButton->isChecked()) {
            adminButton->setChecked(false);
            notify("Admin helper unavailable. Standard mode selected.");
        }
    });
}

void Window::pickTarget() {
    if (progress || authorizing) return;
    notify({});
    const bool admin=adminButton->isChecked();
    auto choice=chooseTarget(this,provider,{active.target,external->isChecked()},admin,administrator?report:nullptr);
    // A helper discovery reply can arrive while the dialog is open.
    if (choice && admin==adminButton->isChecked()) requestScan(std::move(*choice));
}

void Window::requestScan(Selection selection) {
    if (progress || authorizing) return;
    notify({});
    savedExternal=external->isChecked();
    pendingTarget=std::move(selection);
    {
        QSignalBlocker block(external);
        external->setChecked(pendingTarget.external);
    }
    if (adminButton->isChecked()) requestAdmin();
    else {
        startScan({},{});
        checkHelper();
    }
}

void Window::restoreTarget() {
    pendingTarget=active;
    QSignalBlocker drives(external);
    external->setChecked(savedExternal);
}

void Window::showScope(const Selection &choice) {
    const bool all=choice.target.all();
    summary->setTargeted(!all || (driveScope && driveScope->splitDrive));
    external->setVisible(all);
    scopeLabel->setVisible(!atHome && !all);
    scopeLabel->setText(all?QString():scopeName(choice));
    scopeLabel->setToolTip(scopeLabel->text());
    updateToolbar();
}

void Window::requestAdmin() {
    if (progress || authorizing || adminButton->isHidden()) return;
    QByteArray payload;
    if (!pendingTarget.target.all()) {
        try {payload=QByteArray::fromStdString(pendingTarget.target.encode());}
        catch (const TargetError &e) {
            restoreTarget();
            QMessageBox::information(this,"Scan target unavailable",display(e.what()));
            return;
        }
    }
    // Authentication belongs to the system agent. Keep the current results
    // intact unless the service returns a new, private scan channel.
    authorizing=true;
    setProfileEnabled(false);
    ++helperQuery;
    for (auto b:{adminButton,scanButton,detailsButton,targetButton,homeButton,backButton,driveButton}) b->setEnabled(false);
    external->setEnabled(false);
    snapshots->setEnabled(false);
    if (!setup.allowsScope) return authorizeAdmin(payload);
    adminButton->setText("Checking helper…");
    readAsync<ReadQueue::Storage>(this,[check=setup.allowsScope,choice=pendingTarget]{
        return check(choice.target,choice.external);
    },[this,payload](bool allowed){
        if (allowed && isVisible()) return authorizeAdmin(payload);
        authorizing=false;
        adminButton->setText("Admin mode");
        restoreTarget();
        resetControls();
        if (isVisible()) QMessageBox::information(this,"Admin helper update required",
            "DiskLens can’t confirm that the installed helper will respect this storage selection. "
            "Update the helper in Settings → About before scanning as administrator. "
            "Your results are unchanged.");
    });
}

void Window::authorizeAdmin(const QByteArray &payload) {
    adminButton->setText("Authorizing…");
    // The original methods stay available on earlier helpers. Never retry
    // a rejected profile with different pacing or a wider set of targets.
    const auto pacing=choices.profile.pacing();
    const bool profiled=pacing!=Pacing{};
    QString method=payload.isEmpty()?"Scan":"ScanTarget";
    if (profiled) method+="Profile";
    auto request=QDBusMessage::createMethodCall(admin::service,admin::path,admin::service,method);
    request<<external->isChecked();
    if (profiled) request<<pacing.niceLevel<<pacing.breakMs;
    if (!payload.isEmpty()) request<<payload;
    request.setInteractiveAuthorizationAllowed(true);
    auto *pending=new QDBusPendingCallWatcher(systemCall(request),this);
    connect(pending,&QDBusPendingCallWatcher::finished,this,[this,pending,profiled]{
        const auto args=pending->reply().arguments();
        const auto failure=pending->error();
        pending->deleteLater();
        authorizing=false;
        adminButton->setText("Admin mode");
        auto feed=args.value(0).value<QDBusUnixFileDescriptor>();
        auto control=args.value(1).value<QDBusUnixFileDescriptor>();
        if (!failure.isValid() && args.size()==2 && feed.isValid() && control.isValid()) {
            startScan(feed,control);
            return;
        }
        // Roll back any picker-only changes, preserving the options staged
        // before Start and the last completed report for a manual retry.
        const bool targeted=!pendingTarget.target.all();
        restoreTarget();
        resetControls();
        QString explanation;
        if (failure.type()==QDBusError::AccessDenied)
            explanation="The administrator scan request was cancelled or denied. Your results are unchanged.";
        else if (failure.type()==QDBusError::UnknownMethod && profiled)
            explanation="This profile requires disklens-admin 0.6.0alpha5 or newer. "
                        "Select Balanced or update the helper in Settings → About. Your results are unchanged.";
        else if (failure.type()==QDBusError::UnknownMethod && targeted)
            explanation="Selected targets require the 0.6.0alpha1 admin helper or newer. "
                        "Update the helper in Settings → About. Your results are unchanged.";
        else if (failure.type()==QDBusError::ServiceUnknown) {
            if (!administrator) {
                adminButton->setChecked(false);
                adminButton->hide();
            }
            explanation="The DiskLens admin helper is no longer available. Your results are unchanged.";
        } else
            explanation="Could not contact the DiskLens admin helper. Check the system service and your desktop’s "
                        "polkit authentication agent. Your results are unchanged.";
        QMessageBox::information(this,"Administrator scan unavailable",explanation);
    });
}

ItemRows Window::clearReport() {
    cancelSearch();
    driveScope.reset();
    driveCount=0;
    driveButton->hide();
    driveButton->setText("Drives");
    driveButton->setToolTip({});
    driveButton->setAccessibleName({});
    QToolTip::hideText();
    auto previous=std::move(report); // keep raw model data alive through both resets
    QSignalBlocker blockQuery(search),blockVolume(volume),blockKind(kind);
    search->setText({}); // also forget undo history, including protected names
    volume->clear();
    setItemFilter(ItemModel::All);
    treeModel->setReport(nullptr);
    storageMap->setReport(nullptr,choices.sizes);
    typeView->setReport(nullptr,choices.sizes);
    changeView->setReport(nullptr,nullptr);
    comparison.reset();
    dashboard->setReport(nullptr,choices.sizes);
    auto rows=model->setReport(nullptr,{},false);
    for (auto list:{&folders,&files})
        for (unsigned i=0;i<maxRanks;++i) {
            auto rank=(*list)[i];
            rank->fill(nullptr,none,0);
            rank->setVisible(i==0);
        }
    rankScope->hide();
    rankScope->setCurrentIndex(0);
    rankMetric->setEnabled(false);
    rankMetric->setCurrentIndex(0);
    rankMetric->setToolTip({});
    rankMetric->setAccessibleDescription({});
    directoryMode->setEnabled(false);
    directoryMode->setCurrentIndex(int(DirectoryMode::Overall));
    directoryMode->setToolTip({});
    directoryMode->setAccessibleDescription({});
    rankNote->clear();
    rankNote->setProperty("compactText",{});
    theme::tone(rankNote,{});
    rankNote->setToolTip({});
    summary->clear();
    resultStatus.clear();
    resultTone.clear();
    error.clear();
    unknown=0;
    return rows;
}

void Window::rememberView(Navigation &view,bool sameReport) {
    view.driveScope=driveScope;
    view.remember(*report,tree,static_cast<ResultsView*>(tree)->expandedNodes,
                  items,static_cast<ResultsView*>(items)->expandedNodes,sameReport,
                  storageMap->parentId(),storageMap->currentId());
    view.mapHistory=storageMap->history();
    view.fileSelection=typeView->selection();
    view.changes=changeView->selection();
    view.expandedDrive=dashboard->expandedDrive();
    view.query=search->text();
    view.filter=itemFilter();
    view.ascending=model->isAscending();
    view.all.sortColumn=model->chosenColumn();
    view.drives.sortColumn=treeModel->chosenColumn();
    view.itemMetric=model->sortMetric();
    view.treeMetric=treeModel->sortMetric();
    view.treeAscending=treeModel->isAscending();
    view.rankMetric=rankMetric->currentIndex()==1?SizeMetric::Apparent:SizeMetric::Allocated;
    view.history=rankScope->currentIndex()==1;
    view.directoryMode=DirectoryMode(directoryMode->currentIndex());
    const auto mount=selectedMount();
    if (sameReport) view.volume=mount;
    else if (mount>=0) view.mount=report->volumes.at(mount);
}

void Window::keepStandard() {
    // Only run after approval. A cancelled prompt never disturbs the view.
    if (!error.isEmpty()) {
        clearReport();
        return;
    }
    standard=std::make_unique<StandardView>();
    standard->report=report;
    standard->comparison=comparison;
    standard->selection=active;
    standard->profile=scannedProfile;
    standard->snapshots=scannedSnapshots;
    standard->unknown=unknown;
    standard->status=resultStatus;
    standard->tone=resultTone;
    standard->tab=tabs->currentIndex();
    standard->searching=retrySearch;
    rememberView(standard->view,true);
    standard->view.rows=clearReport();
}

void Window::restoreStandard() {
    // Neither an admin index nor an admin-only target belongs to a standard scan.
    clearReport();
    administrator=false;
    active=pendingTarget={};
    if (!standard) {
        resetControls();
        return;
    }
    auto prior=std::move(standard);
    report=std::move(prior->report);
    comparison=std::move(prior->comparison);
    active=pendingTarget=std::move(prior->selection);
    scannedProfile=prior->profile;
    scannedSnapshots=prior->snapshots;
    unknown=prior->unknown;
    resultStatus=prior->status;
    resultTone=prior->tone;
    if (!active.target.all()) {
        QSignalBlocker block(external);
        external->setChecked(active.external);
    }
    tabs->setCurrentIndex(prior->tab);
    displayReport(prior->view);
    if (prior->searching) filter();
}

void Window::startScan(QDBusUnixFileDescriptor feed,QDBusUnixFileDescriptor control) {
    if (progress || authorizing) return;
    setProfileEnabled(false);
    retrySearch=debounce.isActive() || matches->text()=="Searching…";
    cancelSearch();
    auto navigation=std::make_shared<Navigation>();
    if (report && !administrator && feed.isValid()) keepStandard();
    else if (report && pendingTarget.target==active.target) rememberView(*navigation,false);
    // Preserve only this mode's preceding result until the worker has
    // copied its compact reference. keepStandard() isolated the other mode.
    auto next=std::make_shared<Comparison>();
    auto before=error.isEmpty()?report:nullptr;
    if (before && comparison) next->previousTime=comparison->currentTime;
    const Comparison::Context prior{administrator,active.external,unknown};
    if (before && active.external!=pendingTarget.external) {
        next->state=Comparison::OptionsChanged;
        before.reset();
    }
    administrator=feed.isValid();
    if (atHome) setReady(false);
    driveButton->hide();
    // Avoid exposing the full target path in a second label or tooltip
    // while the live folder is hidden. Restore the exact scope on results.
    const bool all=pendingTarget.target.all();
    summary->setTargeted(!all);
    external->setVisible(all);
    scopeLabel->hide();
    scopeLabel->clear();
    scopeLabel->setToolTip({});
    updateToolbar();
    // Only a successful helper response changes the mode. A cancelled
    // prompt leaves the existing report and its indicator intact.
    brand->setAdminBadge(administrator?"Admin scan":"");
    activity->begin(administrator,choices.sizes,choices.hideFolders);
    const auto mark=administrator?icon(Symbol::Admin,&Palette::gold):QApplication::windowIcon();
    dial->beginScan(mark,administrator,choices.reducedMotion);
    scanMark->setPixmap(mark.pixmap(QSize(64,64),devicePixelRatioF()));
    scanScope->setText(administrator?"Administrator scan  ·  Names and sizes only"
                                    :"Standard scan  ·  Names and sizes only");
    busy->setStyleSheet(administrator?"QProgressBar::chunk { background:"+colors.gold.name()+"; }":"");
    adminButton->setEnabled(false);
    homeButton->setEnabled(false);
    backButton->setEnabled(false);
    // Keep the prior view intact behind the busy page for a focused scan.
    if (report && pendingTarget.target.all() && active.target.all()) clearReport();
    pages->setCurrentIndex(Scanning);
    tabs->setEnabled(false);
    external->setEnabled(false);
    snapshots->setEnabled(false);
    detailsButton->setEnabled(false);
    targetButton->setEnabled(false);
    scanButton->setEnabled(true);
    scanButton->setText("Stop");
    scanButton->setToolTip(report?"Stop scanning and return to the previous results":"Stop scanning and show partial results");
    scanButton->setIcon(icon(Symbol::Stop,&Palette::page));
    theme::tone(status,{});
    const auto count=pendingTarget.target.mounts.size();
    const QString scope=all?scopeName(pendingTarget):!pendingTarget.target.folder.empty()?"Selected folder":
                        count==1?"Selected mount":QString("%1 selected mounts").arg(count);
    status->setText((administrator?QString("Admin scan  ·  "):QString())+
                    profileName(choices.profile.mode)+"  ·  "+scope);
    status->setToolTip(status->text());
    summary->clear();
    message->setText("Preparing scan…");
    elapsed.start();
    busy->setRange(0,0);
    pauseButton->setEnabled(true);
    pauseButton->setText("Pause");
    refresh.start(250);
    progress=std::make_shared<Progress>();
    inhibitors=std::make_unique<ScanInhibitors>(systemCall,powerStatus,choices,[this]{warnBeforeClose(true);});
    progress->includeSnapshots=snapshots->isChecked();
    progress->pacing=choices.profile.pacing();
    progress->target=pendingTarget.target;
    const bool include=pendingTarget.external;
    worker=std::jthread([this,p=progress,include,feed,control,navigation,next,prior,
                         before=std::move(before)](std::stop_token stop) mutable {
        lowerWorkerPriority(p->pacing);
        std::shared_ptr<Report> result;
        QString problem;
        unsigned unidentified=0;
        try {
            if (feed.isValid()) {
                result=std::make_shared<Report>(admin::receive({feed.fileDescriptor(),control.fileDescriptor()},include,*p,stop,unidentified));
                // Never delay the helper handshake or change its transfer limit.
                if (before && !result->stopped) next->capture(*before,prior,*p,stop);
                before.reset();
                // Keep the helper protocol compatible. Supplement only mounts
                // still identifiable from the unprivileged local inventory.
                if (!stop.stop_requested() && !result->volumes.empty()) {
                    try {
                        const auto local=discover();
                        for (auto &v:result->volumes) {
                            auto match=std::ranges::find_if(local.volumes,[&](const Volume &m){
                                return m.id==v.id && m.drive==v.drive && MountRef(m)==MountRef(v);
                            });
                            if (match==local.volumes.end()) continue;
                            v.blockDevice=match->blockDevice;
                            v.hardware=match->hardware;
                        }
                    } catch (const std::runtime_error &) {
                        // Missing device metadata never invalidates a scan.
                    }
                }
            } else {
                if (before) {
                    const auto reserved=next->capture(*before,prior,*p,stop);
                    p->budget-=std::min(reserved,p->budget/2);
                    before.reset();
                }
                auto devices=provider();
                unidentified=p->target.all()?devices.unidentified:0;
                result=std::make_shared<Report>(scan(devices,include,*p,stop,Desktop::homePath()));
            }
            next->compare(*result,{feed.isValid(),include,unidentified},*p,stop);
            p->enter(Progress::Restoring);
            navigation->resolve(*result,stop);
            if (stop.stop_requested() && !result->stopped) {
                result->discardIndex();
                *navigation={};
            }
        } catch (const std::bad_alloc &) {
            problem="Not enough memory to finish this scan.";
        } catch (const std::exception &e) {
            problem=display(e.what());
        }
        QMetaObject::invokeMethod(this,[this,result,unidentified,problem,navigation,next]{
            finish(result,unidentified,problem,*navigation,next);
        },Qt::QueuedConnection);
    });
}

void Window::finish(std::shared_ptr<Report> result, unsigned unidentified, QString problem,
                    Navigation &navigation,std::shared_ptr<Comparison> next) {
    inhibitors.reset();
    if (closeNotice) closeNotice->reject();
    refresh.stop();
    activity->clear();
    dial->setRunning(false);
    busy->setRange(0,1);
    progress.reset();
    if (report && (worker.get_stop_token().stop_requested() || !problem.isEmpty() || !result || result->stopped)) {
        restoreTarget();
        resetControls();
        if (retrySearch) filter();
        if (!problem.isEmpty() && !worker.get_stop_token().stop_requested())
            QMessageBox::information(this,"Scan target unavailable",problem+"\n\nYour previous results are unchanged.");
        return;
    }
    const bool changed=pendingTarget.target!=active.target;
    active=pendingTarget;
    scannedProfile=choices.profile;
    scannedSnapshots=snapshots->isChecked();
    unknown=unidentified;
    error=problem;
    if (!error.isEmpty()) {
        navigation={};
        result.reset();
    }
    auto previous=std::move(report); // old models keep raw pointers until their resets
    changeView->setReport(nullptr,nullptr);
    comparison=result && !result->stopped?std::move(next):std::make_shared<Comparison>();
    comparison->currentTime=QDateTime::currentMSecsSinceEpoch();
    if (!result || result->stopped) comparison->state=Comparison::Incomplete;
    report=result?result:std::make_shared<Report>();
    const auto &r=*report;
    const auto space=r.space();
    QString state;
    if (error.startsWith("Update disklens-admin")) state="Update admin helper to 0.5.3";
    else if (!error.isEmpty()) state="Scan failed. See scan details.";
    else if (r.stopped) state=r.totalsOnly()?"Stopped · Totals only":"Stopped · Partial results";
    else if (r.volumes.empty()) state="No supported drives found";
    else if (r.total.skipped || unknown || (r.targeted && r.snapshotInfoUnavailable)) state="Partial results";
    else state="Scan complete";
    if (space.unavailable && !r.stopped && !r.targeted) state+=space.capacity?" · Partial usage":" · Usage unavailable";
    if (r.condensed() && !r.totalsOnly()) state+=" · Condensed list";
    resultTone=state=="Scan complete"?QString():error.isEmpty()?"warning":"error";
    if (administrator) state.prepend("Admin scan  ·  ");
    QSet<QString> drives;
    for (const auto &m:r.volumes)
        for (const auto &disk:driveName(m).split(" + ")) drives.insert(disk);
    state+="  ·  "+number(drives.size())+(drives.size()==1?" drive":" drives");
    state+="  ·  "+number(r.volumes.size())+(r.volumes.size()==1?" mount":" mounts");
    state+="  ·  "+elapsedText(elapsed.elapsed());
    resultStatus=state;
    if (changed || !navigation.saved) tabs->setCurrentIndex(choices.landingTab);
    displayReport(navigation);
    if (!active.target.all() && !problem.isEmpty())
        QMessageBox::information(this,"Scan target unavailable",problem);
}

void Window::displayReport(Navigation &navigation) {
    const auto &r=*report;
    driveScope=navigation.driveScope;
    driveCount=driveScope?driveScope->drives:groupDrives(r).size();
    const auto &stats=visibleStats(r,driveScope);
    dashboard->setReport(&r,choices.sizes,navigation.expandedDrive,driveScope);
    const auto folder=navigation.mapFolder?navigation.mapFolder->id:none;
    const bool restoreMap=navigation.saved && !navigation.mapOverview && (!navigation.mapFolder || folder!=none);
    storageMap->setReport(&r,choices.sizes,restoreMap,
        navigation.mapHistory,folder,navigation.mapSelection?navigation.mapSelection->id:none,driveScope);
    typeView->setReport(&r,choices.sizes,navigation.fileSelection,driveScope);
    changeView->setReport(&r,comparison.get(),navigation.changes,driveScope);
    {
        QSignalBlocker block(rankScope),blockMode(directoryMode),blockMetric(rankMetric);
        rankMetric->setEnabled(r.canCompare());
        rankMetric->setCurrentIndex(r.canCompare() && navigation.rankMetric==SizeMetric::Apparent?1:0);
        directoryMode->setCurrentIndex(int(navigation.directoryMode));
        directoryMode->setEnabled(!r.totalsOnly() && (!stats.live.dirs.empty() || !stats.history.dirs.empty()));
        rankScope->setCurrentIndex(navigation.history && !stats.history.dirs.empty()?1:0);
        rankScope->setVisible(!stats.history.dirs.empty());
    }
    showRanks();

    QSignalBlocker lock(volume), names(search), types(kind);
    volume->clear();
    if (driveScope) volume->addItem("All visible mounts","Visible mounts");
    else volume->addItem("All drives and mounts");
    for (size_t i=0;i<r.volumes.size();++i) {
        if (driveScope && !driveScope->includes(i)) continue;
        auto &m=r.volumes[i];
        const auto text=driveMount(m)+"  ·  "+formatName(m);
        volume->addItem(icon(Symbol::Disk,driveTint(m)),text,driveMount(m));
        volume->setItemData(volume->count()-1,int(i),Qt::UserRole+1);
        volume->setItemData(volume->count()-1,mountInfo(m),Qt::ToolTipRole);
        if (r.perVolume[i].alias) volume->setItemText(volume->count()-1,text+"  ·  Already counted");
    }
    search->setText(navigation.query);
    setItemFilter(navigation.filter);
    volume->setCurrentIndex(navigation.volume<0?0:qMax(0,volume->findData(navigation.volume,Qt::UserRole+1)));
    model->setReport(report.get(),std::move(navigation.rows),navigation.ascending,navigation.itemMetric,navigation.all.sortColumn);
    const auto sort=navigation.drives.sortColumn;
    treeModel->setReport(report.get(),navigation.treeMetric,navigation.treeAscending,driveScope,
        !choices.percentages && sort==TreeModel::Share?treeModel->sizeColumn(navigation.treeMetric):sort);
    resetControls();
    if (!navigation.saved && r.volumes.size()==1) tree->expand(treeModel->index(0,0));
    navigation.restore(tree,items);
}

void Window::resetControls() {
    setProfileEnabled(true);
    tabs->setEnabled(!atHome);
    pages->setCurrentIndex(atHome?Ready:tabs->currentIndex());
    homeButton->setEnabled(!atHome);
    backButton->setVisible(atHome && report);
    backButton->setEnabled(atHome && report);
    backButton->setText(administrator?"Back to admin results":"Back to results");
    adminButton->setEnabled(true);
    targetButton->setEnabled(true);
    snapshots->setEnabled(true);
    external->setEnabled(true);
    detailsButton->setEnabled(report && !atHome);
    driveButton->setEnabled(true);
    const auto mounts=report?report->volumes.size():0;
    driveButton->setVisible(!atHome && mounts>1 && !report->totalsOnly());
    theme::tone(driveButton,driveScope?"filtered":"");
    const auto visible=driveScope?driveScope->visibleDrives:driveCount;
    const auto shownMounts=driveScope?driveScope->mounts.size():mounts;
    const auto visibility=(driveCount==1?QString("1 drive"):QString("%1 of %2 drives").arg(visible).arg(driveCount))+
        QString("  ·  %1 of %2 mounts visible").arg(shownMounts).arg(mounts);
    driveButton->setAccessibleName("Filter drives and mounts in results · "+visibility);
    driveButton->setToolTip(visibility+"\nChoose which drives and mounts appear in all results tabs.");
    search->setEnabled(bool(report));
    filterButton->setEnabled(report && !report->totalsOnly());
    kind->setEnabled(bool(report));
    volume->setEnabled(bool(report));
    showScope(active);
    const bool btrfs=report && std::any_of(report->volumes.begin(),report->volumes.end(),
        [](const Volume &m){return m.fs=="btrfs";});
    snapshots->setVisible(atHome || !report || btrfs || snapshots->isChecked());
    if (report) {
        summary->set(driveScope?driveScope->summary:report->summary());
        auto shown=resultStatus;
        if (driveScope) {
            shown=(administrator?"Admin scan  ·  ":"")+visibility;
            if (report->stopped) shown+="  ·  Stopped";
            else if (driveScope->partial || unknown) shown+="  ·  Partial results";
            if (driveScope->condensed) shown+="  ·  Condensed list";
        }
        status->setText(shown);
        status->setToolTip(driveScope?shown+"\nFull scan  ·  "+resultStatus:resultStatus);
        theme::tone(status,resultTone);
        brand->setAdminBadge(administrator?(error.isEmpty()?"Admin results":"Admin scan failed"):"");
    }
    const bool rescan=report && !atHome;
    scanButton->setText(rescan?"Rescan":"Start scan");
    updateOptions();
    scanButton->setIcon(icon(rescan?Symbol::Scan:Symbol::Search,&Palette::page));
    scanButton->setEnabled(true);
}

void Window::cancelSearch() {
    debounce.stop();
    ++searchGeneration;
    searchWorker.request_stop();
}

ItemFilter Window::itemFilter() const {
    if (kind->currentIndex()>ItemModel::Directories) return {ItemModel::Files,itemCategory,advanced};
    return {kind->currentIndex(),{},advanced};
}

void Window::setItemFilter(ItemFilter filter) {
    QSignalBlocker block(kind);
    advanced=std::move(filter.advanced);
    const auto parts=advanced.summary();
    filterSummary->setText(parts.join("   ·   "));
    filterSummary->setToolTip(parts.join("\n"));
    filterSummary->setVisible(!parts.isEmpty());
    clearFilters->setVisible(!parts.isEmpty());
    filterButton->setText(parts.isEmpty()?QStringLiteral("Filters"):QString("Filters · %1").arg(parts.size()));
    // The one temporary choice comes from File types. Keep the normal
    // menu small and clear the choice when its report is released.
    constexpr int extra=ItemModel::Directories+1;
    if (kind->count()>extra) kind->removeItem(extra);
    itemCategory=filter.category;
    if (itemCategory.active()) {
        const auto label=itemCategory.label();
        kind->setMinimumWidth(kind->fontMetrics().horizontalAdvance(label)+64);
        kind->addItem(label);
        kind->setCurrentIndex(extra);
    } else {
        kind->setMinimumWidth(0);
        kind->setCurrentIndex(filter.kind);
    }
}

int Window::selectedMount() const {
    return volume->currentIndex()<=0?-1:volume->currentData(Qt::UserRole+1).toInt();
}
void Window::filter() {
    filterItems({});
}
void Window::filterItems(std::shared_ptr<Navigation> restore) {
    cancelSearch();
    if (!report) return;
    const auto name=search->text();
    const auto type=itemFilter();
    const int mount=selectedMount();
    if (name.isEmpty() && report->items.size()<8192) {
        model->filter(name,type,mount);
        items->scrollToTop();
        return;
    }
    matches->setText("Searching…");
    totalsPending=true;
    refreshItemTotals();
    searchWorker=std::jthread([this,source=std::shared_ptr<const Report>(report),ticket=searchGeneration,
                               name,type,mount,scope=driveScope,restore](std::stop_token stop){
        lowerWorkerPriority();
        ItemRows filtered;
        try {
            filtered=ItemModel::collect(*source,name,type,mount,stop,scope);
        } catch (const std::bad_alloc &) {
            QMetaObject::invokeMethod(this,[this,ticket]{
                if (ticket==searchGeneration) matches->setText("Search out of memory");
            },Qt::QueuedConnection);
            return;
        }
        if (stop.stop_requested()) return;
        QMetaObject::invokeMethod(this,[this,ticket,restore,filtered=std::move(filtered)]() mutable {
            if (ticket!=searchGeneration) return;
            model->apply(std::move(filtered));
            if (restore) restore->restoreItems(items);
            else items->scrollToTop();
        },Qt::QueuedConnection);
    });
}
void Window::showItem(Id id) {
    if (!canOpen(id)) return;
    auto item=treeModel->forNode(id);
    tabs->setCurrentIndex(DriveTree);
    QVector<QModelIndex> ancestors;
    for (auto parent=item.parent();parent.isValid();parent=parent.parent()) ancestors.prepend(parent);
    for (auto &parent:ancestors) tree->expand(parent);
    tree->setCurrentIndex(item);
    tree->scrollTo(item,QAbstractItemView::PositionAtCenter);
    tree->setFocus();
}

void Window::showDetails() {
    if (!report) return;
    auto amount=[this](uint64_t bytes){return lens::amount(bytes,choices.sizes);};
    QDialog dialog(this);
    dialog.setWindowTitle("Scan details");
    dialog.resize(qMin(730,width()-48),qMin(620,height()-48));
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(20,20,20,20);
    layout->setSpacing(14);
    auto title=label(driveScope?"Full scan  ·  "+resultStatus:status->text(),"heading");
    title->setWordWrap(true);
    layout->addWidget(title);
    const auto &r=*report;
    QString text=error.isEmpty()?QString():error+"\n\n";
    if (driveScope) text+="These details cover all scanned drives and mounts, including those hidden in the results.\n\n";
    if (administrator) text+="Administrator scan  ·  Read-only. Rescans request authorization. Turn off Admin mode to clear these results.\n";
    else {
        text+="Standard scan  ·  Read-only.";
        if (!adminButton->isHidden()) text+=" Enable Admin mode and select Rescan to retry protected folders.";
        text+="\n";
    }
    text+=scopeName(active)+"\n";
    text+="Scan profile  ·  "+profileSummary(scannedProfile)+"\n";
    text+=scannedSnapshots?"Include snapshots was on for this scan.\n":"Include snapshots was off for this scan.\n";
    if (r.targeted) {
        const auto usage=r.summary();
        text+=usage.partialUsage?"\nSpace used (partial)  ·  ":"\nSpace used  ·  ";
        text+=usage.hasUsage()?amount(usage.used):QStringLiteral("Unavailable");
        text+="\nAllocated blocks for live files and folders in the selection. Shared blocks can repeat. "
              "Identified snapshots are counted separately.\n";
    }
    const auto space=r.space();
    const QString titleUsage=r.targeted?"Whole filesystem usage":"Space used";
    if (space.unavailable && space.capacity)
        text+="\n"+titleUsage+" (partial)  ·  "+amount(space.used)+" of "+amount(space.capacity)+
            "\nSubtotal for measured filesystems only. See the unavailable mounts below.\n";
    else if (space.unavailable)
        text+="\n"+titleUsage+" unavailable. No reliable capacity total is available.\n";
    else if (space.capacity)
        text+="\n"+titleUsage+"  ·  "+amount(space.used)+" of "+amount(space.capacity)+"\n";
    if (r.targeted && r.times.query!=noTime)
        text+="Queried via fstatvfs()  ·  "+durationText(r.times.query)+"\n";
    if (administrator && space.capacity && r.times.query==noTime)
        text+="Update disklens-admin to 0.5.3 to see administrator scan timings.\n";
    if (!r.volumes.empty()) {
        text+="Each measured filesystem counts once, including space used by snapshots and protected files.\n";
        for (size_t i=0;i<r.volumes.size();++i) {
            const auto &v=r.perVolume[i];
            if (v.filesystem==i)
                text+="    "+display(r.volumes[i].source)+"  ·  "+amount(v.used)+" of "+amount(v.capacity)+"\n";
        }
        uint64_t history=0,count=0;
        for (const auto &v:r.perVolume) {
            history+=v.snapshotBytes;
            count+=v.snapshotsIncluded;
        }
        if (!r.targeted) text+="\nLive entries  ·  "+amount(r.liveBytes())+" including shared blocks\n";
        if (count) {
            text+="Snapshot references  ·  "+amount(history)+" across "+number(count)+(count==1?" snapshot\n":" snapshots\n");
            text+="Snapshots can reference the same blocks many times. Exclusive snapshot storage is unknown. "
                  "Filesystem usage already includes the space occupied by snapshots.\n";
        } else if (std::any_of(r.volumes.begin(),r.volumes.end(),[](const Volume &m){return m.fs=="btrfs";}))
            text+=r.includeSnapshots?"No nested Btrfs snapshots identified.\n":"Nested Btrfs snapshots excluded from the lists.\n";
        if (r.snapshotInfoUnavailable)
            text+="Some subvolumes could not be identified. Their sizes may still be included in live totals.\n";
    }
    if (r.totalsOnly()) text+="\nStopped before the index was ready. Mount totals are available. Rescan to browse items.\n";
    else if (r.condensed()) text+="\nDiskLens condensed the item list to stay within the memory budget. "
        "Totals include entries without individual rows. Search and browsing cover the retained rows.\n";
    if (administrator && !r.totalsOnly() && r.indexedRanking(DirectoryMode::Direct)) {
        text+="Helpers older than 0.6.0alpha8 may retain fewer than 20 folders or files per group.\n";
        text+=r.indexedRanking(DirectoryMode::Independent)
            ?"Independent folders and Direct contents use only indexed entries. "
            :"Direct contents uses only indexed files. ";
        text+="Update the admin helper in Settings → About and rescan for complete rankings.\n";
    }
    for (size_t i=0;i<r.volumes.size();++i) {
        auto &m=r.volumes[i];
        auto &v=r.perVolume[i];
        text+="\n"+mountInfo(m)+"\n";
        if (v.filesystem==none) text+="    Filesystem usage unavailable\n";
        else if (v.filesystem!=i) text+="    Shares storage with "+display(r.volumes[v.filesystem].path)+"\n";
        if (!v.visited) {text+="    Not scanned\n";continue;}
        if (v.alias) {text+="    Already counted under another mount\n";continue;}
        const bool counted=v.hasUsage(r.stopped && r.lastMount==i);
        text+="    Live entries  ·  "+(counted?amount(v.liveBytes())+" allocated":QStringLiteral("Unavailable"));
        if (counted && !r.totalsOnly() && !r.legacySizes && v.apparent!=unknownSize)
            text+="  ·  "+amount(v.apparent)+" apparent";
        text+="\n";
        if (v.snapshotsIncluded) text+="    Snapshot references  ·  "+amount(v.snapshotBytes)+"\n";
        text+="    Scanned  ·  "+number(v.dirs)+" directories   ·   "+
              number(v.files)+" files   ·   "+number(v.skipped)+" skipped\n";
        if (v.snapshotsExcluded) text+="    Btrfs snapshots excluded  ·  "+number(v.snapshotsExcluded)+"\n";
        if (v.condensed()) text+="    Counted without individual rows  ·  "+number(v.hiddenFiles)+" files  ·  "+
            number(v.hiddenDirs)+" directories\n";
    }
    if (!r.excluded.empty()) text+="\nExcluded mounts\n";
    for (const auto &x:r.excluded)
        text+=driveMount(x.mount)+"  ·  "+formatName(x.mount)+"  ·  "+display(x.reason)+"\n";
    if (unknown) text+="\nUnclassified mounts excluded  ·  "+number(unknown)+"\n";
    if (r.stopped) text+="\nThe scan was stopped. Some volumes may be unscanned.\n";
    if (r.total.skipped) {
        text+="\nSkipped entries  ·  "+number(r.total.skipped);
        if (r.atimeSkips)
            text+="\nLinux could not prevent access time updates for "+number(r.atimeSkips)+
                  " directories. DiskLens skipped them to protect their metadata.";
        text+="\n\n";
        for (auto &s:r.issues) text+=display(s)+"\n";
        if (r.total.skipped>r.issues.size()) text+="…and "+number(r.total.skipped-r.issues.size())+" more\n";
    }
    text+="\nHow to read the results\n\n";
    if (r.legacySizes) text+="Update the admin helper and rescan to compare apparent sizes.\n\n";
    else if (r.missingSizes) text+="A dash for apparent size means a length or total is unavailable. "
        "Apparent rankings and size limits skip unknown lengths.\n\n";
    text+="Allocated counts disk blocks. Apparent adds up file lengths, including holes in sparse files. "
          "A folder’s apparent size excludes its own directory blocks. Neither value predicts how much space deletion would free.\n\n"
          "Directories include descendants on the same mount up to each snapshot boundary. "
          "Parent and child sizes overlap. The tree uses the selected size column for the share of each parent. "
          "Mount roots are listed above and excluded from the rankings. "
          "Shared or compressed data and snapshots can make totals differ from filesystem usage.\n\n";
    text+="Additional hard links  ·  "+number(r.links)+"\nRepeated directories  ·  "+number(r.aliases)+
          "\nSymbolic links and special entries ignored  ·  "+number(r.special)+"\n\n";
    text+="The list includes hard-link names. Their space counts once, under the first path encountered. "
          "Only accessible, supported local mounts are scanned. DiskLens never mounts drives, "
          "reads file contents, or saves a report. Location actions ask your desktop file manager "
          "to show the selected item.\n\nDiskLens "+QString(version)+"   ·   iruixos";
    auto notes=new QPlainTextEdit;
    notes->setReadOnly(true);
    notes->setPlainText(text);
    layout->addWidget(notes);
    auto close=new QPushButton("Close");
    connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    layout->addWidget(close,0,Qt::AlignRight);
    dialog.exec();
}
}
