// The embedded installer must be testable under the desktop's normal
// read-only restrictions. Substitute a local text fixture for the host
// command. No systemd, pkexec, pacman, sudo or authentication here.
#include "window.hpp"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTest>
#include <QThread>
#include <atomic>
#include <cassert>
#include <semaphore>
#include <unistd.h>

using namespace lens;

static void checkHostQueries(QWidget &owner,const QByteArray &bytes) {
    // A slow package query may finish after the user dismissed the dialog.
    // No real launcher, package manager or authentication agent is used.
    enum Case {Dismiss,Changed,Embedded,External};
    for (auto trial:{Dismiss,Changed,Embedded,External}) {
        struct Probe {
            std::binary_semaphore started{0},resume{0},finished{0};
            std::atomic<int> opened{0},startedChild{0};
        };
        auto probe=std::make_shared<Probe>();
        HelperSetup setup;
        setup.manager=HelperSetup::Manager::Pacman;
        setup.usesHostCommands=true;
        setup.package=[bytes]{return bytes;};
        setup.inspect=[trial,probe]{
            assert(QThread::currentThread()!=qApp->thread());
            if (probe->startedChild) return HelperSetup::Status{HelperSetup::Current,version};
            probe->started.release();
            assert(probe->resume.try_acquire_for(std::chrono::seconds(4)));
            probe->finished.release();
            return trial==Changed?HelperSetup::Status{HelperSetup::Other,"99.0.0"}:HelperSetup::Status{};
        };
        setup.openTerminal=[probe](const QStringList &){
            assert(QThread::currentThread()!=qApp->thread());
            ++probe->opened;
            return true;
        };
        setup.runEmbedded=[probe](QProcess &child,const QStringList &){
            assert(QThread::currentThread()==qApp->thread());
            ++probe->startedChild;
            child.start("/bin/sh",{"-c","exit 0"});
        };
        QTimer::singleShot(0,&owner,[&]{
            auto dialog=owner.findChild<QDialog*>("helperDialog");
            auto start=dialog->findChild<QPushButton*>("startHelperInstall");
            auto external=dialog->findChild<QPushButton*>("externalHelperInstall");
            auto label=dialog->findChild<QLabel*>("helperInstructions");
            (trial==External?external:start)->click();
            assert(probe->started.try_acquire_for(std::chrono::seconds(4)));
            assert(!external->isEnabled() && !start->isEnabled() && !probe->startedChild && !probe->opened);
            if (trial!=Dismiss) {
                probe->resume.release();
                auto expected=trial==Changed?"has changed":trial==Embedded?"is installed":"Review the terminal";
                assert(QTest::qWaitFor([&]{return label->text().contains(expected);}));
            }
            assert(dialog->close());
        });
        setup.install(&owner,false);
        if (trial==Dismiss) probe->resume.release();
        assert(probe->finished.try_acquire_for(std::chrono::seconds(4)));
        QApplication::processEvents();
        assert(probe->opened==(trial==External) && probe->startedChild==(trial==Embedded));
    }
}

