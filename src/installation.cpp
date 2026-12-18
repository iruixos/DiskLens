#include "installation.hpp"
#include "background.hpp"
#include "helper_terminal.hpp"
#include "theme.hpp"
#include "window.hpp"
#include <QApplication>
#include <QCloseEvent>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace lens {
namespace {
constexpr auto versionMarker="/usr/share/disklens/admin-version";
constexpr auto shell="/usr/bin/bash";

using Manager=HelperSetup::Manager;

// Use the host tools and libraries even when running a bundled Qt AppImage.
void setHostEnvironment(QProcess &process) {
    auto env=QProcessEnvironment::systemEnvironment();
    for (auto key:{"LD_LIBRARY_PATH","LD_PRELOAD","QT_PLUGIN_PATH","QT_QPA_PLATFORM_PLUGIN_PATH","APPDIR","APPIMAGE"})
        env.remove(key);
    env.insert("LC_ALL","C");
    process.setProcessEnvironment(env);
}

// Ignore stdin and bound the wait for local queries and terminal startup.
std::optional<QString> hostCommand(QString program,QStringList args) {
    QProcess process;
    setHostEnvironment(process);
    process.setStandardInputFile(QProcess::nullDevice());
    process.setWorkingDirectory("/");
    process.start(program,args,QIODevice::ReadOnly);
    if (!process.waitForFinished(2000)) {
        process.kill();
        process.waitForFinished(500);
        return {};
    }
    if (process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) return {};
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

HelperSetup::Status inspectPackage(Manager manager) {
    QString markerText;
    QFile marker(versionMarker);
    if (marker.open(QIODevice::ReadOnly)) markerText=QString::fromLatin1(marker.read(64)).trimmed();
    // Only early Arch helpers predate the marker. Never probe other hosts
    // with pacman or rely on an OS-specific comparator.
    if (markerText.isEmpty() && manager==Manager::Pacman) {
        const auto result=hostCommand("/usr/bin/pacman",{"-Q","disklens-admin"}).value_or(QString{});
        if (result.startsWith("disklens-admin ")) markerText=result.section(' ',1,1).section('-',0,0);
    }
    HelperSetup::Status state;
    const QFileInfo scanner("/usr/libexec/disklens-scan");
    if (!markerText.isEmpty()) state=HelperSetup::installed(markerText);
    else if (scanner.exists() || marker.exists()) state.state=HelperSetup::Other;
    if (state.state!=HelperSetup::Missing && (!scanner.isFile() || !scanner.isExecutable()))
        state.state=HelperSetup::Incomplete;
    // An interrupted dpkg transaction may have unpacked the marker without
    // configuring the package. Let the system resolve it before offering setup.
    if (manager==Manager::Dpkg && state.state!=HelperSetup::Missing &&
        hostCommand("/usr/bin/dpkg-query",{"-W","--showformat=${db:Status-Status}","disklens-admin"})!="installed")
        return {HelperSetup::Incomplete,{}};
    if (manager==Manager::Ostree) {
        const auto json=hostCommand("/usr/bin/rpm-ostree",{"status","--json"});
        return HelperSetup::deployment(state,json.value_or(QString{}).toUtf8());
    }
    return state;
}

// Give the package manager immutable bytes from the Qt resource. Keep
// descriptors alive across dialog closes to prevent reassignment while
// another terminal is waiting for confirmation.
QString packagePath(Manager manager,const QByteArray &bytes) {
    struct Sealed {int fd=-1; QByteArray digest;};
    // Only the UI thread calls this function. Each format has a fixed slot.
    static std::array<Sealed,3> slotsByType;
    if (bytes.isEmpty() || manager==Manager::Unsupported) return {};
    auto &slot=slotsByType[manager==Manager::Pacman?0:manager==Manager::Dpkg?1:2];
    const auto hash=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    if (slot.fd<0) {
        int fd=memfd_create("disklens-admin",MFD_CLOEXEC|MFD_ALLOW_SEALING);
        if (fd<0) return {};
        constexpr auto seals=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
        if (write(fd,bytes.constData(),bytes.size())!=bytes.size() ||
            fcntl(fd,F_ADD_SEALS,seals)<0 || lseek(fd,0,SEEK_SET)<0) {
            close(fd);
            return {};
        }
        slot={fd,hash};
    }
    if (hash!=slot.digest) return {};
    return QString("/proc/%1/fd/%2").arg(getpid()).arg(slot.fd);
}

QStringList transaction(Manager manager,bool upgrade,bool embedded,const QString &path) {
    const bool rpm=manager==Manager::Dnf || manager==Manager::Ostree;
    QStringList command;
    if (embedded) command<<"/usr/bin/pkexec"<<"--disable-internal-agent";
    else command<<(path.isEmpty()?"sudo":"/usr/bin/sudo");
    const auto name=HelperSetup::packageName(manager);
    QString file=path.isEmpty()?"./"+name:path;
    if (rpm && !path.isEmpty()) {
        // Both clients recognize a local RPM by its suffix. Have the system
        // manager expose the sealed bytes as a read-only, per-transaction
        // file. No writable staging directory, shell or persistent service.
        command<<"/usr/bin/systemd-run"<<"--wait"<<"--pipe"<<"--quiet"<<"--collect"
               <<"--service-type=exec"<<"--no-ask-password"<<"--setenv=LC_ALL=C"<<"--setenv=TERM=dumb"
               <<"--property=LoadCredential="+name+":"+path<<"--";
        file="${CREDENTIALS_DIRECTORY}/"+name;
    }
    switch (manager) {
    case Manager::Pacman:
        command<<(path.isEmpty()?"pacman":"/usr/bin/pacman");
        if (embedded) command<<"--color"<<"never";
        command<<"-U"<<"--needed";
        break;
    case Manager::Dpkg:
        command<<"/usr/bin/dpkg"<<"--refuse-downgrade"<<"--install";
        break;
    case Manager::Dnf:
        command<<"/usr/bin/dnf"<<"--disablerepo=*"<<"install"<<"--no-allow-downgrade";
        break;
    case Manager::Ostree:
        // A local layer should not refresh the OS image or fetch an update.
        command<<"/usr/bin/rpm-ostree"<<"install"<<"--cache-only";
        if (upgrade) command<<"--uninstall=disklens-admin";
        break;
    default: return {};
    }
    return command<<file;
}

// All words come from the fixed commands above, the build version and an
// integer descriptor. Quote the literal dollar expression for systemd and
// keep the DNF wildcard out of shell globbing, including on Copy command.
QString shellCommand(QStringList words) {
    for (auto &word:words) {
        if (word.contains(QRegularExpression("[^A-Za-z0-9./_:=-]")))
            word="'"+word.replace("'","'\\''")+"'";
    }
    return words.join(' ');
}

QStringList withCompletionNotice(const QStringList &command,bool atomic) {
    // Run as the desktop user. Bash -p ignores startup hooks and imported
    // functions. Only the previewed command runs through sudo, with its
    // original arguments and terminal intact. Never evaluate the preview.
    // Catch Ctrl+C here so the foreground installer can finish handling it.
    static constexpr auto script=R"SH(
version=$1
marker=$2
shift 2
trap ':' INT
"$@"
status=$?
echo
if [ "$status" -eq 0 ]; then
    if [ "$marker" = rpm-ostree ]; then
        echo "rpm-ostree finished. Check Settings > About, then restart your computer to activate the new deployment."
    elif [ -r "$marker" ] && IFS= read -r installed < "$marker" && [ "$installed" = "$version" ]; then
        echo "DiskLens admin helper $version is installed."
    else
        echo "DiskLens could not confirm the helper version. Check Settings > About."
        status=1
    fi
elif [ "$status" -eq 130 ]; then
    echo "DiskLens admin helper setup was interrupted."
else
    echo "DiskLens admin helper setup was cancelled or failed. See the messages above."
fi
echo "You can safely close this terminal window."
if [ -t 0 ] && [ "$0" = disklens-wait ]; then
    read -r -p "Press Enter to close." _
fi
exit "$status"
)SH";
    return QStringList{shell,"-p","-c",script,"disklens-helper-setup",version,atomic?"rpm-ostree":versionMarker}+command;
}

QStringList serviceOptions() {
    return {"--user","--service-type=exec","--collect","--no-ask-password",
            "--expand-environment=no","--unit=disklens-helper-setup-"+QString::number(getpid())};
}

bool startTerminal(const QStringList &command) {
    if (!QFileInfo::exists(shell) || !QFileInfo::exists("/usr/bin/sudo") ||
        !QFileInfo::exists("/usr/bin/systemd-run")) return false;
    // Leave the fixed script and positional parameters intact for Bash.
    auto args=serviceOptions();
    args<<"--";
    if (QFileInfo::exists("/usr/bin/konsole"))
        args<<"/usr/bin/konsole"<<"--separate"<<"--hold"<<"-e";
    else if (QFileInfo::exists("/usr/bin/alacritty"))
        args<<"/usr/bin/alacritty"<<"--hold"<<"-e";
    else {
        if (QFileInfo::exists("/usr/bin/gnome-terminal")) args<<"/usr/bin/gnome-terminal"<<"--wait"<<"--";
        else if (QFileInfo::exists("/usr/bin/ptyxis")) args<<"/usr/bin/ptyxis"<<"--standalone"<<"--";
        else if (QFileInfo::exists("/usr/bin/kgx")) args<<"/usr/bin/kgx"<<"--";
        else if (QFileInfo::exists("/usr/bin/x-terminal-emulator")) args<<"/usr/bin/x-terminal-emulator"<<"-e";
        else if (QFileInfo::exists("/usr/bin/xterm")) args<<"/usr/bin/xterm"<<"-e";
        else return false;
    }
    auto launcher=command;
    if (!args.contains("--hold")) launcher[4]="disklens-wait";
    args<<launcher;
    return hostCommand("/usr/bin/systemd-run",args).has_value();
}

// The guarded desktop cannot allocate a writable PTY or elevate itself.
// Use the same user service as the external launcher, with a host PTY and
// pipes to the modal. Only the desktop polkit agent may request credentials.
QStringList terminalArguments(const QStringList &command) {
    auto args=serviceOptions();
    // script executes a fixed command via SHELL. Discard startup hooks,
    // keep the same quoted argv as the review, and discard the transcript.
    args<<"--pipe"<<"--wait"<<"--quiet"<<"--"<<"/usr/bin/env"<<"-i"
        <<"PATH=/usr/bin"<<"LC_ALL=C"<<"TERM=dumb";
    // Some desktops split script into an optional package. Only pacman
    // needs the original PTY path. Other clients can use the pipes directly.
    if (command.contains("/usr/bin/pacman"))
        args<<"SHELL=/usr/bin/bash"<<"/usr/bin/script"<<"--quiet"<<"--return"<<"--flush"<<"--echo=never"
            <<"--log-out"<<"/dev/null"<<"--command"<<"exec "+shellCommand(command);
    else args<<command;
    return args;
}

class HelperDialog final: public QDialog {
public:
    using QDialog::QDialog;
    bool busy=false;
    void done(int result) override {if (!busy) QDialog::done(result);}
    void closeEvent(QCloseEvent *event) override {
        if (busy) event->ignore();
        else QDialog::closeEvent(event);
    }
};
}

