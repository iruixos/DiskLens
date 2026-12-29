// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#include "updates.hpp"
#include "update_view.hpp"
#include "window.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QMessageBox>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>
#include <QTime>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lens {
namespace {
// Only retry reachability failures on scheduled automatic checks. A version
// switch, a manual request and "Only on startup" are all one-shot choices.
constexpr int retryMinutes[]={1,5,15};

QString failure(const QString &code) {
    if (code == "selection") return "This release changed. Choose a version again to see the current list.";
    if (code == "conflict") return "Two releases disagree about the same build. Your copy is unchanged.";
    if (code == "downgrade") return "An older or conflicting build was offered. Your copy is unchanged.";
    if (code == "feed") return "Couldn’t read the GitHub release list. Try again later.";
    if (code == "offline")
        return "Couldn’t reach GitHub Releases. Check your connection and try again.";
    if (code == "limited") return "GitHub is limiting requests. Try again later.";
    if (code == "preferences") return "Update settings changed in another window. Reopen DiskLens to use them.";
    if (code == "signature_missing" || code == "asset_missing")
        return "A GitHub release is missing an update file. Try again later.";
    if (code == "edition") return "This release has no update for your AppImage edition.";
    if (code == "expired") return "The signed update information expired. Check your clock or open releases.";
    if (code == "openssl") return "Install OpenSSL 3 to verify signed updates.";
    if (code == "busy") return "Another copy is using this AppImage. Close it and try again.";
    if (code == "space") return "Free up space on the drive containing DiskLens and try again.";
    if (code == "manual" || code == "storage")
        return "DiskLens needs a writable AppImage in a folder you own. Check permissions and available disk space.";
    if (code == "changed") return "The AppImage or its folder changed. Reopen DiskLens and try again.";
    if (code == "incompatible") return "The new AppImage couldn’t start on this computer. Your copy is unchanged.";
    if (code == "failed") return "This build failed to start previously. DiskLens will wait for a newer build.";
    if (code == "corrupt") return "The download failed its integrity check. Your copy is unchanged.";
    return "DiskLens couldn’t verify this update. Your copy is unchanged.";
}

QString manualGuidance() {
    if (qEnvironmentVariableIsSet("APPIMAGE"))
        return "In-app updates need a writable AppImage in a folder you own, Python 3.10 or later and OpenSSL 3. You can also download a new AppImage manually.";
    return "Use your package manager or download a newer build. In-app updates are available in the DiskLens AppImage.";
}

QString revision(int number) {
    return number > 1 ? QString(" r%1").arg(number) : QString();
}

QString buildName(const QJsonObject &item) {
    return item["version"].toString()+revision(item["revision"].toInt());
}

bool validBuild(const QJsonObject &item,bool allowPreview=true) {
    static const QRegularExpression versionPattern(R"(^[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}(?:-?(alpha|beta|rc)\.?[1-9][0-9]{0,8})?$)");
    static const QRegularExpression hashPattern("^[a-f0-9]{64}$");
    const auto match=versionPattern.match(item["version"].toString());
    return match.hasMatch() && item["revision"].toInt()>0 && hashPattern.match(item["id"].toString()).hasMatch() &&
           (allowPreview || match.captured(1).isEmpty());
}

bool validOffer(const QJsonObject &item,bool previews) {
    const bool early=item["prerelease"].toBool();
    return item["prerelease"].isBool() && (!early || previews) && validBuild(item,early);
}

QString partialList(const QString &code) {
    if (code.isEmpty()) return {};
    if (code=="limited") return "GitHub is limiting requests. Some versions may be missing. Refresh later.";
    if (code=="verification" || code=="openssl")
        return "Some releases couldn’t be verified. Only verified versions are shown.";
    return "GitHub returned an incomplete list. Some versions may be missing. Try Refresh.";
}

bool preparePipe(int fd, int direction) {
    struct stat st{};
    const int flags = fcntl(fd, F_GETFL);
    return fd > 2 && flags >= 0 && (flags & O_ACCMODE) == direction &&
           fstat(fd, &st) == 0 && S_ISFIFO(st.st_mode) &&
           fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

}

bool Updates::attach() {
    const auto fds = qgetenv("DISKLENS_UPDATE_FD").split(',');
    qunsetenv("DISKLENS_UPDATE_FD");
    if (fds.size() != 2 || !qEnvironmentVariableIsSet("APPIMAGE") ||
        QDir(qEnvironmentVariable("APPDIR") + "/usr/bin") != QDir(QCoreApplication::applicationDirPath()))
        return false;
    const int read = fds[0].toInt(), write = fds[1].toInt();
    if (read == write || !preparePipe(read, O_RDONLY) || !preparePipe(write, O_WRONLY)) return false;
    // If the supervisor exits, handle EPIPE without interrupting a scan.
    std::signal(SIGPIPE, SIG_IGN);
    reader_ = read;
    writer_ = write;
    return true;
}

void Updates::disconnectChannel() {
    if (notifier_) notifier_->setEnabled(false);
    if (reader_ >= 0) ::close(reader_);
    if (writer_ >= 0) ::close(writer_);
    reader_ = writer_ = -1;
    supported = pending = saving = first = browsing = listing = false;
    startup.stop();
    periodic.stop();
    notice.stop();
    state = State::Error;
    detail = "The updater stopped. Reopen DiskLens to check again. Your AppImage is unchanged.";
    render();
}

void Updates::send(const QJsonObject &message) {
    QJsonObject request = message;
    if (verity.contains("generation") && message["type"] != "sync_preferences" && message["type"] != "started")
        request["verity_generation"] = verity.value("generation");
    const auto data = QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n';
    ssize_t written;
    do { written = ::write(writer_, data.constData(), data.size()); } while (written < 0 && errno == EINTR);
    if (written != data.size()) disconnectChannel();
}

void Updates::readMessages() {
    char bytes[4096];
    while (notifier_->isEnabled()) {
        const auto size = ::read(reader_, bytes, sizeof(bytes));
        if (size < 0 && errno == EINTR) continue;
        if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        if (size <= 0) return disconnectChannel();
        buffer_.append(bytes, size);
        while (notifier_->isEnabled()) {
            auto end = buffer_.indexOf('\n');
            if (end < 0 && buffer_.size() <= 4096) break;
            if (end < 0 || end > 4096) return disconnectChannel();
            const auto msg = QJsonDocument::fromJson(buffer_.first(end)).object();
            buffer_.remove(0, end + 1);
            if (!receive(msg)) return disconnectChannel();
        }
    }
}

Updates::Updates(Window *panel):QObject(panel),owner(panel),button_(new VersionButton(panel)) {
    connect(button_,&QAbstractButton::clicked,this,&Updates::open);
    startup.setObjectName("updateStartup");
    periodic.setObjectName("updatePeriodic");
    notice.setObjectName("updateNotice");
    for (auto *timer:{&startup,&periodic,&notice}) {
        timer->setParent(this);
        timer->setSingleShot(true);
    }
    connect(&startup,&QTimer::timeout,this,[this]{check(true);});
    connect(&periodic,&QTimer::timeout,this,[this]{check(true);});
    connect(&notice,&QTimer::timeout,this,&Updates::presentNotice);
    owner->installEventFilter(this);
}

Updates::~Updates() {
    if (reader_>=0) ::close(reader_);
    if (writer_>=0) ::close(writer_);
}

QWidget *Updates::button() const {return button_;}
void Updates::setReducedMotion(bool value) {button_->setReducedMotion(value);}

void Updates::setBusy(bool value) {
    busy=value;
    // No modal can obscure scan controls, including Pause and Stop.
    button_->setEnabled(!busy);
    if (!busy && pending) notice.start(200);
}

void Updates::start() {
    if (notifier_ || !attach()) return;
    makeDialog();
    notifier_=new QSocketNotifier(reader_,QSocketNotifier::Read,this);
    connect(notifier_,&QSocketNotifier::activated,this,&Updates::readMessages);
    // A restart is acknowledged only after the restricted desktop has shown
    // its window and entered the event loop.
    QTimer::singleShot(0,this,[this]{
        send({{"type","started"},{"version",version},{"revision",packageRevision}});
    });
}

void Updates::makeDialog() {
    if (dialog) return;
    dialog=new UpdateDialog(owner);
    connect(dialog->choose,&QPushButton::clicked,this,[this]{browse(false);});
    connect(dialog->refresh,&QPushButton::clicked,this,[this]{browse(true);});
    connect(dialog->prepare,&QPushButton::clicked,this,&Updates::prepareVersion);
    connect(dialog->versions,&QComboBox::currentIndexChanged,this,[this]{if (browsing) render();});
    connect(dialog->dismiss,&QPushButton::clicked,this,[this]{
        if (browsing) endBrowse();
        else dialog->close();
    });
    connect(dialog->check,&QPushButton::clicked,this,[this]{check(false);});
    connect(dialog->install,&QPushButton::clicked,this,&Updates::install);
    connect(dialog->releases,&QPushButton::clicked,this,[this]{
        owner->desktop.openWebsite(dialog,Desktop::Website::Releases);
    });
    for (auto button:{dialog->enable,dialog->manual}) {
        connect(button,&QPushButton::clicked,this,[this,button]{
            dialog->automatic->setChecked(button==dialog->enable);
            savePreferences();
        });
    }
    for (auto box:{dialog->automatic,dialog->previews,dialog->hold}) {
        connect(box,&QCheckBox::clicked,this,[this]{if (!first) savePreferences();});
    }
    connect(dialog->pause,&QComboBox::activated,this,[this](int index){if (index>0) savePreferences();});
    connect(dialog->interval,&QComboBox::activated,this,[this]{if (!first) savePreferences();});
    connect(dialog,&QDialog::finished,this,[this]{
        if (browsing) endBrowse();
        // Escape leaves automatic checks off. Only an explicit choice persists.
        if (first && !saving) {
            first=false;
            applyPreferences(preferences);
        }
    });
}

bool Updates::eventFilter(QObject *obj,QEvent *event) {
    if (obj==owner) {
        if (event->type()==QEvent::Show || event->type()==QEvent::WindowStateChange) {
            button_->refreshMotion();
            if (pending) notice.start(150);
        }
        if (event->type()==QEvent::Resize) {
            if (state==State::Downloading) button_->updateGeometry();
            if (dialog && dialog->isVisible()) dialog->fit();
            if (resultDialog) fitResult(resultDialog);
        }
    }
    return false;
}

bool Updates::canInstall() const {
    auto modal=QApplication::activeModalWidget();
    return !busy && !owner->progress && !owner->authorizing && !owner->inhibitors &&
        !owner->closeNotice && !QApplication::activePopupWidget() &&
        (!modal || modal==dialog) && owner->isVisible() && !owner->isMinimized();
}

void Updates::open() {
    if (!canInstall() || !pendingResult.isEmpty()) return;
    makeDialog();
    pending=false;
    render();
    dialog->fit();
    dialog->open();
    (first?dialog->manual:dialog->dismiss)->setFocus();
}

void Updates::presentNotice() {
    if (!pending || busy || !owner->isVisible() || owner->isMinimized()) return;
    if (!canInstall()) {
        notice.start(500);
        return;
    }
    if (!pendingResult.isEmpty()) {
        pending=false;
        resultDialog=updateResult(owner,pendingResult);
        pendingResult.clear();
        // The immediate startup check can finish before the installed
        // notice. Show any newer offer only after this notice closes.
        connect(resultDialog,&QDialog::finished,this,[this]{
            if (state==State::Ready && !pending) {
                pending=true;
                notice.start(150);
            }
        });
        resultDialog->open();
    } else open();
}

bool Updates::working() const {
    return saving || listing || state==State::Checking || state==State::Downloading || state==State::Installing;
}

void Updates::savePreferences() {
    if (!supported || browsing || working()) return;
    saving=true;
    startup.stop();
    periodic.stop();
    QJsonObject choices{{"automatic",dialog->automatic->isChecked()},
                        {"include_prereleases",dialog->previews->isChecked()},
                        {"interval",dialog->interval->currentData().toInt()}};
    render();
    if (verity.contains("generation"))
        send({{"type","sync_preferences"},{"generation",verity.value("generation")},
              {"pause",dialog->pause->currentData().toString()},
              {"held",dialog->hold->isChecked()},{"preferences",choices}});
    else send({{"type",first?"initial_preferences":"preferences"},{"preferences",choices}});
}

void Updates::applyPreferences(const QJsonObject &choices) {
    preferences=choices;
    dialog->automatic->setChecked(choices["automatic"].toBool());
    dialog->previews->setChecked(choices["include_prereleases"].toBool());
    dialog->hold->setChecked(verity.value("held").toBool());
    dialog->hold->setVisible(verity.contains("generation"));
    dialog->updatePause(verity);
    dialog->automatic->setText(verity.contains("generation")?"Check at Verity startup":"Check and download updates on startup");
    dialog->interval->setCurrentIndex(dialog->interval->findData(choices["interval"].toInt(6)));
}

void Updates::schedule(bool initial) {
    periodic.stop();
    startup.stop();
    const int hours=preferences["interval"].toInt();
    if (initial || state!=State::Offline || !hours || !preferences["automatic"].toBool()) retry=0;
    if (!verity.isEmpty() || !supported || first || browsing || working() || !preferences["automatic"].toBool() || state==State::Ready) return;
    // Queue the request on the next event loop turn after the launcher's
    // handshake. The launcher owns networking, including on a slow connection.
    if (initial) startup.start(0);
    else if (hours) periodic.start(retry?retryMinutes[retry-1]*60000:hours*3600000);
}

void Updates::check(bool automatic) {
    if (!supported || first || browsing || working() || state==State::Ready) return;
    if ((automatic && !verity.isEmpty()) || verity.value("held").toBool() || verity.value("error").toBool()) return;
    automaticCheck=automatic;
    if (!automatic) retry=0;
    startup.stop();
    periodic.stop();
    selection={};
    digest.clear();
    candidate.clear();
    state=State::Checking;
    render();
    send({{"type","check"},{"automatic",automatic}});
}

void Updates::browse(bool refresh) {
    if (!supported || first || working() || !dialog->isVisible() || !canInstall() || browsing!=refresh) return;
    if (!browsing) {
        resumeStartup=startup.isActive();
        dialog->versions->clear();
    }
    startup.stop();
    periodic.stop();
    browsing=listing=true;
    listWarning.clear();
    render();
    dialog->dismiss->setFocus();
    send({{"type","versions"},{"refresh",refresh}});
}

void Updates::endBrowse() {
    browsing=false;
    render();
    if (dialog->isVisible()) dialog->choose->setFocus();
    if (!listing) schedule(resumeStartup);
}

bool Updates::receiveVersions(const QJsonObject &msg) {
    listing=false;
    if (!browsing) {
        schedule(resumeStartup);
        return true;
    }
    if (msg["code"].isString()) {
        dialog->setVersions({});
        auto code=msg["code"].toString();
        listWarning=code=="missing"?"GitHub has no signed stable release yet.":failure(code);
        return true;
    }
    if (!msg["items"].isArray() || msg["items"].toArray().size()>10 || !msg["warning"].isString()) return false;
    listWarning=partialList(msg["warning"].toString());
    QSet<QString> ids;
    QList<UpdateDialog::VersionChoice> choices;
    for (const auto &entry:msg["items"].toArray()) {
        auto item=entry.toObject();
        // Display metadata must never become part of an install approval or change a selection.
        const auto published=item.take("published_at").toString();
        const auto id=item["id"].toString();
        if (!validOffer(item,preferences["include_prereleases"].toBool()) ||
            !item["latest"].isBool() || !item["downgrade"].isBool() || ids.contains(id) ||
            (item["latest"].toBool() && item["prerelease"].toBool()) ||
            buildName(item)==QString(version)+revision(packageRevision)) return false;
        ids.insert(id);
        choices.append({buildName(item),item,published});
    }
    dialog->setVersions(choices);
    return true;
}

void Updates::prepareVersion() {
    if (!browsing || working() || !supported || !dialog->isVisible() || !canInstall()) return;
    const auto item=dialog->versions->currentData().toJsonObject();
    if (!validOffer(item,preferences["include_prereleases"].toBool())) return;
    browsing=pending=false;
    automaticCheck=false;
    retry=0;
    selection=item;
    digest.clear();
    candidate=buildName(item);
    state=State::Checking;
    render();
    dialog->dismiss->setFocus();
    send({{"type","select"},{"id",item["id"]}});
}

void Updates::install() {
    if (!supported || browsing || working() || state!=State::Ready || !dialog->isVisible() || !canInstall()) return;
    state=State::Installing;
    render();
    send({{"type",selection.isEmpty()?"install":"switch"},{"id",digest}});
}

bool Updates::receive(const QJsonObject &msg) {
    const auto type=msg["type"].toString();
    auto choices=msg["preferences"].toObject();
    if (type=="hello" || type=="coordination") verity=msg["verity"].toObject();
    if (type=="hello" || type=="saved" || type=="preferences_changed" || type=="coordination") {
        if (!choices["automatic"].isBool() || !choices["include_prereleases"].isBool() ||
            dialog->interval->findData(choices["interval"].toInt(-1))<0) return false;
    }
    if (!connected) {
        if (type!="hello" || msg["revision"].toInt()!=packageRevision || !msg["supported"].isBool()) return false;
        connected=true;
        supported=msg["supported"].toBool();
        applyPreferences(choices);
        auto result=msg["result"].toString();
        if (result=="updated" || result=="restored" || result=="unchanged") pendingResult=result;
        first=supported && msg["first"].toBool() && pendingResult.isEmpty();
        pending=first || !pendingResult.isEmpty();
        if (pending) notice.start(350);
        schedule(true);
    } else if (type=="coordination" || (type=="preferences_changed" && !saving && working())) {
        if (type=="coordination") {
            first=saving=false;
            startup.stop();
            periodic.stop();
        }
        browsing=listing=false;
        selection={};
        applyPreferences(choices);
        digest.clear();
        candidate.clear();
        pending=!pendingResult.isEmpty();
        state=State::Current;
        detail=msg["saved"].toBool()?"Shared update choices saved.":
            "Update settings changed in another window. Review the current choices and check again.";
        saveError=false;
        schedule();
    } else if (saving && (type=="saved" || type=="preferences_error")) {
        saving=false;
        saveError=type=="preferences_error";
        if (saveError) {
            applyPreferences(preferences);
            schedule();
        } else {
            const bool channel=preferences["include_prereleases"]!=choices["include_prereleases"];
            const bool enabled=!preferences["automatic"].toBool() && choices["automatic"].toBool();
            applyPreferences(choices);
            if (channel) {
                selection={};
                digest.clear();
                candidate.clear();
                state=State::Idle;
                pending=false;
            }
            if (first) {
                first=false;
                dialog->accept();
            }
            schedule(enabled || channel);
        }
    } else if (type=="versions" && listing) {
        if (!receiveVersions(msg)) return false;
        render();
        if (browsing && dialog->isVisible())
            (dialog->versions->count()?static_cast<QWidget *>(dialog->versions):dialog->refresh)->setFocus();
        return true;
    } else if (type=="quit" && state==State::Installing && msg["id"].toString()==digest) {
        if (!dialog->isVisible() || !canInstall()) return false;
        notifier_->setEnabled(false);
        // Window's destructor joins workers. The parent requires both this
        // specific exit code and the matching, freshly authorized digest.
        QCoreApplication::exit(42);
        return true;
    } else if (type=="error") {
        const auto code=msg["code"].toString();
        if (listing) return false;
        if (code=="offline") {
            const bool background=automaticCheck && selection.isEmpty() &&
                (state==State::Checking || state==State::Downloading);
            retry=background && retry<std::size(retryMinutes)?retry+1:0;
            detail=state==State::Downloading?
                "The download was interrupted. Check your connection to GitHub and try again.":failure(code);
            state=State::Offline;
        } else if (selection.isEmpty() && (code=="missing" || code=="channel")) {
            state=State::Current;
            detail=preferences["include_prereleases"].toBool()?
                "No signed release is available yet.":"No signed stable release is available yet.";
        } else {
            state=State::Error;
            detail=failure(code=="missing" || code=="channel"?"selection":code);
        }
        selection={};
        digest.clear();
        // A fast failure must not swallow the separate post-restart notice.
        pending=!pendingResult.isEmpty();
        schedule();
    } else if (state==State::Checking || state==State::Downloading) {
        if (type=="checking") return true;
        if (type=="progress") {
            const int received=msg["received"].toInt(-1),total=msg["total"].toInt();
            if (!validBuild(msg) || received<0 || total<=0 || total>512*1024*1024 || received>total ||
                (!candidate.isEmpty() && buildName(msg)!=candidate) ||
                (!selection.isEmpty() && msg["id"]!=selection["id"]) ||
                (state==State::Downloading && (msg["id"].toString()!=digest ||
                    total!=downloadTotal || received<downloaded))) return false;
            candidate=buildName(msg);
            digest=msg["id"].toString();
            downloaded=received;
            downloadTotal=total;
            state=State::Downloading;
        } else if (type=="current" && state==State::Checking && selection.isEmpty()) {
            state=State::Current;
            detail=!preferences["include_prereleases"].toBool() && QString(version).contains(QRegularExpression("[a-z]"))?
                "You’re running a pre-release. Use Choose version to return to stable.":
                "You have the latest available version for these settings.";
            schedule();
        } else if (type=="ready") {
            if (!validOffer(msg,preferences["include_prereleases"].toBool()) ||
                (state==State::Downloading && (msg["id"].toString()!=digest || buildName(msg)!=candidate)) ||
                !msg["leave_previews"].isBool() || (msg["leave_previews"].toBool() && msg["prerelease"].toBool()) ||
                msg["selected"].toBool() != !selection.isEmpty() ||
                (selection.isEmpty() && msg["downgrade"].toBool())) return false;
            for (auto it=selection.constBegin();it!=selection.constEnd();++it)
                if (msg[it.key()]!=it.value()) return false;
            digest=msg["id"].toString();
            candidate=buildName(msg);
            leavePreviews=msg["leave_previews"].toBool();
            state=State::Ready;
            pending=!dialog->isVisible();
            if (pending) notice.start(150);
        } else return false;
    } else return false;
    render();
    return true;
}

void Updates::render() {
    const bool ready=state==State::Ready;
    const bool installing=state==State::Installing;
    const bool downgrade=ready && selection.value("downgrade").toBool();
    const bool previews=preferences["include_prereleases"].toBool();
    const auto current=QString(version)+revision(packageRevision);
    const auto chosen=dialog->versions->currentData().toJsonObject();
    const bool available=browsing && !listing && !chosen.isEmpty();
    const bool downloading=state==State::Downloading;
    const int percent=downloading?int(100LL*downloaded/downloadTotal):-1;
    button_->setStatus(ready,downloading?candidate:QString(),percent);
    QString title="DiskLens "+current, description, warning;
    QString note="Only the AppImage is updated. Manage the optional admin helper separately in Settings → About.";
    if (browsing) {
        title="Choose a version";
        description=listing?"Checking signed releases on GitHub…":
            "Installed "+current+(previews?"  ·  Stable and pre-release builds":"  ·  Stable builds");
        warning=listWarning;
        if (available) {
            note.clear();
            if (chosen["downgrade"].toBool()) note+="Older versions may lack fixes or ignore newer settings. ";
            if (chosen["prerelease"].toBool()) note+="This is a pre-release. ";
            else if (previews) note+="Installing this version turns off pre-releases. ";
            if (!chosen["prerelease"].toBool() && !chosen["latest"].toBool() && preferences["automatic"].toBool())
                note+=verity.contains("generation")?"Verity will hold this version. ":"Automatic checks may offer a newer stable version. ";
            note+="DiskLens will verify the AppImage and ask before restarting.";
        } else if (!listing && warning.isEmpty()) {
            note=previews?"No other compatible signed versions are available.":
                "No other compatible stable versions are available.";
        } else note.clear();
    } else if (first) {
        title="Keep DiskLens up to date?";
        description="DiskLens can check GitHub when you open the app and download verified updates in the background. You decide when to restart.";
        note="Scan data stays on this computer. Change these settings later by selecting the version in the footer.";
    } else if (state==State::Offline) {
        title="Update check unavailable";
        description=detail;
        note="Your installed version is unchanged.";
        if (retry && periodic.isActive()) {
            const auto next=QTime::currentTime().addMSecs(periodic.remainingTime()).toString("HH:mm");
            note+=" DiskLens will retry automatically at "+next+".";
        }
    } else if (state==State::Error) {
        title="Couldn’t update DiskLens";
        description=detail;
    } else if (!supported) {
        description=manualGuidance();
    } else if (ready) {
        title="DiskLens "+candidate+" is ready";
        description=downgrade?"Downgrade from "+current+" to "+candidate+" on restart.":
            "Version "+current+" is installed. The update is verified.";
        description+=" DiskLens will reopen in standard mode.";
        if (leavePreviews && previews) description+=" Pre-releases will be turned off.";
        if (owner->report || owner->standard)
            warning="Restarting clears your current scan results and comparisons.";
    } else if (installing) {
        title="Preparing to restart";
        description="Checking the AppImage again before installation…";
    } else if (state==State::Checking) {
        description=selection.isEmpty()?"Checking GitHub for signed releases…":
            "Verifying the selected release of DiskLens "+candidate+"…";
    } else if (downloading) {
        title=(percent==100?"Verifying DiskLens ":"Downloading DiskLens ")+candidate;
        description=QString("%1 of %2 (%3%)").arg(amount(downloaded),amount(downloadTotal)).arg(percent);
        dialog->progress->setValue(percent);
    } else if (state==State::Current) {
        description=detail;
    } else {
        description="Check for signed AppImage updates on GitHub. DiskLens asks before restarting.";
    }
    if (listing && !browsing) note="Finishing the release list check…";
    if (saveError && !browsing) {
        if (!warning.isEmpty()) warning+="\n";
        warning+="Couldn’t save update settings. Your previous choices still apply.";
    }
    if (verity.value("error").toBool()) warning="Verity settings are unavailable. Check their permissions and reopen DiskLens.";
    else if (verity.contains("generation") && !browsing && !installing)
        note="Synced with Verity. Verity runs scheduled checks for this app. "+note;
    dialog->installing=installing;
    dialog->title->setText(title);
    dialog->description->setText(description);
    dialog->warning->setText(warning);
    dialog->warning->setVisible(!warning.isEmpty());
    dialog->privacy->setText(note);
    dialog->privacy->setVisible(supported && !installing && !note.isEmpty());
    dialog->versions->setVisible(available);
    dialog->choose->setVisible(supported && !first && !browsing && !installing);
    dialog->prepare->setVisible(available);
    dialog->prepare->setText(chosen["downgrade"].toBool()?"Prepare downgrade":"Prepare update");
    dialog->refresh->setVisible(browsing);
    dialog->progress->setVisible(downloading);
    dialog->preferences->setVisible(supported && !installing && !browsing);
    dialog->preferences->setEnabled(!working() && !verity.value("error").toBool());
    dialog->automatic->setVisible(!first);
    dialog->interval->setEnabled(first || dialog->automatic->isChecked());
    dialog->dismiss->setText(browsing?"Back":ready?"Later":"Close");
    dialog->dismiss->setVisible(!first && !installing);
    dialog->releases->setVisible(!first && !browsing && (!supported || state==State::Error));
    dialog->check->setVisible(supported && !first && !ready && !installing && !browsing);
    dialog->check->setText(state==State::Offline?"Try again":"Check for updates");
    dialog->install->setVisible(ready && !browsing);
    dialog->install->setText(downgrade?"Restart && downgrade":"Restart && install");
    dialog->install->setAccessibleName(downgrade?"Restart and downgrade":"Restart and install");
    for (auto button:{dialog->enable,dialog->manual}) button->setVisible(first);
    for (auto button:{dialog->enable,dialog->manual,dialog->check,dialog->install,dialog->choose,
                      dialog->prepare,dialog->refresh}) button->setEnabled(!working());
    if (verity.value("held").toBool() || verity.value("error").toBool()) dialog->check->setEnabled(false);
    if (verity.value("error").toBool()) dialog->choose->setEnabled(false);
    if (dialog->isVisible()) dialog->fit();
}
}