void testTerminal(void (*preview)(QWidget &)) {
    auto bytes=HelperSetup::bundled(HelperSetup::Manager::Pacman);
    if (bytes.isEmpty()) bytes="synthetic fixture";
    HelperSetup::Status status;
    QWidget owner;
    owner.resize(710,540);
    owner.show();
    checkHostQueries(owner,bytes);
    enum Trial {Install, Decline, Denied, Missing, Mismatch, Error, Stale, FailedHook, TwoQuestions, Selection};
    for (auto trial:{Install,Decline,Denied,Missing,Mismatch,Error,Stale,FailedHook,TwoQuestions,Selection}) {
        const bool upgrade=trial!=Decline;
        status=upgrade?HelperSetup::Status{HelperSetup::Older,"0.10.1"}:HelperSetup::Status{};
        int opened=0,started=0;
        auto setup=HelperSetup{[&]{return status;},[&]{return bytes;},
            [&](const QStringList &argv){
                ++opened;
                assert(argv.last(5).first()=="/usr/bin/sudo" && argv.last(4).first()=="/usr/bin/pacman");
                return true;
            },HelperSetup::Manager::Pacman,[&](QProcess &child,const QStringList &args) {
                ++started;
                assert(args.contains("--pipe") && args.contains("--wait") && args.contains("--user"));
                assert(args.contains("--expand-environment=no") && args.contains("--no-ask-password"));
                assert(args.contains("/usr/bin/script") && args.contains("--echo=never"));
                assert(args.at(args.indexOf("--log-out")+1)=="/dev/null");
                assert(args.contains("LC_ALL=C") && args.contains("-i") && args.contains("SHELL=/usr/bin/bash"));
                const auto path=args.last().section(' ',-1);
                assert(args.last()=="exec /usr/bin/pkexec --disable-internal-agent /usr/bin/pacman --color never -U --needed "+path);
                assert(path.startsWith(QString("/proc/%1/fd/").arg(getpid())));
                QFile archive(path);
                assert(archive.open(QIODevice::ReadOnly) && archive.readAll()==bytes);
                assert(owner.findChild<QPlainTextEdit*>("helperCommand")->toPlainText().endsWith(" "+path));
                if (trial==Missing) {child.start("/nonexistent/disklens-fake-command",QStringList{});return;}
                QString fixture=trial==Denied?"exit 126":trial==Error?"echo 'test error'; exit 1":
                    QString(R"SH(
printf '\033[1mloading packages...\033[0m\r\nresolving dependencies...\r\n'
printf 'looking for conflicting packages...\r\n\r\n'
printf 'Package          Old Version   New Version   Net Change\r\n'
printf 'disklens-admin   0.10.1       %s       0.00 MiB\r\n\r\n' "$1"
printf 'Total Installed Size:  0.39 MiB\r\n\r\n'
printf ':: Proceed with installation? [Y/'
sleep .05
printf 'n] \033[?25h'
read -r answer
test "$answer" = y || exit 1
printf 'checking keys in keyring\rchecking package integrity\r\n'
printf 'upgrading disklens-admin...\r\nrunning post-transaction hooks...\r\n'
)SH");
                if (trial==FailedHook) fixture+="echo 'hook failed'; exit 1\n";
                if (trial==Selection) fixture=R"SH(
printf 'Enter a selection (default=1): '
if read -r reply; then echo "unexpected reply"; exit 82; fi
printf 'Input ended.\n'
sleep .2
exit 1
)SH";
                if (trial==TwoQuestions) fixture+=R"SH(
for i in $(seq 1 550); do echo "progress $i"; done
printf 'Continue? [y/N] '
read -r answer
test "$answer" = n && exit 126
exit 82
)SH";
                child.start("/bin/sh",{"-c",fixture,"fixture",version});
            }};
        QTimer::singleShot(0,&owner,[&]{
            auto dialog=owner.findChild<QDialog*>("helperDialog");
            assert(dialog && QApplication::activeModalWidget()==dialog);
            auto button=[&](const char *name){return dialog->findChild<QPushButton*>(name);};
            auto start=button("startHelperInstall"),close=button("closeHelper");
            auto yes=button("confirmHelperInstall"),no=button("declineHelperInstall");
            auto external=button("externalHelperInstall"),back=button("reviewHelperInstall");
            auto log=dialog->findChild<QPlainTextEdit*>("helperTerminal");
            auto label=dialog->findChild<QLabel*>("helperInstructions");
            assert(start->text()==(upgrade?"Update here":"Install here"));
            assert(external->isVisible() && log->isHidden() && log->isReadOnly());
            auto fits=[&]{
                assert(dialog->width()<=owner.width() && dialog->height()<=owner.height());
                for (auto b:dialog->findChildren<QPushButton*>())
                    if (b->isVisible()) assert(dialog->rect().contains(b->geometry()));
            };
            fits();
            if (trial==Install) preview(*dialog);
            const auto original=start->geometry();
            if (trial==Stale) status={HelperSetup::Other,"999.0.0"};
            start->click();
            if (trial==Stale) {
                assert(!started && !opened && !start->isEnabled() && !external->isEnabled());
                close->click();
                return;
            }
            assert(started==1 && !opened && start->isHidden() && log->isVisible());
            assert(external->isHidden() && !close->isEnabled() && yes->isHidden());
            auto end=button("endHelperInput");
            if (trial==Selection) {
                assert(QTest::qWaitFor([&]{return end->isVisible();}));
                assert(yes->isHidden() && no->isHidden() && !dialog->close() && !opened);
                fits();
                preview(*dialog);
                QTest::keyClicks(log,"1");
                end->click();
                assert(end->isHidden() && !close->isEnabled() && !dialog->close());
                assert(QTest::qWaitFor([&]{return log->toPlainText().contains("Input ended.");}));
                assert(!log->toPlainText().contains("unexpected reply"));
            }
            if (trial==Install || trial==Decline || trial==Mismatch || trial==FailedHook || trial==TwoQuestions) {
                QTest::keyClicks(log,"y");
                assert(QTest::qWaitFor([&]{return yes->isVisible();}));
                assert(end->isHidden());
                assert(no->isVisible() && !log->toPlainText().contains(QChar(27)));
                assert(log->toPlainText().endsWith("[Y/n] "));
                assert(!yes->geometry().intersects(original));
                fits();
                if (trial==Install) preview(*dialog);
                QTest::keyClick(dialog,Qt::Key_Escape);
                assert(!dialog->close() && dialog->isVisible());
                if (trial==Install || trial==FailedHook) {
                    // The marker can be written before the final hooks finish.
                    status={HelperSetup::Current,version};
                    qApp->applicationStateChanged(Qt::ApplicationActive);
                    assert(!close->isEnabled() && !label->text().contains("is installed"));
                }
                (trial==Decline?no:yes)->click();
                assert(yes->isHidden() && no->isHidden());
                if (trial==TwoQuestions) {
                    assert(QTest::qWaitFor([&]{return no->isVisible();}));
                    assert(log->blockCount()<=500 && log->toPlainText().endsWith("Continue? [y/N] "));
                    assert(!log->toPlainText().contains("loading packages"));
                    no->click();
                }
            }
            assert(QTest::qWaitFor([&]{return close->isEnabled();}));
            assert(close->isVisible() && !opened);
            fits();
            if (trial==Install) {
                assert(back->isHidden() && label->text().contains(QString(version)+" is installed"));
                assert(dialog->findChild<QLabel*>("heading")->text()=="Update complete");
                assert(log->toPlainText().contains("running post-transaction hooks"));
                assert(!log->toPlainText().contains("checking keys"));
                preview(*dialog);
            } else if (trial==FailedHook) {
                assert(back->isHidden() && label->text().contains("error") && log->toPlainText().contains("hook failed"));
                assert(!label->text().contains("is installed"));
            } else {
                assert(back->isVisible() && !label->text().contains("is installed"));
                if (trial==Decline || trial==Denied || trial==TwoQuestions) assert(label->text().contains("cancelled"));
                else if (trial==Mismatch) assert(label->text().contains("couldn’t confirm"));
                else assert(label->text().contains("external terminal",Qt::CaseInsensitive));
                back->click();
                assert(external->isVisible() && start->isEnabled() && log->isHidden());
                if (trial==Missing || trial==Selection) {
                    external->click();
                    assert(opened==1 && !start->isEnabled());
                }
            }
            close->click();
        });
        setup.install(&owner,upgrade);
        assert(started==(trial!=Stale) && opened==(trial==Missing || trial==Selection));
    }
}
