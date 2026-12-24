// Exercise Settings on synthetic drives. No real installation, authentication,
// browser, sleep request or change to the user's configuration is allowed.
#include "window.hpp"
#include "admin.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDBusMessage>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTabBar>
#include <QTest>
#include <QThread>
#include <QTreeView>
#include <cassert>
#include <fcntl.h>
#include <mutex>
#include <semaphore>
#include <unistd.h>

using namespace lens;

namespace {
void settings(Window &window,const std::function<void(QDialog *)> &edit,bool save=true) {
    auto gear=window.findChild<QPushButton*>("settings");
    assert(gear->isEnabled() && gear->isVisible() && !gear->menu());
    bool ran=false;
    QTimer::singleShot(0,&window,[&]{
        auto dialog=window.findChild<QDialog*>("settingsDialog");
        assert(dialog && QApplication::activeModalWidget()==dialog);
        assert(dialog->width()<=window.width() && dialog->height()<=window.height());
        edit(dialog);
        if (save) dialog->findChild<QPushButton*>("saveSettings")->click();
        else QTest::keyClick(dialog,Qt::Key_Escape);
        ran=true;
    });
    gear->click();
    assert(ran && !QApplication::activeModalWidget());
}

void waitForResults(Window &window) {
    auto details=window.findChild<QPushButton*>("details");
    QElapsedTimer time;
    time.start();
    while (!details->isEnabled()) {
        assert(time.elapsed()<5000);
        QTest::qWait(5);
    }
}

void checkPackage(const QByteArray &archive,const QStringList &args,bool real) {
    assert(args.size()==5 && args.mid(0,4)==QStringList({"/usr/bin/sudo","/usr/bin/pacman","-U","--needed"}));
    assert(args.last().startsWith(QString("/proc/%1/fd/").arg(getpid())));
    auto number=args.last().section('/',-1).toInt();
    auto seals=fcntl(number,F_GET_SEALS);
    assert(seals==(F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL));
    assert(write(number,"x",1)<0);
    QFile package(args.last());
    assert(package.open(QIODevice::ReadOnly) && package.readAll()==archive);
    if (real && QFileInfo::exists("/usr/bin/pacman")) {
        // Query metadata only. In particular, never run the installation command.
        QProcess query;
        auto env=QProcessEnvironment::systemEnvironment();
        env.remove("LD_LIBRARY_PATH");
        query.setProcessEnvironment(env);
        query.start("/usr/bin/pacman",{"-Qp",args.last()});
        assert(query.waitForFinished(3000) && query.exitCode()==0);
        assert(query.readAllStandardOutput().trimmed()=="disklens-admin "+QByteArray(version)+"-1");
    }
}

void checkCompletionNotice(const QStringList &launcher) {
    assert(launcher.size()==7 && launcher.first()=="/usr/bin/bash");
    assert(launcher.at(5)==version && launcher.last()=="/usr/share/disklens/admin-version");
    if (!QFileInfo::exists(launcher.first())) return; // No Arch terminal setup on this host.
    // Run only the unprivileged wrapper with a synthetic version marker.
    // A blocking final hook proves that the marker alone cannot signal success.
    auto run=[&](int code,QString marker,int expected,const QByteArray &message) {
        auto args=launcher.mid(1);
        args.last()=marker;
        args<<launcher.first()<<"-p"<<"-c"
            <<"echo 'Running hook'; read -r reply; test \"$reply\" = done || exit 9; echo 'Hook finished'; exit \"$1\""
            <<"fake-installer"<<QString::number(code);
        QProcess process;
        process.start(launcher.first(),args);
        assert(process.waitForReadyRead(3000));
        assert(process.readAllStandardOutput()=="Running hook\n");
        process.write("done\n");
        process.closeWriteChannel();
        assert(process.waitForFinished(3000) && process.exitStatus()==QProcess::NormalExit);
        assert(process.exitCode()==expected && process.readAllStandardError().isEmpty());
        const auto output=process.readAllStandardOutput();
        assert(output.startsWith("Hook finished\n\n") && output.contains(message));
        assert(output.contains(" is installed.")==(expected==0));
        assert(output.endsWith("\nYou can safely close this terminal window.\n"));
    };
    run(0,"helper version",0,QByteArray("DiskLens admin helper ")+version+" is installed.");
    run(0,"older helper",1,"could not confirm");
    run(0,"missing helper",1,"could not confirm");
    run(1,"helper version",1,"cancelled or failed");
    run(42,"older helper",42,"cancelled or failed");
    run(130,"helper version",130,"interrupted");
}
}

