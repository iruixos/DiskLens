// Real Qt review and terminal, synthetic package tools. No host installation,
// package database or administrator authentication is used by this test.
#include "window.hpp"
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTest>
#include <cassert>
#include <fcntl.h>
#include <unistd.h>

using namespace lens;
using Manager=HelperSetup::Manager;

namespace {
void selection() {
    const auto all=[](const QString &){return true;};
    const auto absent=[](const QString &){return false;};
    const auto dnf=[](const QString &path){return path=="/usr/bin/dnf";};
    for (auto os:{"arch","cachyos"})
        assert(HelperSetup::select(os,"x86_64",false,all)==Manager::Pacman);
    for (auto os:{"debian","linuxmint","ubuntu"})
        assert(HelperSetup::select(os,"x86_64",false,all)==Manager::Dpkg);
    assert(HelperSetup::select("fedora","x86_64",false,all)==Manager::Dnf);
    assert(HelperSetup::select("fedora","x86_64",true,all)==Manager::Ostree);
    for (bool atomic:{false,true}) {
        assert(HelperSetup::select("bazzite","x86_64",atomic,all)==Manager::Ostree);
        assert(HelperSetup::select("bazzite","x86_64",atomic,dnf)==Manager::Unsupported);
        for (auto os:{"arch","cachyos","debian","ubuntu","linuxmint","fedora","bazzite"}) {
            assert(HelperSetup::select(os,"x86_64",atomic,absent)==Manager::Unsupported);
            assert(HelperSetup::select(os,"aarch64",atomic,all)==Manager::Unsupported);
        }
    }
    assert(HelperSetup::select("fedora","x86_64",true,dnf)==Manager::Unsupported);
    assert(HelperSetup::select("mystery","x86_64",false,all)==Manager::Unsupported);
    assert(HelperSetup::bundled(Manager::Unsupported).isEmpty());
    assert(HelperSetup::installed(version).state==HelperSetup::Current);
    assert(HelperSetup::checksPoolMembers("0.10.1") && HelperSetup::checksPoolMembers("1.0.0"));
    for (auto earlier:{"0.10.0","0.10.1rc1","","invalid"}) assert(!HelperSetup::checksPoolMembers(earlier));
    for (auto earlier:{"0.9.99","0.10.0alpha1","0.10.0alpha3","0.10.0alpha4","0.10.0beta1","0.10.0rc1",
                       "0.10.0","0.10.1","1.0.0","1.1.0beta11"})
        assert(HelperSetup::installed(earlier).state==HelperSetup::Older);
    for (auto newer:{"999.0.0alpha10","999.0.0beta1","999.0.0rc1","999.0.0"})
        assert(HelperSetup::installed(newer).state==HelperSetup::Other);
    for (auto bad:{"","bad","0.10.0alpha0","0.01.1","0.2.3-1","0.1.0\n","0.1.0alpha99999999999999"}) {
        auto result=HelperSetup::installed(bad);
        assert(result.state==HelperSetup::Other && result.version.isEmpty());
    }
}

void deployments() {
    auto entry=[](bool booted,QString packages) {
        return QString(R"({"booted":%1,"osname":"fedora","requested-local-packages":[%2]})")
                .arg(booted?"true":"false",packages);
    };
    auto rpm=[](QString v){return "\"disklens-admin-"+v+"-1.x86_64\"";};
    const auto active=HelperSetup::installed("0.9.0alpha2");
    auto probe=[&](QString list){
        return HelperSetup::deployment(active,("{\"deployments\":["+list+"]}").toUtf8());
    };
    const auto old=rpm("0.9.0~alpha2"),next=rpm("0.10.0~alpha4");
    const auto running=entry(true,old);
    auto pending=probe(entry(false,next)+","+running);
    assert(pending.state==HelperSetup::Pending && pending.version=="0.10.0alpha4");
    const auto beta=entry(false,rpm("0.10.0~beta1"));
    const auto upgraded=HelperSetup::deployment(HelperSetup::installed("0.10.0alpha4"),
        ("{\"deployments\":["+beta+","+entry(true,next)+"]}").toUtf8());
    assert(upgraded.state==HelperSetup::Pending && upgraded.version=="0.10.0beta1");
    const auto candidate=entry(false,rpm("0.10.0~rc1"));
    const auto staged=HelperSetup::deployment(HelperSetup::installed("0.10.0beta1"),
        ("{\"deployments\":["+candidate+","+entry(true,rpm("0.10.0~beta1"))+"]}").toUtf8());
    assert(staged.state==HelperSetup::Pending && staged.version=="0.10.0rc1");
    // On Atomic desktops the RC keeps running until the new deployment boots.
    const auto finalRpm=rpm("0.10.0"),rcRpm=rpm("0.10.0~rc1");
    const auto awaitingBoot=HelperSetup::deployment(HelperSetup::installed("0.10.0rc1"),
        ("{\"deployments\":["+entry(false,finalRpm)+","+entry(true,rcRpm)+"]}").toUtf8());
    assert(awaitingBoot.state==HelperSetup::Pending && awaitingBoot.version=="0.10.0");
    const auto finalHelper=HelperSetup::installed("0.10.0");
    const auto afterBoot=HelperSetup::deployment(finalHelper,
        ("{\"deployments\":["+entry(true,finalRpm)+","+entry(false,rcRpm)+"]}").toUtf8());
    assert(afterBoot.state==finalHelper.state && afterBoot.version=="0.10.0");
    const auto patch=entry(false,rpm(version));
    const auto stagedPatch=HelperSetup::deployment(finalHelper,
        ("{\"deployments\":["+patch+","+entry(true,finalRpm)+"]}").toUtf8());
    assert(stagedPatch.state==HelperSetup::Pending && stagedPatch.version==version);
    const auto previous=entry(true,rpm("0.10.1"));
    const auto upgrade=HelperSetup::deployment(HelperSetup::installed("0.10.1"),
        ("{\"deployments\":["+patch+","+previous+"]}").toUtf8());
    assert(upgrade.state==HelperSetup::Pending && upgrade.version==version);
    const auto rebooted=HelperSetup::deployment(HelperSetup::installed(version),
        ("{\"deployments\":["+entry(true,rpm(version))+","+entry(false,rpm("0.10.1"))+"]}").toUtf8());
    assert(rebooted.state==HelperSetup::Current && rebooted.version==version);
    auto qualified=QString("\"")+QString(64,'a')+":disklens-admin-0:0.10.0~alpha4-1.fc45.x86_64\"";
    assert(probe(entry(false,qualified)+","+running).state==HelperSetup::Pending);
    assert(probe(entry(false,"\"disklens-admin-bad\"")+","+running).state==HelperSetup::UnknownDeployment);
    assert(probe(entry(false,next).remove("\"osname\":\"fedora\",")+","+running).state==
           HelperSetup::UnknownDeployment);
    assert(probe(running+","+entry(false,next)).state==HelperSetup::Older); // rollback
    assert(probe(entry(false,old+",\"other\"")+","+running).state==HelperSetup::Older);
    assert(probe(entry(false,"")+","+running).state==HelperSetup::PendingRemoval);
    assert(probe(entry(false,next)).state==HelperSetup::UnknownDeployment);
    assert(probe(entry(false,next).replace("fedora","other")+","+running).state==HelperSetup::UnknownDeployment);
    assert(probe(entry(false,next).replace("{","{\"finalization-locked\":true,")+","+running).state==
           HelperSetup::UnknownDeployment);
    assert(probe(entry(false,next+","+old)+","+running).state==HelperSetup::UnknownDeployment);
    for (auto bad:{"","not-json","{}","{\"deployments\":[{\"booted\":false}]}","{\"deployments\":[]}"})
        assert(HelperSetup::deployment({},bad).state==HelperSetup::UnknownDeployment);
    auto empty=entry(true,"");
    auto state=HelperSetup::deployment({},("{\"deployments\":["+entry(false,next)+","+empty+"]}").toUtf8());
    assert(state.state==HelperSetup::Pending && state.version=="0.10.0alpha4");
    auto booted=HelperSetup::deployment(HelperSetup::installed(version),
        ("{\"deployments\":["+entry(true,next)+","+entry(false,old)+"]}").toUtf8());
    assert(booted.state==HelperSetup::Current);
}


void exercise(Manager manager,bool upgrade,void (*preview)(QWidget &)) {
    const bool atomic=manager==Manager::Ostree,dnf=manager==Manager::Dnf;
    auto bytes=HelperSetup::bundled(manager);
    if (bytes.isEmpty()) bytes=dnf || atomic?"mock rpm":"mock deb";
    const auto asset=HelperSetup::packageName(manager);
    auto state=upgrade?HelperSetup::installed("0.9.0"):HelperSetup::Status{};
    QWidget owner;
    owner.resize(710,540);
    owner.show();
    int starts=0;
    HelperSetup setup{[&]{return state;},[&]{return bytes;},
        [](const QStringList &){assert(false);return false;},manager,
        [&](QProcess &child,const QStringList &args) {
            assert(++starts==1);
            assert(args.contains("--user") && args.contains("--expand-environment=no"));
            assert(args.contains("/usr/bin/pkexec") && args.contains("--disable-internal-agent"));
            assert(!args.contains("/usr/bin/script") && !args.contains("/usr/bin/sudo") &&
                   !args.contains("SHELL=/usr/bin/bash"));
            assert(!args.contains("-y") && !args.contains("--nogpgcheck") && !args.contains("--reboot"));
            QString path;
            if (dnf || atomic) {
                assert(args.contains("/usr/bin/systemd-run"));
                const auto property="--property=LoadCredential="+asset+":";
                auto matches=args.filter(property);
                assert(matches.size()==1 && matches.first().startsWith(property));
                path=matches.first().mid(property.size());
                assert(args.last()=="${CREDENTIALS_DIRECTORY}/"+asset);
                assert(args.contains("--uninstall=disklens-admin")==(atomic && upgrade));
                if (atomic) assert(args.contains("/usr/bin/rpm-ostree") && args.contains("--cache-only") &&
                                   !args.contains("/usr/bin/dnf"));
                else assert(args.contains("/usr/bin/dnf") && args.contains("--disablerepo=*") &&
                            args.contains("--no-allow-downgrade"));
            } else {
                assert(args.contains("/usr/bin/dpkg") && args.contains("--refuse-downgrade"));
                assert(args.at(args.size()-2)=="--install");
                path=args.last();
            }
            assert(path.startsWith(QString("/proc/%1/fd/").arg(getpid())));
            auto command=owner.findChild<QPlainTextEdit*>("helperCommand")->toPlainText();
            assert(command.contains(path) && command.contains("/usr/bin/pkexec --disable-internal-agent"));
            QFile input(path);
            assert(input.open(QIODevice::ReadOnly) && input.readAll()==bytes);
            constexpr int expected=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
            assert(fcntl(input.handle(),F_GET_SEALS)==expected);
            const auto script=dnf?R"SH(
printf 'Transaction Summary:\n  Installing: disklens-admin\n\033]9;4;3;0'
sleep .02
printf '\033\\Is this ok [y/'
sleep .02
printf 'N]: '
read -r answer
test "$answer" = y || exit 1
printf '\033P+q6E616D65\033\\Complete!\n'
)SH":atomic?R"SH(
printf 'Checking out packages... done\nWriting OSTree commit... done\nStaging deployment... done\n'
printf 'Changes queued for next boot.\n'
)SH":"printf 'Setting up disklens-admin ...\\n'";
            child.start("/bin/sh",{"-c",script});
        }};
    QTimer::singleShot(0,&owner,[&]{
        auto dialog=owner.findChild<QDialog*>("helperDialog");
        assert(dialog && QApplication::activeModalWidget()==dialog);
        auto button=[&](const char *name){return dialog->findChild<QPushButton*>(name);};
        auto start=button("startHelperInstall"),close=button("closeHelper");
        auto yes=button("confirmHelperInstall"),no=button("declineHelperInstall");
        auto log=dialog->findChild<QPlainTextEdit*>("helperTerminal");
        auto label=dialog->findChild<QLabel*>("helperInstructions");
        auto fits=[&] {
            QApplication::processEvents();
            assert(dialog->width()<=owner.width() && dialog->height()<=owner.height());
            for (auto b:dialog->findChildren<QPushButton*>())
                if (b->isVisible()) assert(dialog->rect().contains(b->geometry()));
        };
        assert(start->text()==(upgrade?"Update here":"Install here"));
        assert(button("externalHelperInstall")->isVisible());
        assert(label->text().contains(setup.managerName()));
        assert(dialog->findChild<QLabel*>("settingsAccent")->text()==asset);
        assert(!starts && log->isHidden() && yes->isHidden());
        fits();
        if (!upgrade) preview(*dialog);
        auto original=start->geometry();
        start->click();
        if (dnf) {
            assert(starts==1 && log->isVisible());
            assert(QTest::qWaitFor([&]{return yes->isVisible();}));
            assert(log->toPlainText().endsWith("[y/N]: ") && !log->toPlainText().contains("9;4;3"));
        } else {
            assert(!starts && yes->isVisible() && no->isVisible() && no->hasFocus());
            no->click();
            assert(!starts && start->isVisible() && yes->isHidden());
            start->click();
        }
        fits();
        assert(!yes->geometry().intersects(original));
        yes->click();
        state={atomic?HelperSetup::Pending:HelperSetup::Current,version};
        assert(starts==1 && !close->isEnabled());
        assert(QTest::qWaitFor([&]{return close->isEnabled();}));
        fits();
        assert(!log->toPlainText().contains(QChar(27)) && !log->toPlainText().contains("6E616D65"));
        assert(log->isVisible() && log->isReadOnly() && close->isVisible() && yes->isHidden());
        if (atomic) {
            assert(dialog->findChild<QLabel*>("heading")->text()=="Restart required");
            assert(label->text().contains(QString(version)+" is staged") && !label->text().contains("is installed"));
            if (!upgrade) preview(*dialog);
        } else assert(label->text().contains(QString(version)+" is installed"));
        close->click();
    });
    setup.install(&owner,upgrade);
    assert(starts==1);
}

