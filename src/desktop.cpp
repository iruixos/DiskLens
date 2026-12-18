#include "desktop.hpp"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QDesktopServices>
#include <QMessageBox>
#include <QUrl>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <string_view>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace lens {
namespace {
// The desktop launches the file manager independently of DiskLens's read-only
// process. Never execute a file from the scan or pass its name through a shell.
void sendRequest(QWidget *owner, const QDBusMessage &message, std::function<void()> failed) {
    auto call=QDBusConnection::sessionBus().asyncCall(message,10000);
    auto *watch=new QDBusPendingCallWatcher(call,owner);
    QObject::connect(watch,&QDBusPendingCallWatcher::finished,owner,[watch,failed]{
        watch->deleteLater();
        if (watch->isError()) failed();
    });
}
QDBusMessage portal(const QString &method) {
    return QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop",
        "/org/freedesktop/portal/desktop","org.freedesktop.portal.OpenURI",method);
}

int checkedPath(const std::string &path,uint64_t mount,bool directory) {
    open_how how{};
    how.flags=O_PATH|O_CLOEXEC;
    how.resolve=RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS;
    int fd=syscall(SYS_openat2,AT_FDCWD,path.c_str(),&how,sizeof(how));
    if (fd<0) return -1;
    struct statx st{};
    if (!statx(fd,"",AT_EMPTY_PATH|AT_STATX_DONT_SYNC,STATX_MNT_ID|STATX_TYPE,&st) &&
        (st.stx_mask&STATX_MNT_ID) && st.stx_mnt_id==mount &&
        (directory?S_ISDIR(st.stx_mode):S_ISREG(st.stx_mode))) return fd;
    close(fd);
    return -1;
}
void unavailable(QWidget *owner) {
    QMessageBox::warning(owner,"Location unavailable",
        "Your desktop account cannot access this location, or the mount has changed. Administrator scans do not elevate the file manager.");
}
}

Desktop::Desktop(Sender send):request(send?std::move(send):Sender(sendRequest)) {}

std::string Desktop::homePath() {
    const char *env=std::getenv("HOME");
    const std::string path=env?env:"";
    // Atomic desktops can mount /var/home and set HOME to /home/user.
    // Recognise only the system alias. Never canonicalise a user's path.
    struct stat info{};
    if (!path.starts_with("/home/") || lstat("/home",&info) ||
        !S_ISLNK(info.st_mode) || info.st_uid!=0) return path;
    char target[sizeof("/var/home")]; // One extra byte detects a longer target.
    const auto size=readlink("/home",target,sizeof(target));
    if (size<=0) return path;
    const std::string_view link(target,size);
    if (link=="var/home" || link=="/var/home") return "/var"+path;
    return path;
}

void Desktop::openWebsite(QWidget *owner,Website site) {
    const QString url=site==Website::Releases?"https://github.com/iruixos/DiskLens/releases":
        site==Website::GitHub?"https://github.com/iruixos":"https://iruixos.com";
    auto msg=portal("OpenURI");
    msg<<QString()<<url<<QVariantMap{};
    request(owner,msg,[owner,url]{
        if (!QDesktopServices::openUrl(QUrl(url)))
            QMessageBox::warning(owner,"Open website","Could not open "+url+" in your default browser.");
    });
}

void Desktop::openLocation(QWidget *owner,const std::string &path,uint64_t mount,bool folder) {
    std::error_code ec;
    const auto absolute=std::filesystem::absolute(path,ec);
    if (ec) return unavailable(owner);
    const int target=checkedPath(absolute.native(),mount,folder);
    if (target<0) return unavailable(owner);
    close(target);

    const auto encoded=QByteArray::fromStdString(absolute.native()).toPercentEncoding("/");
    const auto uri=QString::fromLatin1("file://"+encoded);
    auto msg=QDBusMessage::createMethodCall("org.freedesktop.FileManager1",
        "/org/freedesktop/FileManager1","org.freedesktop.FileManager1",folder?"ShowFolders":"ShowItems");
    msg<<QStringList{uri}<<QString();
    const auto directory=folder?absolute:absolute.parent_path();
    request(owner,msg,[this,owner,directory,mount]{
        // Fallback for desktops without FileManager1. Give the portal a
        // directory descriptor only, even when the user selected a file.
        const int fd=checkedPath(directory.native(),mount,true);
        if (fd<0) return unavailable(owner);
        QDBusUnixFileDescriptor dir;
        dir.giveFileDescriptor(fd);
        auto fallback=portal("OpenFile");
        fallback<<QString()<<QVariant::fromValue(dir)<<QVariantMap{};
        request(owner,fallback,[owner]{
            QMessageBox::warning(owner,"Open location",
                "Could not contact a file manager. Check your desktop's file manager and portal settings.");
        });
    });
}
}