void checkSettings(Inventory drives,void (*preview)(QWidget &)) {
    assert(amount(1023)=="1023 B" && amount(1024)=="1.00 KiB");
    assert(amount(1000,{true,1})=="1.0 kB" && amount(999,{true,2})=="999 B");
    assert(amount(12345678900ULL,{true,2})=="12.35 GB");
    assert(amount(12345678900ULL,{false,0})=="11 GiB");
    assert(amount(UINT64_MAX,{true,2})=="18.45 EB" && amount(UINT64_MAX)=="16.0 EiB");
    QStringList requests,urls;
    HelperSetup::Status installed;
    std::mutex packageMutex;
    auto setInstalled=[&](HelperSetup::Status status){
        std::lock_guard lock(packageMutex);
        installed=std::move(status);
    };
    using Manager=HelperSetup::Manager;
    const auto realPackage=HelperSetup::bundled(Manager::Pacman);
    for (auto m:{Manager::Pacman,Manager::Dpkg,Manager::Dnf,Manager::Ostree}) {
        const auto variable="DISKLENS_TEST_PACKAGE_"+HelperSetup::packageName(m).toLatin1();
        const auto expected=qgetenv(variable.constData());
        if (!expected.isEmpty())
            assert(QCryptographicHash::hash(HelperSetup::bundled(m),QCryptographicHash::Sha256).toHex()==expected);
    }
    const auto archive=realPackage.isEmpty()?QByteArray("synthetic fixture"):realPackage;
    int opens=0;
    QString previewedCommand;
    QStringList launcher;
    auto installer=HelperSetup{
        [&]{std::lock_guard lock(packageMutex);return installed;},
        [=]{return archive;},
        [&](const QStringList &args){
            const auto command=args.last(5);
            checkPackage(archive,command,!realPackage.isEmpty());
            assert(command.join(' ')==previewedCommand);
            const auto prefix=args.first(args.size()-command.size());
            if (!opens) {
                launcher=prefix;
                checkCompletionNotice(launcher);
            } else assert(prefix==launcher);
            return ++opens>1;
        },Manager::Pacman
    };
    auto bus=[&](const QDBusMessage &call){
        assert(!call.isInteractiveAuthorizationAllowed());
        if (call.member()=="ListActivatableNames") {
            assert(!call.autoStartService());
            QStringList names;
            if (installer.inspect().state!=HelperSetup::Missing) names<<admin::service;
            return QDBusPendingCall::fromCompletedCall(call.createReply(QVariantList{names}));
        }
        assert(call.member()=="Inhibit");
        requests<<call.arguments().first().toString();
        return QDBusPendingCall::fromError(QDBusError(QDBusError::AccessDenied,"Denied"));
    };
    auto web=[&](QWidget *,const QDBusMessage &call,std::function<void()>) {
        assert(call.member()=="OpenURI");
        urls<<call.arguments().at(1).toString();
    };
    std::binary_semaphore release(0);
    std::atomic<int> starts=0;
    drives.volumes[0].path="Mount0";
    {
        // An older helper at startup should be visible even before the first
        // scan. Stall the version lookup while the window lays out normally.
        setInstalled({HelperSetup::Older,"0.10.1"});
        auto older=installer;
        std::binary_semaphore inspected(0),resume(0);
        std::atomic<bool> hold=true;
        older.inspect=[&]{
            auto value=installer.inspect();
            if (hold.exchange(false)) {
                assert(QThread::currentThread()!=qApp->thread());
                inspected.release();
                assert(resume.try_acquire_for(std::chrono::seconds(4)));
            }
            return value;
        };
        Window home(nullptr,[&]{++starts;return drives;},web,bus,older);
        home.resize(840,680);
        home.show();
        auto panel=home.findChild<QFrame*>("helperNotice");
        auto review=home.findChild<QPushButton*>("reviewHelperUpdate");
        auto versions=home.findChild<QLabel*>("helperVersions");
        auto scan=home.findChild<QPushButton*>("scan");
        auto back=home.findChild<QPushButton*>("backToResults");
        auto mode=home.findChild<QPushButton*>("admin");
        auto position=[&]{return scan->mapTo(&home,QPoint());};
        auto refresh=[&](HelperSetup::Status status){
            setInstalled(status);
            qApp->applicationStateChanged(Qt::ApplicationActive);
            assert(QTest::qWaitFor([&]{return panel->isVisible()==(status.state==HelperSetup::Older);}));
        };
        assert(inspected.try_acquire_for(std::chrono::seconds(4)));
        QApplication::processEvents();
        assert(!panel->isVisible() && scan->isEnabled());
        const auto before=position();
        resume.release();
        assert(QTest::qWaitFor([&]{return review->isVisible() && mode->isVisible();}));
        assert(home.size()==QSize(840,680) && position()==before);
        assert(!mode->isChecked() && !back->isVisible() && !starts && !opens && requests.empty());
        assert(versions->text().contains("0.10.1") && versions->text().contains(version));
        assert(review->accessibleDescription()==versions->text());
        assert(panel->parentWidget()->rect().contains(panel->geometry()) && panel->y()>scan->geometry().bottom());
        preview(home);
        bool reviewed=false;
        QTimer::singleShot(0,&home,[&]{
            auto prompt=home.findChild<QDialog*>("helperDialog");
            assert(prompt && prompt==QApplication::activeModalWidget() && !opens);
            assert(prompt->findChild<QPushButton*>("startHelperInstall")->text()=="Update in terminal");
            reviewed=true;
            QTest::keyClick(prompt,Qt::Key_Escape);
        });
        review->setFocus();
        QTest::keyClick(review,Qt::Key_Space);
        assert(reviewed && review->isVisible() && !opens && !starts && requests.empty());
        // Atomic systems retain the booted service until the restart. No
        // install action or second update prompt while the next boot differs.
        for (auto state:{HelperSetup::Pending,HelperSetup::PendingRemoval}) {
            setInstalled({state,version});
            qApp->applicationStateChanged(Qt::ApplicationActive);
            assert(QTest::qWaitFor([&]{return panel->isVisible() && !review->isVisible();}));
            assert(home.findChild<QLabel*>("helperUpdateTitle")->text()=="Restart required");
            assert(versions->text().contains("Restart your computer"));
            assert(position()==before && !starts && !opens);
            setInstalled({HelperSetup::Older,"0.9.0alpha1"});
            qApp->applicationStateChanged(Qt::ApplicationActive);
            assert(QTest::qWaitFor([&]{return review->isVisible();}));
        }
        for (auto state:{HelperSetup::Status{HelperSetup::Current,version}, {HelperSetup::Missing,{}},
                         {HelperSetup::Other,"999.0.0"}, {HelperSetup::Other,{}}}) {
            refresh(state);
            assert(!review->isVisible() && position()==before);
            assert(versions->text().isEmpty() && review->accessibleDescription().isEmpty());
            refresh({HelperSetup::Older,"0.9.0alpha1"});
        }
        // No update check may start a scan or change the scan mode. A manual
        // scan hides the notice and Home rechecks even without a focus change.
        assert(!starts && !opens && requests.empty() && !mode->isChecked());
        scan->click();
        assert(!review->isVisible());
        waitForResults(home);
        assert(starts==1 && !review->isVisible());
        home.findChild<QPushButton*>("home")->click();
        assert(QTest::qWaitFor([&]{return review->isVisible();}));
        assert(back->isVisible() && panel->y()>back->geometry().bottom());
        assert(home.size()==QSize(840,680) && panel->parentWidget()->rect().contains(panel->geometry()));
        // A 1366 x 768 display at 150% with window decorations. Keep both
        // the results link and the optional helper review reachable.
        home.setMinimumHeight(0);
        home.resize(881,452);
        auto footer=home.findChild<QAbstractButton*>("disklensVersion");
        auto surface=home.findChild<QScrollArea*>("pageScroll");
        assert(footer && surface);
        assert(QTest::qWaitFor([&]{
            return home.height()==452 && back->y()>scan->geometry().bottom() &&
                   panel->y()>back->geometry().bottom() &&
                   panel->parentWidget()->rect().contains(panel->geometry()) &&
                   footer->mapTo(&home,QPoint(0,footer->height())).y()<=home.height();
        }));
        surface->ensureWidgetVisible(review,0,0);
        assert(!review->visibleRegion().isEmpty());
        home.setMinimumHeight(680);
        home.resize(840,680);
        QApplication::processEvents();
        QTimer::singleShot(0,&home,[&]{
            auto prompt=home.findChild<QDialog*>("helperDialog");
            setInstalled({HelperSetup::Current,version});
            prompt->reject();
        });
        review->click();
        assert(QTest::qWaitFor([&]{return !review->isVisible();}));
        assert(back->isVisible() && !opens && starts==1);
        back->click();
        assert(!panel->isVisible() && !home.findChild<QTabBar*>("tabs")->isHidden());
        assert(home.close());
    }
    starts=0;
    requests.clear();
    setInstalled({});
    Window window(nullptr,[&]{++starts;release.acquire();return drives;},web,bus,installer);
    window.resize(840,680);
    window.show();
    auto scan=window.findChild<QPushButton*>("scan");
    auto pause=window.findChild<QPushButton*>("pause");
    auto ranks=window.findChild<QTabBar*>("rankLimit");
    auto tabs=window.findChild<QTabBar*>("tabs");
    auto summary=window.findChild<QWidget*>("summary");
    auto tree=window.findChild<QTreeView*>("tree");
    auto items=window.findChild<QTreeView*>("items");
    auto notice=window.findChild<QLabel*>("scanNotice");
    auto profile=window.findChild<QPushButton*>("profile");
    auto admin=window.findChild<QPushButton*>("admin");
    assert(ranks->count()==3 && ranks->tabText(2)=="Top 20");
    settings(window,[&](QDialog *dialog){
        auto list=dialog->findChild<QListWidget*>("settingsSections");
        assert(list->count()==8 && list->currentRow()==0);
        auto browse=dialog->findChild<QPushButton*>("browseThemes");
        assert(browse && browse->isVisible());
        browse->click();
        assert(list->currentRow()==1 && dialog->focusWidget()==dialog->findChild<QWidget*>("theme0"));
        auto checked=[&] {
            auto check=dialog->findChild<QPushButton*>("refreshHelper");
            assert(QTest::qWaitFor([&]{return check->isEnabled();}));
        };
        for (int page=0;page<8;++page) {
            list->setCurrentRow(page);
            if (page==7) checked();
            QApplication::processEvents();
            assert(list->item(page)->text()==QStringList({"Appearance","Themes","Scanning","Dashboard",
                                                         "Display","Power","Privacy","About"}).at(page));
            for (auto area:dialog->findChildren<QScrollArea*>())
                if (area->isVisible()) assert(!area->horizontalScrollBar()->maximum());
            preview(*dialog);
        }
        auto install=dialog->findChild<QPushButton*>("installHelper");
        assert(install->isVisible() && install->text()=="Install admin helper…" && !opens);
        QTimer::singleShot(0,dialog,[&]{
            auto prompt=dialog->findChild<QDialog*>("helperDialog");
            assert(prompt && prompt->width()<=dialog->width() && prompt->height()<=dialog->height());
            preview(*prompt);
            QTest::keyClick(prompt,Qt::Key_Return);
        });
        install->click();
        checked();
        assert(!opens && install->isVisible());
        QTimer::singleShot(0,dialog,[&]{
            auto prompt=dialog->findChild<QDialog*>("helperDialog");
            auto start=prompt->findChild<QPushButton*>("startHelperInstall");
            auto status=prompt->findChild<QLabel*>("helperInstructions");
            assert(start && start->isEnabled());
            previewedCommand=prompt->findChild<QPlainTextEdit*>("helperCommand")->toPlainText();
            start->click();
            assert(opens==1 && status->text().contains("Couldn’t open") && start->isEnabled());
            prompt->findChild<QPushButton*>("copyHelperCommand")->click();
            assert(QApplication::clipboard()->text()==prompt->findChild<QPlainTextEdit*>("helperCommand")->toPlainText());
            start->click();
            assert(opens==2 && !start->isEnabled() && status->text().contains("prompt"));
            assert(status->text().contains("safely close"));
            setInstalled({HelperSetup::Current,version});
            qApp->applicationStateChanged(Qt::ApplicationActive);
            assert(status->text().contains("is installed") && status->text().contains("safe to close"));
            prompt->reject();
        });
        install->click();
        checked();
        assert(!install->isVisible() && dialog->findChild<QLabel*>("helperVersion")->text().contains(version));
        for (auto prior:{"0.6.0rc1","0.7.0alpha1"}) {
            setInstalled({HelperSetup::Older,prior});
            dialog->findChild<QPushButton*>("refreshHelper")->click();
            checked();
            assert(install->isVisible() && install->text()=="Update admin helper…");
            assert(dialog->findChild<QLabel*>("helperVersion")->text().contains(prior));
        }
        list->setCurrentRow(2);
        dialog->findChild<QPushButton*>("helperSetup")->click();
        checked();
        assert(install->isVisible() && install->text()=="Update admin helper…");
        QTimer::singleShot(0,dialog,[&]{
            auto prompt=dialog->findChild<QDialog*>("helperDialog");
            auto start=prompt->findChild<QPushButton*>("startHelperInstall");
            assert(start->text()=="Update in terminal");
            previewedCommand=prompt->findChild<QPlainTextEdit*>("helperCommand")->toPlainText();
            start->click();
            assert(opens==3 && !start->isEnabled());
            assert(prompt->findChild<QLabel*>("helperInstructions")->text().contains("safely close"));
            prompt->reject();
        });
        install->click();
        checked();
        // The user declined the update, and a newer helper arrived independently.
        QTimer::singleShot(0,dialog,[&]{
            auto prompt=dialog->findChild<QDialog*>("helperDialog");
            setInstalled({HelperSetup::Other,"999.0.0"});
            prompt->findChild<QPushButton*>("startHelperInstall")->click();
            assert(opens==3);
            prompt->reject();
        });
        install->click();
        checked();
        assert(!install->isVisible());
        dialog->findChild<QPushButton*>("website")->click();
        dialog->findChild<QPushButton*>("github")->click();
        assert(urls==QStringList({"https://iruixos.com","https://github.com/iruixos"}));
        QTimer::singleShot(0,dialog,[&]{
            auto view=dialog->findChild<QDialog*>("licencesDialog");
            auto notices=view->findChild<QComboBox*>();
            assert(notices->count()==12 && notices->currentText().contains("DiskLens and admin helper"));
            auto body=view->findChild<QPlainTextEdit*>();
            assert(body && body->isReadOnly() && body->toPlainText().contains("MIT License"));
            assert(notices->findData(":/runtime/mimalloc-LICENSE")>=0);
            notices->setCurrentIndex(notices->findData(":/licenses/Axi.txt"));
            assert(body->toPlainText().contains("darkharasho/axi-design") &&
                   body->toPlainText().contains("Lucide") && body->toPlainText().contains("MIT License"));
            notices->setCurrentIndex(1);
            assert(body->toPlainText().contains("LGPLv3"));
            if (QString::fromLatin1(version).contains("beta"))
                assert(body->toPlainText().contains("/releases/tag/beta-") &&
                       !body->toPlainText().contains("/releases/tag/release-"));
            if (QString::fromLatin1(version)=="1.1.0rc1" && packageRevision>1)
                assert(body->toPlainText().contains(QString("/releases/tag/release-1.1.0-rc1-r%1").arg(packageRevision)));
            assert(body->toPlainText().contains(QString("DiskLens-%1-third-party-sources.tar").arg(version)));
            preview(*view);
            for (int i=0;i<notices->count();++i) {
                notices->setCurrentIndex(i);
                assert(body->toPlainText().size()>100 && body->verticalScrollBar()->value()==0);
            }
            view->reject();
        });
        dialog->findChild<QPushButton*>("licences")->click();
        dialog->findChild<QComboBox*>("rankCount")->setCurrentIndex(2);
        dialog->findChild<QTabBar*>("profileTabs")->setCurrentIndex(ScanProfile::Performance);
        dialog->findChild<QCheckBox*>("protectSleep")->click();
        assert(!starts && requests.empty());
    },false);
    QTest::qWait(20);
    assert(!starts && requests.empty() && profile->text()=="Balanced" && !ranks->currentIndex());
    assert(admin->isVisible() && !admin->isChecked());
    // Builds made without Arch packaging tools retain a copyable command.
    // Other distributions never receive a pacman invocation.
    for (bool arch:{false,true}) {
        auto fallback=installer;
        fallback.manager=arch?Manager::Pacman:Manager::Unsupported;
        fallback.package=[]{return QByteArray{};};
        QTimer::singleShot(0,&window,[&]{
            auto prompt=window.findChild<QDialog*>("helperDialog");
            assert(prompt && !prompt->findChild<QPushButton*>("startHelperInstall"));
            auto command=prompt->findChild<QPlainTextEdit*>("helperCommand");
            assert(bool(command)==arch);
            if (arch) {
                auto script=command->toPlainText();
                assert(script.contains(QString("disklens-admin-%1-1-x86_64.pkg.tar.zst.sha256").arg(version)));
                assert(script.startsWith("sha256sum -c ") && script.contains("&&\nsudo pacman -U --needed ./"));
            } else assert(prompt->findChild<QLabel*>("helperInstructions")->text().contains("distribution"));
            prompt->reject();
        });
        fallback.install(&window,false);
        assert(opens==3 && !starts && requests.empty());
    }
    settings(window,[&](QDialog *dialog){
        auto list=dialog->findChild<QListWidget*>("settingsSections");
        list->setCurrentRow(2);
        auto tabs=dialog->findChild<QTabBar*>("profileTabs");
        tabs->setCurrentIndex(ScanProfile::Custom);
        dialog->findChild<QSlider*>("profileNice")->setValue(18);
        dialog->findChild<QSlider*>("profileBreak")->setValue(6);
        dialog->resize(710,410);
        QApplication::processEvents();
        auto area=dialog->findChildren<QScrollArea*>();
        assert(std::any_of(area.begin(),area.end(),[](auto a){return a->isVisible() && a->verticalScrollBar()->maximum()>0;}));
        preview(*dialog);
        dialog->findChild<QComboBox*>("progressStyle")->setCurrentIndex(1);
        dialog->findChild<QComboBox*>("rankCount")->setCurrentIndex(2);
        dialog->findChild<QComboBox*>("landingTab")->setCurrentIndex(2);
        dialog->findChild<QComboBox*>("sizeUnits")->setCurrentIndex(1);
        dialog->findChild<QComboBox*>("precision")->setCurrentIndex(3);
        for (auto id:{"percentages","reducedMotion","hideFolders","protectSleep"})
            dialog->findChild<QCheckBox*>(id)->click();
        list->setCurrentRow(5);
        assert(dialog->findChild<QLabel*>("powerWarning")->isVisible());
        auto storage=dialog->findChild<QCheckBox*>("rememberSettings");
        storage->click();
        assert(!dialog->findChild<QComboBox*>("uiScale")->isEnabled());
        storage->click();
    });
    assert(!starts && requests.empty() && profile->text()=="Custom" && ranks->currentIndex()==2);
    assert(tree->isColumnHidden(TreeModel::Share) && notice->isVisible());
    auto power=[&]{
        for (auto label:window.findChildren<QLabel*>())
            if (label->accessibleName()=="Power management") return label->text();
        return QString();
    };
    scan->click();
    QTest::qWait(30);
    assert(requests==QStringList{"shutdown"} && power()=="Sleep lock off · Shutdown lock unavailable");
    auto show=window.findChild<QPushButton*>("showScanFolder");
    assert(!show->isVisible() && !show->isEnabled());
    auto dial=window.findChild<QWidget*>("scanDial");
    auto bar=window.findChild<QProgressBar*>();
    assert(dial->isVisible() && !bar->isVisible());
    auto still=dial->grab().toImage();
    QTest::qWait(100);
    assert(still==dial->grab().toImage());
    window.findChild<QAction*>("pyramid")->trigger();
    auto pyramid=dial->grab().toImage();
    assert(still!=pyramid && dial->accessibleDescription().startsWith("Static Pyramid"));
    QTest::qWait(100);
    assert(pyramid==dial->grab().toImage());
    window.findChild<QAction*>("disk-stack")->trigger();
    auto stack=dial->grab().toImage();
    assert(stack!=pyramid && dial->accessibleDescription().startsWith("Static Disk Stack"));
    QTest::qWait(90);
    assert(stack==dial->grab().toImage());
    auto credit=window.findChild<QAbstractButton*>("brandCredit");
    // Hover still highlights the link text. The cube itself must stay still.
    const auto cube=QRect(0,0,32,credit->height());
    const auto resting=credit->grab(cube).toImage();
    QEnterEvent enter(QPointF(8,8),QPointF(8,8),QPointF(8,8));
    QApplication::sendEvent(credit,&enter);
    QTest::qWait(80);
    assert(credit->grab(cube).toImage()==resting);
    pause->click();
    window.findChild<QAction*>("classic")->trigger();
    assert(!bar->isVisible() && !dial->isVisible() && window.findChild<QLabel*>("scanMark")->isVisible());
    window.findChild<QAction*>("circular")->trigger();
    pause->click();
    QTest::qWait(80);
    assert(still==dial->grab().toImage() && starts==1 && requests.size()==1);
    release.release();
    waitForResults(window);
    assert(tabs->currentIndex()==2 && summary->accessibleName().contains("83.89 MB of 134.22 MB"));
    assert(items->model()->index(0,ItemModel::Size).data().toString().endsWith(" kB"));
    assert(tree->model()->index(0,TreeModel::Size).data().toString().endsWith(" MB"));
    tabs->setCurrentIndex(0);
    auto row20=window.findChild<QAbstractButton*>("file20");
    auto dir20=window.findChild<QAbstractButton*>("directory20");
    assert(row20->isVisible() && dir20->isVisible() && row20->isEnabled() && dir20->isEnabled());
    assert(row20->accessibleName().contains(" kB") && window.size()==QSize(840,680));
    window.resize(840,724);
    QApplication::processEvents();
    for (auto scroll:window.findChildren<QScrollArea*>()) if (scroll->isVisible()) {
        if (scroll->objectName()=="pageScroll") {
            assert(!scroll->horizontalScrollBar()->maximum() && !scroll->verticalScrollBar()->maximum());
            continue;
        }
        assert(scroll->verticalScrollBar()->maximum()>0 && !scroll->horizontalScrollBar()->maximum());
        scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
    }
    preview(window);
    ranks->setCurrentIndex(1);
    assert(!row20->isVisible() && window.findChild<QAbstractButton*>("file10")->isVisible());
    assert(!window.findChild<QAbstractButton*>("file11")->isVisible());
    ranks->setCurrentIndex(2);
    row20->click();
    assert(tabs->currentIndex()==1);
    auto selected=tree->currentIndex();
    const auto selectedName=selected.data();
    assert(selected.isValid());
    settings(window,[&](QDialog *d){
        assert(d->findChild<QComboBox*>("rankCount")->currentIndex()==2);
        d->findChild<QComboBox*>("sizeUnits")->setCurrentIndex(0);
        d->findChild<QComboBox*>("precision")->setCurrentIndex(1);
        d->findChild<QCheckBox*>("percentages")->click();
        d->findChild<QCheckBox*>("protectShutdown")->click();
    });
    assert(starts==1 && !tree->isColumnHidden(TreeModel::Share) && selected==tree->currentIndex());
    assert(summary->accessibleName().contains("80 MiB of 128 MiB") && row20->accessibleName().contains(" KiB"));
    assert(items->model()->index(0,ItemModel::Size).data().toString().endsWith(" KiB"));
    QTimer::singleShot(0,&window,[&]{
        auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        assert(dialog && dialog->findChild<QPlainTextEdit*>()->toPlainText().contains("80 MiB of 128 MiB"));
        dialog->reject();
    });
    window.findChild<QPushButton*>("details")->click();
    requests.clear();
    scan->click();
    QTest::qWait(30);
    assert(power()=="Sleep and shutdown locks off" && requests.empty());
    release.release();
    waitForResults(window);
    assert(starts==2 && tabs->currentIndex()==1 && tree->currentIndex().data()==selectedName);
    settings(window,[](QDialog *d){d->findChild<QCheckBox*>("protectSleep")->click();});
    scan->click();
    QTest::qWait(35);
    assert(power()=="Sleep lock unavailable · Shutdown lock off" && requests==QStringList{"sleep"});
    scan->click();
    release.release();
    waitForResults(window);
    settings(window,[](QDialog *d){
        d->findChild<QPushButton*>("restoreDefaults")->click();
        assert(d->findChild<QCheckBox*>("protectSleep")->isChecked() && d->findChild<QCheckBox*>("protectShutdown")->isChecked());
        assert(!d->findChild<QCheckBox*>("reducedMotion")->isChecked());
        assert(d->findChild<QComboBox*>("progressStyle")->currentText()=="Circular");
    });
    assert(starts==3 && ranks->currentIndex()==0 && profile->text()=="Balanced");
    requests.clear();
    scan->click();
    QTest::qWait(25);
    assert(requests==QStringList({"sleep","shutdown"}) && show->isVisible() && !show->isChecked());
    assert(!bar->isVisible() && dial->isVisible() && window.findChild<QAction*>("circular")->isChecked());
    release.release();
    waitForResults(window);
    assert(window.close());
}