HelperSetup HelperSetup::local() {
    const auto executable=[](const QString &path){return QFileInfo(path).isExecutable();};
    const auto manager=select(QSysInfo::productType(),QSysInfo::currentCpuArchitecture(),
                              QFileInfo::exists("/run/ostree-booted"),executable);
    HelperSetup setup{[manager]{return inspectPackage(manager);},[manager]{return bundled(manager);},
                      startTerminal,manager};
    setup.usesHostCommands=true;
    setup.allowsScope=[](const ScanTarget &target,bool external) {
        // Only the active system package counts, including on Atomic desktops.
        // The matching scanner always discovers and filters its own mounts.
        QFile marker(versionMarker);
        if (marker.open(QIODevice::ReadOnly) && checksPoolMembers(QString::fromLatin1(marker.read(64)).trimmed()))
            return true;
        try {return !target.needsPoolAwareHelper(discover(),external);}
        catch (const std::exception &) {return false;}
    };
    // The local RPM path needs a transient service even in an external
    // terminal. If unavailable, show the standalone RPM instructions.
    if ((manager==Manager::Dnf || manager==Manager::Ostree) && !executable("/usr/bin/systemd-run"))
        setup.package=[]{return QByteArray{};};
    if (manager!=Manager::Unsupported && executable("/usr/bin/systemd-run") && executable("/usr/bin/pkexec") &&
        (manager!=Manager::Pacman || (executable("/usr/bin/script") && executable(shell))) && executable("/usr/bin/env"))
        setup.runEmbedded=[](QProcess &process,const QStringList &args){
            setHostEnvironment(process);
            process.start("/usr/bin/systemd-run",args);
        };
    return setup;
}