void terminalFallback(Manager manager,bool embedded) {
    const bool atomic=manager==Manager::Ostree;
    auto bytes=HelperSetup::bundled(manager);
    if (bytes.isEmpty()) bytes=manager==Manager::Dpkg?"mock deb":"mock rpm";
    QWidget owner;
    owner.resize(710,540);
    owner.show();
    int opens=0;
    HelperSetup setup{[]{return HelperSetup::Status{};},[&]{return bytes;},
        [&](const QStringList &args) {
            ++opens;
            assert(args.at(7)=="/usr/bin/sudo" && !args.contains("/usr/bin/pkexec"));
            assert((args.at(6)=="rpm-ostree")==atomic);
            assert(args.contains("--cache-only")==atomic && !args.contains("--reboot"));
            assert(args.contains("/usr/bin/dpkg")==(manager==Manager::Dpkg));
            assert(args.contains("/usr/bin/dnf")==(manager==Manager::Dnf));
            return true;
        },manager};
    if (embedded) setup.runEmbedded=[](QProcess &,const QStringList &){assert(false);};
    QTimer::singleShot(0,&owner,[&]{
        auto dialog=owner.findChild<QDialog*>("helperDialog");
        auto button=[&](const char *name){return dialog->findChild<QPushButton*>(name);};
        auto start=button("startHelperInstall"),external=button("externalHelperInstall");
        auto preview=dialog->findChild<QPlainTextEdit*>("helperCommand");
        auto trigger=embedded?external:start;
        auto original=preview->toPlainText();
        assert(external->isVisible()==embedded);
        assert(original.startsWith(embedded?"/usr/bin/pkexec ":"/usr/bin/sudo "));
        trigger->click();
        if (manager!=Manager::Dnf) {
            assert(!opens && button("declineHelperInstall")->isVisible());
            assert(preview->toPlainText().startsWith("/usr/bin/sudo "));
            button("declineHelperInstall")->click();
            assert(!opens && trigger->isVisible() && external->isVisible()==embedded);
            assert(preview->toPlainText()==original);
            trigger->click();
            button("confirmHelperInstall")->click();
        }
        assert(opens==1 && !start->isEnabled() && !external->isEnabled());
        assert(preview->toPlainText().startsWith("/usr/bin/sudo "));
        button("closeHelper")->click();
    });
    setup.install(&owner,false);
    assert(opens==1);
}

