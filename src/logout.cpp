#include "logout.hpp"
#include <QSocketNotifier>
#include <cstdlib>
#include <X11/SM/SMlib.h>

namespace lens {
namespace {
// libICE's default I/O error handler terminates the client. Handle a lost
// session manager as loss of protection, keeping the scan and window alive.
struct IceCall {
    IceIOErrorHandler previous=IceSetIOErrorHandler([](IceConn){});
    ~IceCall() {IceSetIOErrorHandler(previous);}
};

// On Plasma Wayland, KSMServer consults XSMP clients before KWin sends
// ordinary close requests to Wayland windows. Qt's XCB backend already
// handles XSMP itself, so this registration is only used on Wayland.
class LogoutRegistration final : public QObject {
    SmcConn client=nullptr;
    QSocketNotifier *socket=nullptr;
    bool waiting=false, ending=false;
    std::function<void()> cancelled, disconnected;

    static void interact(SmcConn connection,SmPointer data) {
        auto &self=*static_cast<LogoutRegistration *>(data);
        if (!self.waiting) return;
        self.waiting=false;
        SmcInteractDone(connection,True);
        SmcSaveYourselfDone(connection,True);
        self.cancelled();
    }
    static void save(SmcConn connection,SmPointer data,int,Bool shutdown,int style,Bool) {
        auto &self=*static_cast<LogoutRegistration *>(data);
        // Registration and ordinary session checkpoints must always succeed.
        if (shutdown && style==SmInteractStyleAny &&
            SmcInteractRequest(connection,SmDialogNormal,interact,data)) {
            self.waiting=true;
            return;
        }
        SmcSaveYourselfDone(connection,True);
    }
    static void aborted(SmcConn connection,SmPointer data) {
        auto &self=*static_cast<LogoutRegistration *>(data);
        if (self.waiting) {
            self.waiting=false;
            SmcSaveYourselfDone(connection,False);
        }
    }
    void release() {
        if (socket) socket->setEnabled(false);
        if (!client) return;
        IceCall guard;
        SmcCloseConnection(client,0,nullptr);
        client=nullptr;
    }
public:
    LogoutRegistration(std::function<void()> notify,std::function<void()> lost)
        :cancelled(std::move(notify)),disconnected(std::move(lost)) {}
    ~LogoutRegistration() override {release();}

    bool open(QByteArray addresses) {
        SmcCallbacks callbacks{};
        callbacks.save_yourself={save,this};
        callbacks.shutdown_cancelled={aborted,this};
        callbacks.save_complete={[](SmcConn,SmPointer){},this};
        callbacks.die={[](SmcConn,SmPointer data){
            static_cast<LogoutRegistration *>(data)->ending=true;
        },this};
        char error[256]{},*id=nullptr;
        IceCall guard;
        client=SmcOpenConnection(addresses.data(),nullptr,SmProtoMajor,SmProtoMinor,
            SmcSaveYourselfProcMask|SmcShutdownCancelledProcMask|SmcSaveCompleteProcMask|SmcDieProcMask,
            &callbacks,nullptr,&id,sizeof(error),error);
        if (!client) return false;
        std::free(id);
        auto ice=SmcGetIceConnection(client);
        IceSetShutdownNegotiation(ice,False);
        char program[]="iruixos DiskLens",name[]=SmProgram,type[]=SmARRAY8;
        char hint[]=SmRestartStyleHint,card[]=SmCARD8;
        unsigned char never=SmRestartNever;
        SmPropValue title{sizeof(program)-1,program},style{1,&never};
        SmProp app{name,type,1,&title},restart{hint,card,1,&style};
        SmProp *properties[]={&app,&restart};
        SmcSetProperties(client,2,properties);
        socket=new QSocketNotifier(IceConnectionNumber(ice),QSocketNotifier::Read,this);
        connect(socket,&QSocketNotifier::activated,this,[this,ice]{
            IceCall guard;
            const auto status=IceProcessMessages(ice,nullptr,nullptr);
            if (!ending && status==IceProcessMessagesSuccess) return;
            if (status==IceProcessMessagesConnectionClosed) client=nullptr;
            release();
            disconnected();
        });
        return true;
    }
};
}

std::unique_ptr<QObject> watchLogout(const QByteArray &addresses,
    std::function<void()> cancelled,std::function<void()> disconnected) {
    QList<QByteArray> local;
    for (const auto &id:addresses.split(','))
        if (id.startsWith("local/") || id.startsWith("unix/")) local.append(id);
    if (local.isEmpty()) return {};
    auto registration=std::make_unique<LogoutRegistration>(std::move(cancelled),std::move(disconnected));
    if (!registration->open(local.join(','))) return {};
    return registration;
}
}
