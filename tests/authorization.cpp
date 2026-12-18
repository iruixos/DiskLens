// Exercise the real one-shot helper without a running bus or elevated access.
// Link-time doubles handle only transport. libsystemd encodes the messages,
// the service checks authorization, and the desktop uses the real streams.
#include "admin_service.hpp"
#include "admin.hpp"
#include "guard.hpp"
#include <cassert>
#include <cerrno>
#include <cstdarg>
#include <fcntl.h>
#include <filesystem>
#include <future>
#include <iostream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace lens;
using namespace std::literals;

namespace {
enum class Answer { Allow, Deny, Malformed, Timeout, MissingSender };
struct Request {
    std::string_view method;
    bool external;
    Answer answer;
    const sd_bus_vtable *table=nullptr;
    void *context=nullptr;
    std::promise<admin::Channel> reply{};
    int checks=0,discoveries=0;
};
thread_local Request *request;
Inventory fixture;

void seal(sd_bus_message *message,uint64_t serial) {
    assert(sd_bus_message_seal(message,serial,0)>=0 && sd_bus_message_rewind(message,1)>=0);
}

void runHelper(Request &test) {
    request=&test;
    // A descriptor pair gives libsystemd a private message context. No
    // address is bound and there is no connection to a desktop or system bus.
    int fds[2];
    assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,fds)==0);
    sd_bus *bus=nullptr;
    assert(sd_bus_new(&bus)==0 && sd_bus_set_fd(bus,fds[0],fds[0])>=0 && sd_bus_start(bus)>=0);
    assert(admin::serveRequest(bus,[]{++request->discoveries;return fixture;})==0);
    if (test.answer==Answer::Allow) assert(open("canary",O_RDONLY)<0 && errno==EACCES);
    sd_bus_close_unref(bus);
    close(fds[1]);
}
}

extern "C" int __wrap_sd_bus_add_object_vtable(sd_bus *,sd_bus_slot **,const char *path,const char *interface,
                                               const sd_bus_vtable *table,void *context) {
    assert(std::string_view(path)==admin::path && std::string_view(interface)==admin::service);
    request->table=table;
    request->context=context;
    return 1;
}

extern "C" int __wrap_sd_bus_request_name(sd_bus *,const char *name,uint64_t flags) {
    assert(std::string_view(name)==admin::service && !flags);
    return 1;
}

extern "C" int __wrap_sd_bus_process(sd_bus *bus,sd_bus_message **) {
    sd_bus_message *message=nullptr;
    const auto method=request->method;
    assert(sd_bus_message_new_method_call(bus,&message,admin::service,admin::path,admin::service,method.data())>=0);
    if (request->answer!=Answer::MissingSender) assert(sd_bus_message_set_sender(message,":1.42")>=0);
    assert(sd_bus_message_append(message,"b",int(request->external))>=0);
    if (method.ends_with("Profile")) assert(sd_bus_message_append(message,"uu",17u,8u)>=0);
    if (method.starts_with("ScanTarget")) {
        auto bytes=ScanTarget{{MountRef(fixture.volumes.front())},{}}.encode();
        assert(sd_bus_message_append_array(message,'y',bytes.data(),bytes.size())>=0);
    }
    seal(message,1);
    for (auto item=request->table;item->type!=_SD_BUS_VTABLE_END;++item) {
        if (item->type!=_SD_BUS_VTABLE_METHOD || method!=item->x.method.member) continue;
        assert(sd_bus_message_has_signature(message,item->x.method.signature)>0);
        int rc=item->x.method.handler(message,request->context,nullptr);
        sd_bus_message_unref(message);
        assert(rc==1);
        return rc;
    }
    assert(false && "Missing helper method");
    return -ENOENT;
}

extern "C" int __wrap_sd_bus_call_method(sd_bus *bus,const char *destination,const char *path,const char *interface,
                                        const char *member,sd_bus_error *,sd_bus_message **reply,const char *types,...) {
    assert(++request->checks==1);
    assert(destination=="org.freedesktop.PolicyKit1"sv && path=="/org/freedesktop/PolicyKit1/Authority"sv);
    assert(interface=="org.freedesktop.PolicyKit1.Authority"sv && member=="CheckAuthorization"sv);
    assert(types=="(sa{sv})sa{ss}us"sv);
    sd_bus_message *call=nullptr;
    assert(sd_bus_message_new_method_call(bus,&call,destination,path,interface,member)>=0);
    va_list args;
    va_start(args,types);
    assert(sd_bus_message_appendv(call,types,args)>=0);
    va_end(args);
    seal(call,2);
    const char *subject,*key,*sender,*action,*cancel;
    uint32_t flags;
    assert(sd_bus_message_read(call,"(sa{sv})sa{ss}us",&subject,1,&key,"s",&sender,&action,0,&flags,&cancel)>0);
    assert(subject=="system-bus-name"sv && key=="name"sv && sender==":1.42"sv && flags==1 && !*cancel);
    assert(std::string_view(action)==(request->external?"com.iruixos.disklens.scan-external":"com.iruixos.disklens.scan"));
    if (request->answer==Answer::Timeout) {
        sd_bus_message_unref(call);
        return -ETIMEDOUT;
    }
    assert(sd_bus_message_new_method_return(call,reply)>=0);
    sd_bus_message_unref(call);
    if (request->answer==Answer::Malformed) assert(sd_bus_message_append(*reply,"b",1)>=0);
    else assert(sd_bus_message_append(*reply,"(bba{ss})",int(request->answer==Answer::Allow),0,0)>=0);
    seal(*reply,3);
    return 1;
}

