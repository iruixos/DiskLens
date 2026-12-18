#include "window.hpp"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <optional>

namespace lens {
namespace {
using Manager=HelperSetup::Manager;

// Match the release order used by the AppImage updater. Qt's numeric version
// prefix alone would treat alpha4, rc1 and the final release as equivalent.
using Order=std::array<int,5>;
std::optional<Order> order(const QString &v) {
    static const QRegularExpression expression(
        R"(\A(0|[1-9]\d{0,8})\.(0|[1-9]\d{0,8})\.(0|[1-9]\d{0,8})(?:(alpha|beta|rc)([1-9]\d{0,8}))?\z)");
    const auto m=expression.match(v);
    if (!m.hasMatch()) return {};
    const auto stage=m.captured(4);
    return Order{m.captured(1).toInt(),m.captured(2).toInt(),m.captured(3).toInt(),
                 stage=="alpha"?0:stage=="beta"?1:stage=="rc"?2:3,m.captured(5).toInt()};
}

// rpm-ostree reports local RPMs by NEVRA, sometimes prefixed by a checksum.
// Never infer a package from a free-form command transcript or release title.
std::optional<QString> localVersion(const QJsonObject &deployment) {
    static const QRegularExpression package(
        R"(\A(?:[a-f0-9]{64}:)?disklens-admin-(?:0:)?([0-9.]+(?:~?(?:alpha|beta|rc)[0-9]+)?)-[0-9]+(?:\.[A-Za-z0-9]+)*\.x86_64\z)");
    const auto packages=deployment.value("requested-local-packages");
    if (!packages.isArray()) return {};
    QString found;
    for (const auto &item:packages.toArray()) {
        if (!item.isString()) return {};
        const auto text=item.toString();
        const auto match=package.match(text);
        if (!match.hasMatch()) {
            if (text.startsWith("disklens-admin-") || text.contains(":disklens-admin-")) return {};
            continue;
        }
        auto v=match.captured(1).remove('~');
        if (!order(v) || !found.isEmpty()) return {};
        found=v;
    }
    return found;
}
}

HelperSetup::Manager HelperSetup::select(const QString &os,const QString &cpu,bool atomic,
                                         const std::function<bool(const QString &)> &executable) {
    if (cpu!="x86_64") return Manager::Unsupported;
    // Never try a mutable package manager on an image-based system, even
    // when it has a dnf compatibility wrapper or more than one package tool.
    if (atomic || os=="bazzite")
        return (os=="bazzite" || os=="fedora") && executable("/usr/bin/rpm-ostree") ?
            Manager::Ostree:Manager::Unsupported;
    if ((os=="arch" || os=="cachyos") && executable("/usr/bin/pacman")) return Manager::Pacman;
    if ((os=="debian" || os=="ubuntu" || os=="linuxmint") && executable("/usr/bin/dpkg")) return Manager::Dpkg;
    if (os=="fedora" && executable("/usr/bin/dnf")) return Manager::Dnf;
    return Manager::Unsupported;
}

QString HelperSetup::managerName() const {
    switch (manager) {
    case Manager::Pacman: return "pacman";
    case Manager::Dpkg: return "dpkg";
    case Manager::Dnf: return "DNF";
    case Manager::Ostree: return "rpm-ostree";
    default: return {};
    }
}

QString HelperSetup::packageName(Manager manager) {
    switch (manager) {
    case Manager::Pacman: return QString("disklens-admin-%1-1-x86_64.pkg.tar.zst").arg(version);
    case Manager::Dpkg: return QString("disklens-admin_%1-1_amd64.deb").arg(version);
    case Manager::Dnf: case Manager::Ostree:
        return QString("disklens-admin-%1-1.x86_64.rpm").arg(version);
    default: return {};
    }
}

QByteArray HelperSetup::bundled(Manager manager) {
    if (manager==Manager::Unsupported) return {};
    QFile archive(":/admin/"+packageName(manager));
    if (!archive.open(QIODevice::ReadOnly)) return {};
    return archive.readAll();
}

HelperSetup::Status HelperSetup::installed(const QString &marker) {
    const auto v=order(marker),target=order(version);
    if (!v || !target) return {Other,{}};
    return {*v==*target?Current:*v<*target?Older:Other,marker};
}

bool HelperSetup::checksPoolMembers(const QString &marker) {
    const auto installedVersion=order(marker);
    return installedVersion && *installedVersion>=Order{0,10,1,3,0};
}

HelperSetup::Status HelperSetup::deployment(Status active,const QByteArray &json) {
    const Status unknown{UnknownDeployment,active.version};
    const auto deployments=QJsonDocument::fromJson(json).object().value("deployments").toArray();
    if (deployments.isEmpty()) return unknown;
    const auto next=deployments.first().toObject();
    if (!next.value("booted").isBool() || next.value("osname").toString().isEmpty() ||
        next.value("finalization-locked").toBool()) return unknown;
    if (next.value("booted").toBool()) return active;
    // Only entry zero will boot by default. Ignore previous rollback entries
    // and an unrelated installation of a different OS on the same machine.
    for (const auto &item:deployments) {
        const auto booted=item.toObject();
        if (!booted.value("booted").toBool()) continue;
        if (booted.value("osname")!=next.value("osname")) return unknown;
        auto future=localVersion(next),previous=localVersion(booted);
        if (!future || !previous) return unknown;
        if (*future==*previous || *future==active.version) return active;
        if (future->isEmpty()) return {PendingRemoval,active.version};
        return {Pending,*future};
    }
    return unknown;
}
}
