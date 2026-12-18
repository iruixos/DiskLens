#include "logout.hpp"
#include <QCoreApplication>
#include <cassert>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <X11/SM/SMlib.h>

// Each byte represents one message from a private, simulated session manager.
// Drive the real Qt notifier and XSMP callbacks without contacting the desktop.
namespace {
int channel[2], opens=0, closes=0, requests=0, cancellations=0, replies=0;
SmcCallbacks callbacks{};
SmcConn client=reinterpret_cast<SmcConn>(&callbacks);
SmcInteractProc interaction=nullptr;
SmPointer context=nullptr;
bool restartDisabled=false;

void sendEvent(char message) {
    assert(write(channel[1],&message,1)==1);
    QCoreApplication::processEvents();
}
}

extern "C" {
SmcConn __wrap_SmcOpenConnection(char *addresses,SmPointer,int,int,unsigned long mask,
    SmcCallbacks *handlers,const char *,char **id,int,char *) {
    assert(!strcmp(addresses,"local/test,unix/test"));
    assert(mask & SmcSaveYourselfProcMask);
    assert(mask & SmcShutdownCancelledProcMask);
    assert(pipe2(channel,O_NONBLOCK|O_CLOEXEC)==0);
    ++opens;
    callbacks=*handlers;
    *id=strdup("test");
    return client;
}
SmcCloseStatus __wrap_SmcCloseConnection(SmcConn connection,int,char **) {
    assert(connection==client && closes<opens);
    ++closes;
    close(channel[0]);
    close(channel[1]);
    return SmcClosedNow;
}
void __wrap_SmcSetProperties(SmcConn,int count,SmProp **props) {
    for (int i=0;i<count;++i)
        if (!strcmp(props[i]->name,SmRestartStyleHint))
            restartDisabled=*static_cast<unsigned char*>(props[i]->vals->value)==SmRestartNever;
}
IceConn __wrap_SmcGetIceConnection(SmcConn c) {return reinterpret_cast<IceConn>(c);}
void __wrap_IceSetShutdownNegotiation(IceConn,Bool negotiate) {assert(!negotiate);}
int __wrap_IceConnectionNumber(IceConn) {return channel[0];}
Status __wrap_SmcInteractRequest(SmcConn,int type,SmcInteractProc proc,SmPointer data) {
    assert(type==SmDialogNormal);
    ++requests;
    interaction=proc;
    context=data;
    return True;
}
void __wrap_SmcInteractDone(SmcConn,Bool cancel) {
    assert(cancel);
    ++cancellations;
}
void __wrap_SmcSaveYourselfDone(SmcConn,Bool) {++replies;}
IceProcessMessagesStatus __wrap_IceProcessMessages(IceConn,IceReplyWaitInfo *,Bool *) {
    char event;
    assert(read(channel[0],&event,1)==1);
    auto &save=callbacks.save_yourself;
    auto &abort=callbacks.shutdown_cancelled;
    switch (event) {
    case 'C': case 'F': case 'S':
        save.callback(client,save.client_data,SmSaveBoth,event!='C',
                      event=='F'?SmInteractStyleNone:SmInteractStyleAny,False);
        break;
    case 'I': interaction(client,context); break;
    case 'A': abort.callback(client,abort.client_data); break;
    case 'X': return IceProcessMessagesIOError;
    default: assert(false);
    }
    return IceProcessMessagesSuccess;
}
}

void checkLogout() {
    int notices=0,lost=0;
    auto guard=[&](const QByteArray &addresses) {
        return lens::watchLogout(addresses,[&]{++notices;},[&]{++lost;});
    };
    assert(!guard("") && !guard("tcp/test") && !opens);
    auto session=guard("local/test,tcp/test,unix/test");
    assert(session && restartDisabled);
    sendEvent('C');  // Ordinary checkpoint
    sendEvent('F');  // Interaction forbidden
    assert(!requests && replies==2 && !notices);
    sendEvent('S');  // Restart pending, wait for permission to interact
    assert(requests==1 && replies==2 && !cancellations && !notices);
    sendEvent('I');
    assert(cancellations==1 && replies==3 && notices==1);
    sendEvent('A');
    sendEvent('S');
    sendEvent('A');  // Another application cancelled first
    assert(requests==2 && cancellations==1 && replies==4 && notices==1);
    sendEvent('S');
    sendEvent('I');
    assert(cancellations==2 && replies==5 && notices==2);
    session.reset();
    assert(closes==1 && !lost);
    session=guard("local/test,unix/test");
    sendEvent('X');
    assert(lost==1 && closes==2);
    session.reset();
    assert(closes==2 && notices==2);
}