extern "C" int __wrap_sd_bus_reply_method_errorf(sd_bus_message *,const char *error,const char *,...) {
    assert(std::string_view(error)==SD_BUS_ERROR_ACCESS_DENIED);
    request->reply.set_value({-1,-1});
    return 1;
}

extern "C" int __wrap_sd_bus_reply_method_return(sd_bus_message *,const char *types,...) {
    assert(types=="hh"sv);
    va_list args;
    va_start(args,types);
    int input=va_arg(args,int),output=va_arg(args,int);
    va_end(args);
    // Guard the D-Bus transport on enforcing systems. In particular, the
    // data stream must not become an extra input to the privileged service.
    struct stat in{},out{};
    assert(fstat(input,&in)==0 && fstat(output,&out)==0);
    for (int fd:{input,output}) {
        assert((fcntl(fd,F_GETFD)&FD_CLOEXEC)!=0 && (fcntl(fd,F_GETFL)&O_NONBLOCK)!=0);
    }
    if (S_ISSOCK(in.st_mode)) {
        assert(S_ISSOCK(out.st_mode));
        char byte;
        assert(send(input,"x",1,MSG_NOSIGNAL|MSG_DONTWAIT)==-1 && errno==EPIPE);
        assert(recv(output,&byte,1,MSG_DONTWAIT)==0);
    } else {
        int probe[2];
        assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,probe)==0);
        assert(shutdown(probe[0],SHUT_WR)<0 && (errno==EPERM || errno==EACCES));
        close(probe[0]);close(probe[1]);
        assert(S_ISFIFO(in.st_mode) && S_ISFIFO(out.st_mode));
        assert((fcntl(input,F_GETFL)&O_ACCMODE)==O_RDONLY && (fcntl(output,F_GETFL)&O_ACCMODE)==O_WRONLY);
    }
    request->reply.set_value({dup(input),dup(output)});
    return 1;
}

extern "C" int __wrap_sd_bus_flush(sd_bus *) {return 0;}

int main() {
    assert(getuid()!=0 && restrictFilesystem());
    struct statx st{};
    assert(statx(AT_FDCWD,"Authorization",AT_SYMLINK_NOFOLLOW,STATX_MNT_ID|STATX_TYPE,&st)==0 && S_ISDIR(st.stx_mode));
    const auto root=std::filesystem::current_path()/"Authorization";
    fixture.volumes={{st.stx_mnt_id,root.string(),"/dev/test","fixture","/"}};
    int cases=0;
    for (std::string_view method:{"Scan","ScanTarget","ScanProfile","ScanTargetProfile"})
    for (bool external:{false,true})
    for (auto answer:{Answer::Allow,Answer::Deny,Answer::Malformed,Answer::Timeout,Answer::MissingSender}) {
        Request test{method,external,answer};
        auto response=test.reply.get_future();
        std::jthread helper(runHelper,std::ref(test));
        assert(response.wait_for(3s)==std::future_status::ready);
        auto channel=response.get();
        if (answer==Answer::Allow) {
            assert(channel.input>=0 && channel.output>=0);
            Progress progress;
            if (method.starts_with("ScanTarget")) progress.target={{MountRef(fixture.volumes.front())},{}};
            if (method.ends_with("Profile")) progress.pacing={17,8};
            unsigned unknown=0;
            auto report=admin::receive(channel,external,progress,{},unknown);
            close(channel.input);
            close(channel.output);
            assert(!unknown && !report.stopped && report.total.files==1 && !report.total.skipped);
        } else assert(channel.input==-1 && channel.output==-1);
        helper.join();
        assert(test.checks==(answer==Answer::MissingSender?0:1));
        assert(test.discoveries==(answer==Answer::Allow?1:0));
        ++cases;
    }
    std::cout<<cases<<" in-memory helper authorization checks passed.\n";
}
