// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#pragma once
#include <QJsonObject>
#include <QPointer>
#include <QTimer>

class QDialog;
class QSocketNotifier;

namespace lens {
class Window;
class VersionButton;
class UpdateDialog;

// The read-only GUI can choose when to check and confirm one specific
// download. The AppImage parent alone can stage or replace that image.
class Updates final : public QObject {
public:
    explicit Updates(Window *owner);
    ~Updates() override;
    QWidget *button() const;
    void setReducedMotion(bool value);
    void setBusy(bool value);
    void start();

private:
    enum class State { Idle, Checking, Downloading, Current, Ready, Installing, Offline, Error };
    bool eventFilter(QObject *,QEvent *) override;
    bool attach();
    void disconnectChannel();
    void send(const QJsonObject &message);
    void readMessages();
    bool receive(const QJsonObject &message);
    bool canInstall() const;
    bool working() const;
    void savePreferences();
    void applyPreferences(const QJsonObject &choices);
    void schedule(bool startup=false);
    void check(bool automatic);
    void browse(bool refresh);
    void endBrowse();
    bool receiveVersions(const QJsonObject &message);
    void prepareVersion();
    void install();
    void makeDialog();
    QJsonObject verity;
    void render();
    void open();
    void presentNotice();

    Window *owner;
    VersionButton *button_;
    UpdateDialog *dialog=nullptr;
    QPointer<QDialog> resultDialog;
    QTimer startup, periodic, notice;
    int reader_=-1, writer_=-1;
    QSocketNotifier *notifier_=nullptr;
    QByteArray buffer_;
    QJsonObject preferences, selection;
    QString candidate, digest, detail, pendingResult, listWarning;
    int downloaded=0, downloadTotal=0;
    unsigned retry=0;
    bool automaticCheck=false;
    State state=State::Idle;
    bool connected=false, supported=false, first=false, saving=false, saveError=false;
    bool pending=false, busy=false;
    bool browsing=false, listing=false, resumeStartup=false, leavePreviews=false;
};
}
