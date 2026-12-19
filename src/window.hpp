#pragma once
#include "desktop.hpp"
#include "installation.hpp"
#include "chooser.hpp"
#include "preference.hpp"
#include "widgets.hpp"
#include <QElapsedTimer>
#include <QDBusUnixFileDescriptor>
#include <QDBusPendingCall>
#include <QTimer>
#include <QPointer>
#include <array>
#include <memory>
#include <thread>

class QTabBar;
class QStackedWidget;
class QLabel;
class QComboBox;
class QLineEdit;
class QTreeView;
class QPushButton;
class QProgressBar;
class QScrollArea;
class QCheckBox;
class QHBoxLayout;
class QAction;
class QMessageBox;

namespace lens {
class BrandHeader;
class ScanDial;
class ActivityPanel;
class ScanInhibitors;
class BrandCredit;
class Updates;
struct Navigation;
class StorageMap;
class TypeView;
class ChangeView;
class Comparison;
class DriveDashboard;
inline constexpr auto version="1.1.0beta10";
inline constexpr int packageRevision=1;
using SystemCall=std::function<QDBusPendingCall(const QDBusMessage &)>;
class Window : public QWidget {
    friend class Updates;
    Updates *updates=nullptr;
    Desktop desktop;
    Preferences *preferences;
    Settings choices;
    const int activeScale;
    HelperSetup setup;
    struct HelperNotice;
    HelperNotice *helperNotice;
    BrandHeader *brand;
    BrandCredit *credit;
    Summary *summary;
    QLabel *status, *message, *matches, *scanMark, *scanScope;
    QCheckBox *external, *snapshots;
    QPushButton *scanButton, *detailsButton, *pauseButton, *adminButton;
    QPushButton *targetButton, *settings, *profileButton, *homeButton, *backButton;
    QPushButton *driveButton;
    DriveFilter driveScope;
    unsigned driveCount=0;
    QAction *profileAction;
    ScanProfile scannedProfile;
    QLabel *scopeLabel, *readyScope, *readyMark, *scanNotice;
    QHBoxLayout *nav, *snapshotSlot, *readyOptions, *readyActions;
    QTimer noticeTimer;
    Selection active,pendingTarget;
    QString resultStatus,resultTone;
    bool atHome=true,retrySearch=false;
    struct StandardView;
    std::unique_ptr<StandardView> standard;
    SystemCall systemCall;
    QLabel *powerStatus;
    std::unique_ptr<ScanInhibitors> inhibitors;
    QPointer<QMessageBox> closeNotice;
    unsigned helperQuery=0;
    bool administrator=false;
    bool authorizing=false;
    bool savedExternal=false,scannedSnapshots=false;
    QProgressBar *busy;
    QWidget *barArea;
    ScanDial *dial;
    ActivityPanel *activity;
    QTabBar *tabs, *rankLimit, *rankScope;
    QComboBox *directoryMode,*rankMetric;
    QScrollArea *folderScroll;
    StorageMap *storageMap;
    TypeView *typeView;
    ChangeView *changeView;
    FileSelection itemCategory;
    AdvancedFilters advanced;
    QPushButton *filterButton,*clearFilters;
    QLabel *filterSummary;
    QLabel *resultTotal,*selectionTotal;
    QPushButton *clearSelection;
    bool totalsPending=false;
    ItemTotals selectedItems;
    DriveDashboard *dashboard;
    QLabel *rankNote;
    QStackedWidget *pages;
    QLineEdit *search;
    QComboBox *kind, *volume;
    QTreeView *items, *tree;
    TreeModel *treeModel;
    ItemModel *model;
    using List=std::array<Rank*,maxRanks>;
    List folders,files;
    QTimer refresh, debounce;
    QElapsedTimer elapsed;
    std::function<Inventory()> provider;
    std::shared_ptr<Report> report;
    std::shared_ptr<Comparison> comparison;
    std::shared_ptr<Progress> progress;
    unsigned unknown=0;
    QString error;
    std::jthread worker,searchWorker;
    uint64_t searchGeneration=0;
    QWidget *overview();
    void showRanks(bool directoriesOnly=false);
    QWidget *driveTree();
    QWidget *itemActions(QTreeView *view);
    QWidget *itemTotalBar();
    void refreshItemTotals();
    bool canOpen(Id id) const;
    QString locationAction(Id id) const;
    void reveal(Id id);
    void locationMenu(Id id,QPoint pos);
    QWidget *allItems();
    QWidget *readyPage();
    void setReady(bool);
    void updateToolbar();
    void chooseDrives();
    void showDrives(const std::set<Id> &hidden);
    int selectedMount() const;
    bool condensedView() const {return driveScope?driveScope->condensed:report && report->condensed();}
    void rememberView(Navigation &,bool sameReport);
    void keepStandard();
    void restoreStandard();
    void displayReport(Navigation &);
    void updateOptions();
    void changeMode(bool admin);
    void notify(const QString &text);
    ItemRows clearReport();
    QWidget *busyPage();
    void updateProgress();
    QPushButton *settingsButton();
    void applySettings();
    void applyIndicator();
    bool saveSettings(Settings next,bool explicitAnimation=false);
    void setProfileEnabled(bool enabled);
    void checkHelper();
    void pickTarget();
    void requestScan(Selection selection);
    void showScope(const Selection &);
    void resetControls();
    void restoreTarget();
    void requestAdmin();
    void authorizeAdmin(const QByteArray &payload);
    void startScan(QDBusUnixFileDescriptor feed,QDBusUnixFileDescriptor control);
    void finish(std::shared_ptr<Report>, unsigned, QString,Navigation &,std::shared_ptr<Comparison>);
    void cancelSearch();
    ItemFilter itemFilter() const;
    void setItemFilter(ItemFilter filter);
    void filter();
    void filterItems(std::shared_ptr<Navigation> restore);
    void showItem(Id id);
    void showDetails();
    void warnBeforeClose(bool logoutCancelled);
    void closeEvent(QCloseEvent *) override;
    void showEvent(QShowEvent *) override;
    void fitDisplay();
    void resizeEvent(QResizeEvent *) override;
public:
    explicit Window(Preferences *preference, std::function<Inventory()> getVolumes=[] { return discover(); },
                    Desktop::Sender send={}, SystemCall request={},HelperSetup installer=HelperSetup::local());
    ~Window() override;
    void startUpdates();
};
void configureApp();
}
