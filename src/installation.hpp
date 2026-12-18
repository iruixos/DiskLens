#pragma once
#include <QString>
#include <QStringList>
#include <functional>

class QWidget;
class QLabel;
class QPushButton;
class QProcess;

namespace lens {
struct ScanTarget;
// Installation and scan authorization are separate, explicit actions.
// Supply a test double to exercise the UI without launching a terminal.
struct HelperSetup {
    enum class Manager { Unsupported, Pacman, Dpkg, Dnf, Ostree };
    enum State { Missing, Older, Current, Other, Incomplete, Pending, PendingRemoval, UnknownDeployment };
    struct Status {
        State state=Missing;
        QString version;
    };
    // Home checks the local version on a worker. Settings also checks on
    // demand, so this callback must be safe to call from either thread.
    std::function<Status()> inspect;
    // The application never accepts an external package path or executable.
    std::function<QByteArray()> package;
    std::function<bool(const QStringList &)> openTerminal;
    Manager manager=Manager::Unsupported;
    // An engaged launcher uses desktop-only authentication.
    std::function<void(QProcess &,const QStringList &)> runEmbedded{};
    std::function<bool(const ScanTarget &,bool)> allowsScope{};
    // Live host inspection and external terminal startup can wait on a
    // process. In-memory providers can answer synchronously.
    bool usesHostCommands=false;
    static bool checksPoolMembers(const QString &marker);
    static HelperSetup local();
    static Manager select(const QString &os,const QString &cpu,bool atomic,
                          const std::function<bool(const QString &)> &executable);
    static QString packageName(Manager manager);
    static QByteArray bundled(Manager manager);
    static Status installed(const QString &marker);
    static Status deployment(Status active,const QByteArray &json);
    QString managerName() const;
    void install(QWidget *parent,bool upgrade) const;
};

void showHelperSetup(QLabel *description,QPushButton *install,HelperSetup::Manager manager,
                     const HelperSetup::Status &state,bool available);
}