void standalone(Manager manager) {
    QWidget owner;
    owner.resize(710,540);
    owner.show();
    HelperSetup setup;
    setup.manager=manager;
    setup.package=[]{return QByteArray{};};
    QTimer::singleShot(0,&owner,[&]{
        auto dialog=owner.findChild<QDialog*>("helperDialog");
        assert(dialog && !dialog->findChild<QPushButton*>("startHelperInstall"));
        auto command=dialog->findChild<QPlainTextEdit*>("helperCommand")->toPlainText();
        auto file=HelperSetup::packageName(manager);
        assert(command.startsWith("sha256sum -c "+file+".sha256 &&\nsudo "));
        assert(command.endsWith(" ./"+file) && !command.contains("/proc/") && !command.contains("pacman"));
        assert(command.contains("--uninstall=disklens-admin")==(manager==Manager::Ostree));
        dialog->reject();
    });
    setup.install(&owner,true);
}

void pendingSettings() {
    for (auto state:{HelperSetup::Pending,HelperSetup::PendingRemoval,HelperSetup::UnknownDeployment}) {
        HelperSetup setup;
        setup.manager=Manager::Ostree;
        setup.inspect=[&]{return HelperSetup::Status{state,version};};
        QLabel description;
        QPushButton install;
        showHelperSetup(&description,&install,setup.manager,setup.inspect(),false);
        assert(install.isHidden());
        assert(description.text().contains(state==HelperSetup::UnknownDeployment?"rpm-ostree":"Restart required"));
    }
}
}

void testHelperPackages(void (*preview)(QWidget &)) {
    selection();
    deployments();
    pendingSettings();
    for (auto manager:{Manager::Dpkg,Manager::Dnf,Manager::Ostree}) {
        exercise(manager,false,preview);
        exercise(manager,true,preview);
        terminalFallback(manager,false);
        terminalFallback(manager,true);
        standalone(manager);
    }
}
