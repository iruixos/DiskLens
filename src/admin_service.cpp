#include "admin_service.hpp"
#include "admin.hpp"
#include "guard.hpp"
#include <cerrno>
#include <chrono>
#include <memory>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace lens::admin {
int decodeRequest(sd_bus_message *m,ScanRequest &result) {
    // Keep the original signatures for Balanced. Additional methods carry
    // only bounded scheduling settings and preserve the target distinction.
    const char *member=sd_bus_message_get_member(m);
    if (!member || sd_bus_message_get_expect_reply(m)<=0) return -EINVAL;
    const std::string_view name(member);
    const bool targeted=name=="ScanTarget" || name=="ScanTargetProfile";
    const bool profiled=name=="ScanProfile" || name=="ScanTargetProfile";
    if (!targeted && !profiled && name!="Scan") return -EINVAL;
    const char *signature=targeted?(profiled?"buuay":"bay"):(profiled?"buu":"b");
    if (sd_bus_message_has_signature(m,signature)<=0) return -EINVAL;
    ScanRequest request;
    int external=0;
    if (sd_bus_message_read(m,"b",&external)<=0) return -EINVAL;
    if (profiled && (sd_bus_message_read(m,"uu",&request.pacing.niceLevel,&request.pacing.breakMs)<=0 ||
                     !request.pacing.valid()))
        return -EINVAL;
    if (targeted) {
        const void *bytes=nullptr;
        size_t length=0;
        if (sd_bus_message_read_array(m,'y',&bytes,&length)<=0 || !length || length>ScanTarget::maxBytes)
            return -EINVAL;
        try { request.target=ScanTarget::decode({static_cast<const char*>(bytes),length}); }
        catch (const TargetError &) {return -EINVAL;}
        catch (...) {return -ENOMEM;}
    }
    request.external=external;
    result=std::move(request);
    return 0;
}

namespace {
// Fedora's SELinux policy can prevent the system bus from relaying a
// service's anonymous pipes. Keep the two existing one-way byte streams
// using unnamed Unix sockets. Disable both unused halves before sending
// either descriptor. There is no path, listener or new policy grant.
bool oneWayStream(int fd[2]) {
    if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0,fd)<0) return false;
    if (shutdown(fd[0],SHUT_WR)==0 && shutdown(fd[1],SHUT_RD)==0) return true;
    const int error=errno;
    close(fd[0]);close(fd[1]);
    // Some restricted environments allow local IPC but deny shutdown(2).
    // Discard both ends and use the original, inherently one-way pipe.
    return (error==EPERM || error==EACCES) && pipe2(fd,O_CLOEXEC|O_NONBLOCK)==0;
}

struct Request : ScanRequest {
    sd_bus_message *call=nullptr;
    ~Request() {sd_bus_message_unref(call);}
};

int acceptRequest(sd_bus_message *m,void *data,sd_bus_error *) {
    auto &request=*static_cast<Request*>(data);
    if (request.call)
        return sd_bus_reply_method_errorf(m,SD_BUS_ERROR_LIMITS_EXCEEDED,"A scan is already in progress.");
    if (int rc=decodeRequest(m,request);rc<0) return rc;
    request.call=sd_bus_message_ref(m);
    return 1;
}

const sd_bus_vtable methods[]={
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Scan","b","hh",acceptRequest,SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ScanTarget","bay","hh",acceptRequest,SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ScanProfile","buu","hh",acceptRequest,SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ScanTargetProfile","buuay","hh",acceptRequest,SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};

bool authorize(sd_bus *bus,const Request &request) {
    // Use the bus-assigned unique sender, never a PID or identity supplied
    // in arguments. Each scope has a separate, non-retained polkit action.
    const char *sender=sd_bus_message_get_sender(request.call);
    if (!sender || sender[0]!=':') return false;
    const char *action=request.external?"com.iruixos.disklens.scan-external":"com.iruixos.disklens.scan";
    sd_bus_message *reply=nullptr;
    int rc=sd_bus_call_method(bus,"org.freedesktop.PolicyKit1","/org/freedesktop/PolicyKit1/Authority",
        "org.freedesktop.PolicyKit1.Authority","CheckAuthorization",nullptr,&reply,
        "(sa{sv})sa{ss}us","system-bus-name",1,"name","s",sender,action,0,1u,"");
    std::unique_ptr<sd_bus_message,decltype(&sd_bus_message_unref)> holder(reply,sd_bus_message_unref);
    int allowed=0;
    return rc>=0 && sd_bus_message_has_signature(reply,"(bba{ss})")>0 &&
        sd_bus_message_enter_container(reply,'r',"bba{ss}")>0 &&
        sd_bus_message_read(reply,"b",&allowed)>0 && allowed;
}
}

int serveRequest(sd_bus *bus,Inventory (*inventory)()) {
    Request request;
    if (sd_bus_set_method_call_timeout(bus,120000000)<0 ||
        sd_bus_add_object_vtable(bus,nullptr,path,service,methods,&request)<0 ||
        sd_bus_request_name(bus,service,0)<0) return 1;
    using namespace std::chrono;
    auto expires=steady_clock::now()+seconds(15);
    while (!request.call) {
        if (steady_clock::now()>=expires) return 0;
        int rc=sd_bus_process(bus,nullptr);
        if (rc<0 || (rc==0 && sd_bus_wait(bus,1000000)<0)) return 1;
    }
    if (!authorize(bus,request)) {
        sd_bus_reply_method_errorf(request.call,SD_BUS_ERROR_ACCESS_DENIED,"Administrator authentication was not approved.");
        return 0;
    }
    int feed[2],control[2];
    if (!oneWayStream(feed)) return 1;
    if (!oneWayStream(control)) {
        close(feed[0]);close(feed[1]);
        return 1;
    }
    int rc=sd_bus_reply_method_return(request.call,"hh",feed[0],control[1]);
    close(feed[0]);close(control[1]);
    bool ok=rc>=0 && sd_bus_flush(bus)>=0;
    if (ok) {
        try {
            Progress progress;
            progress.pacing=request.pacing;
            progress.target=std::move(request.target);
            auto devices=inventory();
            if (!denyFileContents()) ok=false;
            else serve({control[0],feed[1]},devices,request.external,progress);
        } catch (...) {ok=false;}
    }
    close(control[0]);close(feed[1]);
    return ok?0:1;
}
}