void showHelperSetup(QLabel *description,QPushButton *install,HelperSetup::Manager manager,
                     const HelperSetup::Status &state,bool available) {
    const bool missing=state.state==HelperSetup::Missing && !available;
    const bool older=state.state==HelperSetup::Older;
    auto label=missing?QString("Not installed"):state.version.isEmpty()?QString("Version unavailable"):state.version;
    if (state.state==HelperSetup::Pending) label=state.version+" staged  ·  Restart required";
    if (state.state==HelperSetup::PendingRemoval) label="Removal staged  ·  Restart required";
    if (state.state==HelperSetup::UnknownDeployment) label="Check rpm-ostree status, then try again";
    if (state.state==HelperSetup::Incomplete) label="Incomplete installation  ·  Check your package manager";
    description->setText("Admin helper  ·  "+label+(older?"  ·  Update available":""));
    install->setVisible(missing || older);
    install->setProperty("upgrade",older);
    install->setText(manager==Manager::Unsupported?"Installation instructions…":older?"Update admin helper…":"Install admin helper…");
}

void HelperSetup::install(QWidget *parent,bool upgrade) const {
    HelperDialog dialog(parent);
    dialog.setObjectName("helperDialog");
    dialog.setWindowTitle("DiskLens admin helper");
    const bool rpm=manager==Manager::Dnf || manager==Manager::Ostree;
    dialog.resize(QSize(650,rpm?478:452).boundedTo(parent->size()-QSize(32,32)));
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(22,20,22,18);
    layout->setSpacing(11);
    auto label=[&](const QString &message,const char *name) {
        auto field=new QLabel(message);
        field->setObjectName(name);
        field->setTextFormat(Qt::PlainText);
        field->setWordWrap(true);
        layout->addWidget(field);
        return field;
    };
    auto heading=label(QString("%1 admin helper %2").arg(upgrade?"Update":"Install",version),"heading");
    auto intro=label("This optional system package installs a read-only scanner, a D-Bus service and authorization rules. "
                     "You still decide when to start each administrator scan.","settingsIntro");
    const bool supported=manager!=Manager::Unsupported;
    const bool atomic=manager==Manager::Ostree;
    const auto tool=managerName();
    const auto name=packageName(manager);
    const QByteArray bytes=supported?package():QByteArray{};
    const auto path=packagePath(manager,bytes);
    const bool staged=!path.isEmpty();
    const bool embedded=staged && runEmbedded;
    const auto command=transaction(manager,upgrade,false,path);
    QString prompt;
    if (!supported)
        prompt="No matching installer was found for this distribution or CPU. Standard scans remain available.";
    else if (!staged)
        prompt="Use the matching package and checksum from a trusted release. Run the command in their folder.";
    else if (atomic)
        prompt="rpm-ostree layers this RPM for your next boot. Layers can affect system updates. Restart your computer when ready.";
    else if (manager==Manager::Dnf)
        prompt="systemd passes the bundled RPM to DNF in a temporary read-only file. Review the transaction before confirming.";
    else if (manager==Manager::Dpkg)
        prompt="dpkg installs the bundled DEB from memory. Review the package here before authorizing installation.";
    else if (embedded)
        prompt="Authorize with your desktop, then review pacman’s transaction here. The /proc path points to the bundled package in memory.";
    else prompt="The /proc path points to the bundled package in memory. Review the transaction in your terminal before confirming.";
    if (staged && !embedded) prompt+=" Keep DiskLens open until the terminal finishes.";
    auto status=label(prompt,"helperInstructions");
    const auto instructions=status->text();
    QString script;
    QPlainTextEdit *preview=nullptr;
    QLabel *archive=nullptr;
    if (supported) {
        script=embedded?shellCommand(transaction(manager,upgrade,true,path)):shellCommand(command);
        if (!staged) script="sha256sum -c "+name+".sha256 &&\n"+script;
        preview=new QPlainTextEdit(script);
        preview->setObjectName("helperCommand");
        preview->setAccessibleName("Installation command");
        preview->setReadOnly(true);
        preview->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        preview->setMaximumHeight(staged && manager!=Manager::Dnf && !atomic?78:168);
        layout->addWidget(preview,3);
        if (staged) {
            archive=label(name,"settingsAccent");
            preview->setToolTip("SHA-256  "+QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
        }
    }
    auto terminal=new HelperTerminal(&dialog);
    layout->addWidget(terminal,1);
    terminal->hide();
    const auto trust=manager==Manager::Dnf || atomic?
        "This local RPM has no OpenPGP signature. Use a trusted DiskLens build. DiskLens never asks for your password.":
        "Use only a DiskLens build you trust. DiskLens never asks for your password.";
    auto warning=label(trust,"powerWarning");
    auto spacer=new QWidget;
    layout->addWidget(spacer,rpm?0:1);
    auto actions=new QHBoxLayout;
    layout->addLayout(actions);
    auto action=[&](QString caption,const char *id) {
        auto button=new QPushButton(caption);
        button->setObjectName(id);
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoDefault(false);
        actions->addWidget(button);
        return button;
    };
    auto copy=action("Copy command","copyHelperCommand");
    copy->setVisible(supported);
    if (preview) QObject::connect(copy,&QPushButton::clicked,&dialog,[copy,preview]{
        QApplication::clipboard()->setText(preview->toPlainText());
        copy->setText("Copied");
    });
    auto external=action("External terminal…","externalHelperInstall");
    external->setVisible(embedded);
    external->setToolTip("Use sudo in a separate terminal to install the same bundled package.");
    auto back=action("Back to review","reviewHelperInstall");
    back->hide();
    actions->addStretch();
    auto close=action("Close","closeHelper");
    close->setDefault(true);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
    if (!staged) {dialog.exec();return;}

    auto start=action(embedded?(upgrade?"Update here":"Install here"):
                                (upgrade?"Update in terminal":"Install in terminal"),"startHelperInstall");
    // Keep Yes away from the old launch button if the user double-clicks.
    auto yes=action("Yes","confirmHelperInstall");
    auto no=action("No","declineHelperInstall");
    auto endInput=action("End input","endHelperInput");
    endInput->setToolTip("Close the input stream without sending an answer. Wait for the installer to finish.");
    endInput->hide();
    QObject::connect(endInput,&QPushButton::clicked,terminal,&HelperTerminal::endInput);
    no->setMinimumWidth(start->sizeHint().width());
    yes->setMinimumWidth(no->minimumWidth());
    no->hide();
    yes->hide();
    bool launched=false;
    auto enableStart=[&](bool allow) {
        start->setEnabled(allow);
        external->setEnabled(allow);
    };
    auto restart=[&](const Status &state) {
        heading->setText("Restart required");
        status->setText(state.state==PendingRemoval?
            "The admin helper will be removed on the next boot. Restart your computer when ready.":
            QString("Admin helper %1 is staged. Restart your computer when ready, then reopen DiskLens.").arg(state.version));
        enableStart(false);
    };
    bool checking=false;
    auto query=[&](std::function<void(Status)> apply){
        checking=true;
        auto done=[&,apply=std::move(apply)](Status state){
            checking=false;
            apply(state);
        };
        if (usesHostCommands) readAsync<ReadQueue::Package>(&dialog,inspect,done);
        else done(inspect());
    };
    auto checkState=[&](const Status &now) {
        const bool matches=now.state==(upgrade?Older:Missing);
        enableStart(matches);
        if (now.state==Pending || now.state==PendingRemoval) restart(now);
        else if (now.state==UnknownDeployment)
            status->setText("Couldn’t check the next boot. Check rpm-ostree status, then try again.");
        else if (!matches) status->setText("The installed helper has changed. Close this window to check its version.");
        return matches;
    };
    QObject::connect(qApp,&QGuiApplication::applicationStateChanged,&dialog,[&](Qt::ApplicationState state){
        if (state!=Qt::ApplicationActive || !start->isVisible() || dialog.busy || checking) return;
        const bool enabled=start->isEnabled();
        enableStart(false);
        query([&,enabled](Status checked) {
            if (checked.state==Pending || checked.state==PendingRemoval) restart(checked);
            else if (checked.state==Current) {
                status->setText(QString("Admin helper %1 is installed. ").arg(version)+
                    (launched?"If the terminal is still open, wait until it says it’s safe to close.":
                              "Close this window to continue."));
            } else if (enabled) checkState(checked);
        });
    });
    auto openExternal=[&]{
        enableStart(false);
        preview->setPlainText(shellCommand(command));
        copy->setText("Copy command");
        auto open=[run=openTerminal,args=withCompletionNotice(command,atomic)]{return run(args);};
        auto opened=[&](bool ok){
            dialog.busy=false;
            close->setEnabled(true);
            launched=ok;
            if (launched)
                status->setText("Review the terminal prompt. Keep DiskLens open until the terminal says you can safely close it.");
            else {
                status->setText("Couldn’t open a terminal. Copy the command into your terminal and keep DiskLens open while it runs.");
                enableStart(true);
            }
        };
        dialog.busy=true;
        close->setEnabled(false);
        status->setText("Opening the external terminal…");
        if (usesHostCommands) readAsync<ReadQueue::Package>(&dialog,open,opened);
        else opened(open());
    };
    auto review=[&](bool visible) {
        for (QWidget *widget:QList<QWidget*>{intro,preview,archive,warning,spacer,copy,external,start})
            widget->setVisible(visible);
        terminal->setVisible(!visible);
        back->hide();
        close->setEnabled(visible);
    };
    QObject::connect(back,&QPushButton::clicked,&dialog,[&]{
        review(true);
        status->setText(instructions);
        enableStart(false);
        query(checkState);
        close->setFocus();
    });
    bool declined=false,inputEnded=false;
    terminal->promptChanged=[&](HelperTerminal::Prompt current){
        using Prompt=HelperTerminal::Prompt;
        const bool waiting=current==Prompt::Confirm;
        const bool other=current==Prompt::Other;
        endInput->setVisible(other);
        no->setVisible(waiting);
        yes->setVisible(waiting);
        close->setVisible(!waiting && !other);
        if (waiting) {
            status->setText("Review the terminal prompt below. Choose Yes or No to answer "+tool+".");
            no->setFocus();
        } else if (other) {
            status->setText("If "+tool+" is waiting for a different answer, choose End input. "
                            "Wait for it to exit before retrying in an external terminal.");
        } else if (current==Prompt::Ended) {
            inputEnded=true;
            status->setText("Input closed. Waiting for "+tool+" to finish. Keep DiskLens open.");
        } else status->setText("Waiting for "+tool+" to finish. Keep DiskLens open.");
    };
    auto confirmResult=[&](int code,const Status &checked){
        close->setEnabled(true);
        close->setFocus();
        if (code==0 && atomic && checked.state==Pending && checked.version==version) {
            restart(checked);
        } else if (code==0 && checked.state==Current) {
            heading->setText(upgrade?"Update complete":"Installation complete");
            heading->setStyleSheet("color:"+colors.good.name());
            status->setText(QString("Admin helper %1 is installed. You can close this window.").arg(version));
        } else {
            const bool retry=checked.state==(upgrade?Older:Missing);
            if (inputEnded && retry)
                status->setText("The installer exited. Choose Back to review, then External terminal to answer the prompt there.");
            else if (code==0)
                status->setText(tool+" finished, but DiskLens couldn’t confirm the "+(atomic?"staged":"installed")+
                                " version. Check Settings → About.");
            else if (!retry)
                status->setText("Setup reported an error and the helper version changed. Review the output and check Settings → About.");
            else if (code==126 || declined)
                status->setText("Installation cancelled. You can close this window or return to the review.");
            else
                status->setText("Installation didn’t finish successfully. Review the output below or go back to use an external terminal.");
            back->setVisible(retry);
        }
    };
    terminal->completed=[&](int code){
        dialog.busy=false;
        status->setText("Checking the helper version…");
        query([&,code](Status checked){confirmResult(code,checked);});
    };
    auto launch=[&](bool outside){
        if (checking || dialog.busy) return;
        enableStart(false);
        status->setText("Checking the helper version…");
        query([&,outside](Status state){
            if (!dialog.isVisible() || !checkState(state)) return;
            if (outside) return openExternal();
            declined=inputEnded=false;
            dialog.busy=true;
            review(false);
            terminal->setFocus();
            status->setText("Authorize in your desktop’s authentication dialog. Keep DiskLens open while "+tool+" runs.");
            terminal->start(runEmbedded,terminalArguments(transaction(manager,upgrade,true,path)),
                            manager==Manager::Pacman || manager==Manager::Dnf);
        });
    };
    // dpkg and rpm-ostree can commit immediately after authentication.
    // Give them the same explicit No / Yes decision as a native prompt.
    enum class Confirm { None, InApp, Terminal };
    auto confirming=Confirm::None;
    auto confirm=[&](Confirm choice) {
        confirming=choice;
        const bool ask=choice!=Confirm::None;
        const bool outside=choice==Confirm::Terminal;
        // Hide the outgoing row first. Showing both rows together would
        // expand the dialog and move Yes over the previous launch button.
        if (ask) {
            for (auto b:{copy,external,start,close}) b->hide();
            for (auto b:{yes,no}) b->show();
        } else {
            for (auto b:{yes,no}) b->hide();
            for (auto b:{copy,start,close}) b->show();
            external->setVisible(embedded);
        }
        preview->setPlainText(outside?shellCommand(command):script);
        QString question=atomic?
            "Stage the helper with rpm-ostree? Layers can affect system updates. Restart your computer to activate it.":
            "Install this DEB with dpkg?";
        if (outside) question+=" The terminal will run sudo and may start immediately.";
        else if (!atomic) question+=" Your desktop handles authorization.";
        status->setText(ask?question:instructions);
        (ask?no:close)->setFocus();
    };
    QObject::connect(yes,&QPushButton::clicked,&dialog,[&]{
        auto choice=confirming;
        if (choice==Confirm::None) {terminal->answer(true);return;}
        confirm(Confirm::None);
        launch(choice==Confirm::Terminal);
    });
    QObject::connect(no,&QPushButton::clicked,&dialog,[&]{
        if (confirming!=Confirm::None) confirm(Confirm::None);
        else {declined=true;terminal->answer(false);}
    });
    auto request=[&](bool outside) {
        if (manager==Manager::Dpkg || atomic) confirm(outside?Confirm::Terminal:Confirm::InApp);
        else launch(outside);
    };
    QObject::connect(start,&QPushButton::clicked,&dialog,[&]{request(!embedded);});
    QObject::connect(external,&QPushButton::clicked,&dialog,[&]{request(true);});
    dialog.exec();
}
}
