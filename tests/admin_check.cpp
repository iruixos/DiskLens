// Only run via tests/admin.py with synthetic mounts and a simulated authorizer.
#include "admin_service.hpp"
#include "admin.hpp"
#include "guard.hpp"
#include "window.hpp"
#include "theme.hpp"
#include <QApplication>
#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusConnectionInterface>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QTreeWidget>
#include <QThread>
#include <QMenu>
#include <QSlider>
#include <QDir>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeView>
#include <QTabBar>
#include <QKeyEvent>
#include <cassert>
#include <fcntl.h>
#include <iostream>
#include <semaphore>

#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/resource.h>
#include <unistd.h>

using namespace lens;
void fixtureSubvolumes(const char *,const char *);
void slowFixture(bool);
void fixtureMissingBlocks(bool);
namespace {
std::string caller;
Inventory fixture;
std::atomic<int> discoveries=0;
struct Approval { bool approved,external; Pacing pacing{}; };

// Exercise the helper's real decoder with sealed, typed D-Bus messages.
// A local descriptor pair supplies libsystemd's message context. Nothing
// is sent to a service and no system or session bus is needed.
std::optional<admin::ScanRequest> decode(const QDBusMessage &call) {
    int fds[2];
    assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,fds)==0);
    sd_bus *bus=nullptr;
    assert(sd_bus_new(&bus)==0 && sd_bus_set_fd(bus,fds[0],fds[0])>=0 && sd_bus_start(bus)>=0);
    sd_bus_message *m=nullptr;
    assert(sd_bus_message_new_method_call(bus,&m,admin::service,admin::path,admin::service,
                                          call.member().toLatin1().constData())>=0);
    for (const auto &arg:call.arguments()) {
        switch (arg.typeId()) {
            case QMetaType::Bool: assert(sd_bus_message_append(m,"b",int(arg.toBool()))>=0);break;
            case QMetaType::UInt: assert(sd_bus_message_append(m,"u",arg.toUInt())>=0);break;
            case QMetaType::Int: assert(sd_bus_message_append(m,"i",arg.toInt())>=0);break;
            case QMetaType::QByteArray: {
                auto bytes=arg.toByteArray();
                assert(sd_bus_message_append_array(m,'y',bytes.constData(),bytes.size())>=0);
                break;
            }
            default: assert(false);
        }
    }
    assert(sd_bus_message_seal(m,1,0)>=0 && sd_bus_message_rewind(m,1)>=0);
    admin::ScanRequest result;
    int rc=admin::decodeRequest(m,result);
    sd_bus_message_unref(m);
    sd_bus_close_unref(bus);
    close(fds[1]);
    if (rc<0) return {};
    return result;
}

void checkRequests() {
    auto parse=[](QString method,QVariantList args){
        auto call=QDBusMessage::createMethodCall(admin::service,admin::path,admin::service,method);
        call.setArguments(args);
        return decode(call);
    };
    const ScanTarget selected{{MountRef(fixture.volumes.front())},{}};
    const auto target=QByteArray::fromStdString(selected.encode());
    auto legacy=parse("Scan",{false}),legacyTarget=parse("ScanTarget",{false,target});
    assert(legacy && legacy->pacing==Pacing{} && legacy->target.all());
    assert(legacyTarget && legacyTarget->target==selected && legacyTarget->pacing==Pacing{});
    for (Pacing p:{Pacing{15,2},Pacing{19,30},Pacing{17,8}}) {
        auto all=parse("ScanProfile",{false,p.niceLevel,p.breakMs});
        auto focused=parse("ScanTargetProfile",{true,p.niceLevel,p.breakMs,target});
        assert(all && all->target.all() && !all->external && all->pacing==p);
        assert(focused && focused->target==selected && focused->external && focused->pacing==p);
    }
    for (Pacing p:{Pacing{14,12},Pacing{20,12},Pacing{15,1},Pacing{19,31},Pacing{UINT32_MAX,0}}) {
        assert(!parse("ScanProfile",{false,p.niceLevel,p.breakMs}));
        assert(!parse("ScanTargetProfile",{true,p.niceLevel,p.breakMs,target}));
    }
    assert(!parse("ScanProfile",{false,15,12}) && !parse("Scan",{false,15u,12u}));
    assert(!parse("ScanTargetProfile",{false,15u,12u}));
    assert(!parse("ScanTargetProfile",{false,15u,12u,QByteArray()}));
    assert(!parse("ScanTargetProfile",{false,15u,12u,QByteArray("bad")}));
    assert(!parse("ScanProfile",{false,15u,12u,target}));
    assert(!parse("ScanTarget",{false,15u,12u,target}));
    assert(!parse("Unrecognised",{false}));
}

int check(sd_bus_message *message,void *data,sd_bus_error *) {
    auto &expected=*static_cast<Approval *>(data);
    const char *subject,*key,*sender,*action,*cancel;
    uint32_t flags;
    assert(sd_bus_message_read(message,"(sa{sv})sa{ss}us",&subject,1,&key,"s",&sender,&action,0,&flags,&cancel)>0);
    assert(std::string_view(subject)=="system-bus-name" && std::string_view(key)=="name");
    assert(sender==caller && flags==1);
    assert(std::string_view(action)==(expected.external?"com.iruixos.disklens.scan-external":"com.iruixos.disklens.scan"));
    return sd_bus_reply_method_return(message,"(bba{ss})",int(expected.approved),0,0);
}
const sd_bus_vtable authority[]={
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("CheckAuthorization","(sa{sv})sa{ss}us","(bba{ss})",check,SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_VTABLE_END
};
template<class Predicate> void waitFor(Predicate predicate) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate()) {
        assert(timer.elapsed()<10000);
        // Deliver picker replies even inside a nested Qt 6.8 dialog callback.
        QApplication::sendPostedEvents(nullptr,QEvent::MetaCall);
        QApplication::processEvents();
        usleep(2000);
    }
}

void checkInterruptedScan(uint32_t magic=0) {
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    if (magic) {
        assert(write(feed[1],&magic,sizeof(magic))==sizeof(magic));
    } else assert(write(feed[1],"bad",3)==3);
    close(feed[1]);
    Progress progress;
    progress.includeSnapshots=true;
    unsigned unknown=0;
    bool rejected=false;
    std::jthread reader([&]{
        try {admin::receive({feed[0],control[1]},false,progress,{},unknown);}
        catch (const std::runtime_error &error) {
            if (magic) assert(std::string_view(error.what()).starts_with("Update disklens-admin"));
            rejected=true;
        }
    });
    reader.join();
    assert(rejected);
    close(feed[0]);close(control[0]);close(control[1]);
}

Approval simulation;
bool installed=false;
bool legacyHelper=false;
unsigned authorizations=0,powerRequests=0;
std::jthread fixtureWorker;
std::binary_semaphore runFixture{0};

// Feed one update without a final report. A valid packet is published
// before EOF, while a corrupt packet must be rejected in its entirety.
void checkActivityPackets() {
    enum Case { Legacy, Detailed, ImpossibleVolume, BadCompleted, Oversized, EmbeddedNull };
    for (auto test:{Legacy,Detailed,ImpossibleVolume,BadCompleted,Oversized,EmbeddedNull}) {
        int feed[2],control[2];
        assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
        std::string packet;
        auto put=[&](auto field){ packet.append(reinterpret_cast<const char*>(&field),sizeof(field)); };
        put(uint32_t(0x444c5304));
        put(uint8_t(test==Legacy?1:5));
        put(uint32_t(test==Legacy?1:2));
        for (int i=0;i<10;++i) put(uint64_t(i)); // counts, usage and times
        if (test!=Legacy) {
            put(uint32_t(test==ImpossibleVolume?1:3));
            put(uint32_t(test==BadCompleted?3:1));
            put(uint8_t(0));put(uint64_t(1024));put(uint8_t(1));
            put(uint32_t(5));packet+="/home";
            put(uint32_t(test==Oversized?ScanActivity::maxName+1:3));
            packet.append(test==EmbeddedNull?"a\0b":"abc",3);
        }
        assert(write(feed[1],packet.data(),packet.size())==ssize_t(packet.size()));
        close(feed[1]);
        Progress p;
        unsigned unknown=0;
        try {
            admin::receive({feed[0],control[1]},false,p,{},unknown);
            assert(false && "Missing final report was accepted");
        } catch (const std::runtime_error &e) {
            const auto sample=p.activity();
            if (test==Legacy || test==Detailed) {
                assert(std::string_view(e.what()).find("before results arrived")!=std::string_view::npos);
                assert(sample.position==2 && sample.summary.counts.files==1 && sample.summary.counts.dirs==2);
                if (test==Legacy) assert(!sample.volumes && sample.mount.empty() && sample.folder.empty());
                else assert(sample.volumes==3 && sample.completed==1 && sample.mount=="/home" &&
                            sample.folder=="abc" && sample.helperPeak==1024);
            } else {
                assert(std::string_view(e.what()).starts_with("Invalid"));
                assert(!sample.position && !sample.volumes && sample.mount.empty() && sample.folder.empty());
            }
        }
        char hello[7];
        assert(read(control[0],hello,7)==7 && std::string_view(hello,7)=="GRRRRRR");
        close(feed[0]);close(control[0]);close(control[1]);
    }
}

// A tiny report with a retained movie, another hard link to it and,
// optionally, one unindexed document. Exercise all protocol 4 layouts.
void checkTypePackets() {
    enum Case { Legacy, LegacySmall, Typed, TypedSmall, Ranked, Dated, DatedSmall, Sized, SizedSmall,
                BadLength, Overflow, HiddenHistory,
                MissingFile, BytesWithoutFiles, TooManyLinks, BadCount, BadId, IsFile, IsRoot,
                DuplicateRank, WrongScope, ExcessBytes, ExcessSubtree, BadSizeId, BadSizeTotal, BadSizeScope,
                BadUnknown, SingleMountExtension };
    for (int test=Legacy;test<=SingleMountExtension;++test) {
        const bool typed=test>=Typed,ranked=test==Ranked || test==DatedSmall || test==SizedSmall || test>=BadCount;
        const bool sized=test==Sized || test==SizedSmall || test>=BadSizeId;
        const bool dated=test==Dated || test==DatedSmall || sized;
        const bool condensed=test==TypedSmall || test==LegacySmall || ranked;
        std::string packet;
        auto put=[&](auto field){packet.append(reinterpret_cast<const char*>(&field),sizeof(field));};
        auto text=[&](std::string_view s){put(uint32_t(s.size()));packet+=s;};
        auto totals=[&]{
            put(uint64_t(condensed?1024:512));put(uint64_t(condensed?3:2));put(uint64_t(1));put(uint64_t(0));
        };
        put(uint32_t(0x444c5304));
        put(uint8_t(test==SingleMountExtension?13:sized?(ranked?12:11):dated?(ranked?10:9):ranked?8:typed?(condensed?7:6):(condensed?3:2)));
        put(uint32_t(0));totals();
        for (int i=0;i<4;++i) put(uint64_t(0));
        put(uint64_t(test==TooManyLinks?3:1));
        for (int i=0;i<3;++i) put(uint64_t(0));
        put(uint8_t(0));put(uint8_t(0));put(uint8_t(0));put(uint32_t(0));
        put(uint32_t(1));put(uint64_t(1));text("/test");text("/dev/example");text("ext4");text("/");
        put(uint8_t(0));put(uint8_t(0));text("ext4");text("Test");text("");
        totals();put(uint8_t(1));put(uint8_t(0));put(uint32_t(none));
        for (int i=0;i<5;++i) put(uint64_t(0));
        if (condensed) {put(uint64_t(1));put(uint64_t(0));}
        if (typed) {
            put(uint8_t(test==BadLength?typeCount-1:typeCount));
            FileBreakdown data;
            data.add("a.mp4",512,test==HiddenHistory);
            if (condensed) data.add("c.pdf",512,false);
            auto &movie=data.scopes[0][unsigned(FileType::Video)];
            if (test==Overflow) movie.bytes=UINT64_MAX;
            if (test==MissingFile) movie={};
            if (test==BytesWithoutFiles) movie.files=0;
            for (auto &scope:data.scopes) for (auto t:scope) {put(t.bytes);put(t.files);}
        }
        put(uint32_t(0));put(uint32_t(0));put(uint32_t(4));put(uint32_t(22));
        auto row=[&](uint8_t flags,int64_t seconds,std::string_view name){
            put(flags);
            if (dated) put(seconds);
            if (sized && (!(flags&Directory) || (flags&Condensed))) put(uint64_t(flags&Directory?55:8192));
            text(name);
        };
        put(uint64_t(test==ExcessSubtree?512:0));put(none);put(uint32_t(0));row(Root|Directory,unknownModified,"/test");
        put(uint64_t(condensed && test!=ExcessSubtree?512:0));put(uint32_t(0));put(uint32_t(0));
        row(condensed?Directory|Condensed:Directory,0,".ab");
        put(uint64_t(512));put(uint32_t(1));put(uint32_t(0));row(0,-123,"a.mp4");
        put(uint64_t(512));put(uint32_t(1));put(uint32_t(0));row(Duplicate,unknownModified,"b.txt");
        if (ranked) {
            if (test==WrongScope) put(uint8_t(0));
            put(uint8_t(test==BadCount?maxRanks+1:test==DuplicateRank?2:1));
            put(uint32_t(test==BadId?4:test==IsFile?2:test==IsRoot?0:1));
            put(uint64_t(test==ExcessBytes?1025:1024));
            if (test==DuplicateRank) {put(uint32_t(1));put(uint64_t(0));}
            if (test!=WrongScope) put(uint8_t(0));
            if (sized) {
                if (test==BadSizeScope) put(uint8_t(0));
                put(uint8_t(1));put(uint32_t(test==BadSizeId?4:1));
                put(uint64_t(test==BadUnknown?unknownSize:test==BadSizeTotal?8248:8247));
                if (test!=BadSizeScope) put(uint8_t(0));
            }
        }
        int feed[2],control[2];
        assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
        assert(write(feed[1],packet.data(),packet.size())==ssize_t(packet.size()));
        close(feed[1]);
        Progress p;
        unsigned unknown=0;
        try {
            auto r=admin::receive({feed[0],control[1]},false,p,{},unknown);
            assert(test<=SizedSmall && r.fileTypes.indexedOnly==(test==LegacySmall));
            assert(r.legacySizes==!sized && r.canCompare()==sized);
            assert(r.items[2].apparent==(sized?8192:unknownSize));
            assert(r.items[1].apparent==(sized?(condensed?8247:8192):unknownSize));
            assert(r.perVolume[0].apparent==r.items[1].apparent);
            if (sized) assert(r.apparentLive.direct.at(0).bytes==r.items[1].apparent);
            assert(r.legacyDates==!dated && r.datedEntries==(dated?2u:0u));
            assert(!r.items[0].has(Hidden) && r.items[1].has(Hidden) && r.items[2].has(Hidden));
            assert(r.items[1].modified==(dated?0:unknownModified));
            assert(r.items[2].modified==(dated?-123:unknownModified));
            assert(r.items[3].modified==unknownModified);
            const auto &types=r.fileTypes.scopes[0];
            assert((types[unsigned(FileType::Video)]==TypeTotal{512,1}));
            assert(types[unsigned(FileType::Documents)].files==(typed && condensed?1:0));
            assert(r.indexedRanking(DirectoryMode::Direct)==(condensed && !ranked));
            assert(!r.indexedRanking(DirectoryMode::Independent));
            assert(r.live.direct.size()==1 && r.live.direct.front().id==1);
            assert(r.live.direct.front().bytes==(ranked?1024:512));
        } catch (const std::runtime_error &e) {
            assert(test>SizedSmall && std::string_view(e.what()).starts_with("Invalid"));
        }
        close(feed[0]);close(control[0]);close(control[1]);
    }
}

void checkRejectedTarget(ScanTarget target,std::string_view reason) {
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    Progress server,client;
    client.target=target;
    server.target=ScanTarget::decode(target.encode());
    std::jthread service([&] {
        assert(denyFileContents());
        admin::serve({control[0],feed[1]},fixture,false,server);
        close(control[0]);
        close(feed[1]);
    });
    unsigned unknown=0;
    try {
        admin::receive({feed[0],control[1]},false,client,{},unknown);
        assert(false && "Rejected scope returned a report");
    } catch (const TargetError &e) {
        assert(std::string_view(e.what()).find(reason)!=std::string_view::npos);
    }
    close(feed[0]);
    close(control[1]);
    service.join();
    assert(!server.snapshot().counts.files && !server.snapshot().counts.dirs);
}

void checkMissingBlocks() {
    Progress server,client;
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    fixtureMissingBlocks(true);
    std::jthread service([&] {
        admin::serve({control[0],feed[1]},fixture,true,server);
        close(control[0]);
        close(feed[1]);
    });
    unsigned unknown=0;
    auto report=admin::receive({feed[0],control[1]},true,client,{},unknown);
    close(feed[0]);
    close(control[1]);
    service.join();
    fixtureMissingBlocks(false);
    assert(!unknown && report.total.skipped==1 && report.perVolume[1].skipped==1);
    assert(report.perVolume[1].apparent==8 && report.perVolume[1].bytes==0);
    assert(std::ranges::count_if(report.items,[](auto &e){return e.missingBlocks();})==1);
    assert(std::ranges::none_of(report.live.files,[&](Id id){return report.items[id].missingBlocks();}));
}

void checkCondensedRanks(bool multiple=false) {
    auto inventory=fixture;
    inventory.volumes[0].path=QDir::currentPath().toStdString()+"/Ranked";
    fixtureSubvolumes("Ranked/Snapshot","Ranked/Live");
    Progress full,server,client;
    full.includeSnapshots=client.includeSnapshots=server.includeSnapshots=true;
    server.budget=8192;
    auto expected=scan(inventory,multiple,full,{});
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    std::jthread service([&] {
        admin::serve({control[0],feed[1]},inventory,multiple,server);
        close(control[0]);
        close(feed[1]);
    });
    unsigned unknown=0;
    auto actual=admin::receive({feed[0],control[1]},multiple,client,{},unknown);
    close(feed[0]);
    close(control[1]);
    service.join();
    assert(!unknown && !actual.stopped && actual.condensed() && !expected.condensed());
    assert(!actual.legacyDates && actual.datedEntries==actual.order.size());
    assert(actual.canCompare() && !actual.legacySizes && !actual.missingSizes);
    assert(actual.perVolume[0].apparent==expected.perVolume[0].apparent);
    assert(actual.collectedRankings && !actual.indexedRanking(DirectoryMode::Direct));
    assert(actual.total.bytes==expected.total.bytes);
    assert(!actual.fileTypes.indexedOnly && actual.fileTypes.scopes==expected.fileTypes.scopes);
    assert(actual.collectedByMount==multiple);
    if (multiple) {
        assert(actual.byMount.size()==2);
        for (Id i=0;i<2;++i) {
            const auto &want=expected.byMount[i];
            const auto &got=actual.byMount[i];
            assert(!got.fileTypes.indexedOnly && want.fileTypes.scopes==got.fileTypes.scopes);
            for (auto by:{SizeMetric::Allocated,SizeMetric::Apparent}) for (bool history:{false,true}) {
                const auto &a=want.ranking(history,by).direct,&b=got.ranking(history,by).direct;
                assert(a.size()==b.size());
                for (size_t n=0;n<a.size();++n) {
                    assert(expected.path(a[n].id)==actual.path(b[n].id));
                    assert(a[n].bytes==b[n].bytes && actual.items[b[n].id].volume==i);
                }
            }
        }
        fixtureSubvolumes("Internal/Protected/Snapshot","Internal/Protected");
        return;
    }
    assert(expected.fileTypes.scopes[0][unsigned(FileType::Unclassified)].files>0);
    assert(expected.fileTypes.scopes[1][unsigned(FileType::Unclassified)].files>0);
    for (bool snapshot:{false,true}) for (auto by:{SizeMetric::Allocated,SizeMetric::Apparent}) {
        const auto &want=expected.ranking(snapshot,by);
        const auto &got=actual.ranking(snapshot,by);
        assert(want.independent.size()==1 && got.independent.size()==1);
        assert(expected.path(want.independent.front())==actual.path(got.independent.front()));
        assert(want.direct.size()==maxRanks && got.direct.size()==maxRanks);
        for (size_t i=0;i<maxRanks;++i) {
            assert(expected.path(want.direct[i].id)==actual.path(got.direct[i].id));
            assert(want.direct[i].bytes==got.direct[i].bytes);
        }
        for (bool dir:{false,true}) {
            const auto &a=dir?want.dirs:want.files;
            const auto &b=dir?got.dirs:got.files;
            assert(a.size()==20 && b.size()==20);
            for (size_t i=0;i<20;++i) {
                assert(expected.path(a[i])==actual.path(b[i]));
                assert(expected.items[a[i]].bytes==actual.items[b[i]].bytes);
                assert(expected.items[a[i]].modified==actual.items[b[i]].modified);
                assert(expected.items[a[i]].apparent==actual.items[b[i]].apparent);
            }
        }
    }
    fixtureSubvolumes("Internal/Protected/Snapshot","Internal/Protected");
}

void checkCancellation(Progress::Stage at) {
    auto inventory=fixture;
    inventory.volumes[0].path=QDir::currentPath().toStdString()+"/Large";
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    Progress server,client;
    std::stop_source cancel;
    if (at==Progress::Compacting) server.budget=32768;
    server.onStage=[&](Progress::Stage stage) {
        if (stage==at) {
            server.setPaused(true);
            cancel.request_stop();
        }
    };
    client.onStage=[&](Progress::Stage stage) {
        if (stage==at) cancel.request_stop();
    };
    std::jthread service([&] {
        admin::serve({control[0],feed[1]},inventory,false,server);
        close(control[0]);
        close(feed[1]);
    });
    unsigned unknown=0;
    Report r;
    std::jthread reader([&] {
        r=admin::receive({feed[0],control[1]},false,client,cancel.get_token(),unknown);
        close(feed[0]);
        close(control[1]);
    });
    reader.join();
    service.join();
    assert(cancel.stop_requested() && r.stopped && !unknown);
    if (at==Progress::Walking) assert(!r.total.files);
    else {
        assert(r.totalsOnly() && r.order.empty() && r.children.empty());
        for (auto scope:{&r.live,&r.history}) assert(scope->direct.empty() && scope->independent.empty());
        assert(r.total.files && r.perVolume[0].hiddenFiles==r.total.files);
        assert(!r.fileTypes.indexedOnly && r.fileTypes.scopes[0][unsigned(FileType::Unclassified)].files==r.total.files);
        if (at!=Progress::Compacting) assert(r.total.files==9000);
    }
}

void preview(Window &w) {
    QApplication::processEvents();
    QBuffer png;
    assert(png.open(QIODevice::WriteOnly));
    assert(w.grab().save(&png,"PNG"));
    std::cout<<png.data().size()<<'\n';
    std::cout.write(png.data().constData(),png.data().size());
}

QDBusPendingCall simulate(const QDBusMessage &m) {
    if (m.member()=="Inhibit") {
        ++powerRequests;
        assert(!m.isInteractiveAuthorizationAllowed() && m.arguments().at(3)=="block");
        QDBusUnixFileDescriptor dummy(STDOUT_FILENO);
        return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{QVariant::fromValue(dummy)}));
    }
    if (m.member()=="ListActivatableNames") {
        assert(m.service()=="org.freedesktop.DBus" && !m.autoStartService());
        assert(!m.isInteractiveAuthorizationAllowed() && m.arguments().isEmpty());
        QStringList names{"com.iruixos.DiskLens10"};
        if (installed) names<<admin::service;
        return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{names}));
    }
    ++authorizations;
    assert(m.isInteractiveAuthorizationAllowed());
    assert(m.service()==admin::service && m.path()==admin::path && m.interface()==admin::service);
    auto request=decode(m);
    assert(request && request->pacing==simulation.pacing && request->external==simulation.external);
    assert(m.member().endsWith("Profile")==(simulation.pacing!=Pacing{}));
    if (legacyHelper && m.member()!="Scan")
        return QDBusPendingCall::fromError(QDBusError(QDBusError::UnknownMethod,"Older helper"));
    if (!installed)
        return QDBusPendingCall::fromError(QDBusError(QDBusError::ServiceUnknown,"Uninstalled"));
    assert(m.arguments().first().toBool()==simulation.external);
    if (!simulation.approved)
        return QDBusPendingCall::fromError(QDBusError(QDBusError::AccessDenied,"Cancelled"));
    int feed[2],control[2];
    assert(pipe2(feed,O_NONBLOCK|O_CLOEXEC)==0 && pipe2(control,O_NONBLOCK|O_CLOEXEC)==0);
    auto channel=admin::Channel{control[0],feed[1]};
    fixtureWorker=std::jthread([channel,external=request->external,pacing=request->pacing,target=request->target]{
        Progress progress;
        progress.target=target;
        progress.pacing=pacing;
        progress.onStage=[pacing](Progress::Stage stage){
            if (stage==Progress::Walking) assert(getpriority(PRIO_PROCESS,0)>=int(pacing.niceLevel));
        };
        if (external) progress.budget=65536;
        runFixture.acquire();
        ++discoveries;
        assert(denyFileContents());
        assert(open("canary",O_RDONLY)<0 && errno==EACCES);
        assert(open("canary",O_WRONLY)<0 && errno==EACCES);
        admin::serve(channel,fixture,external,progress);
        close(channel.input);close(channel.output);
    });
    QDBusUnixFileDescriptor input,output;
    input.giveFileDescriptor(feed[0]);
    output.giveFileDescriptor(control[1]);
    return QDBusPendingCall::fromCompletedCall(m.createReply(QVariantList{
        QVariant::fromValue(input),QVariant::fromValue(output)}));
}

void selectProfile(Window &w,ScanProfile choice) {
    auto before=authorizations;
    auto edit=w.findChild<QAction*>("scanProfile");
    assert(edit->isEnabled());
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("profileDialog");
        dialog->findChild<QTabBar*>("profileTabs")->setCurrentIndex(choice.mode);
        if (choice.mode==ScanProfile::Custom) {
            dialog->findChild<QSlider*>("profileNice")->setValue(choice.custom.niceLevel);
            dialog->findChild<QSlider*>("profileBreak")->setValue(choice.custom.breakMs);
        }
        dialog->findChild<QPushButton*>("applyProfile")->click();
    });
    edit->trigger();
    assert(edit->isEnabled() && authorizations==before);
}

void exercise(Window &w,Approval expected,const char *trigger="admin") {
    const int before=discoveries;
    std::jthread agent,helper;
    simulation=expected;
    if (!caller.empty()) {
        agent=std::jthread([&](std::stop_token stop){
            sd_bus *bus=nullptr;
            assert(sd_bus_open_system(&bus)>=0);
            assert(sd_bus_add_object_vtable(bus,nullptr,"/org/freedesktop/PolicyKit1/Authority",
                "org.freedesktop.PolicyKit1.Authority",authority,&expected)>=0);
            assert(sd_bus_request_name(bus,"org.freedesktop.PolicyKit1",0)>=0);
            while (!stop.stop_requested()) {
                assert(sd_bus_process(bus,nullptr)>=0);
                assert(sd_bus_wait(bus,10000)>=0);
            }
            sd_bus_flush_close_unref(bus);
        });
        auto ready=[](const char *name){return QDBusConnection::systemBus().interface()->isServiceRegistered(name).value();};
        waitFor([&]{return ready("org.freedesktop.PolicyKit1");});
        helper=std::jthread([&]{
            sd_bus *bus=nullptr;
            assert(sd_bus_open_system(&bus)>=0);
            int rc=admin::serveRequest(bus,[]{++discoveries;return fixture;});
            assert(rc==0);
            sd_bus_flush_close_unref(bus);
            if (expected.approved) {
                assert(open("canary",O_RDONLY)<0 && errno==EACCES);
                assert(open("canary",O_WRONLY)<0 && errno==EACCES);
            }
        });
        waitFor([&]{return ready(admin::service);});
    }
    auto *button=w.findChild<QPushButton*>("admin");
    assert(button->isVisible() && button->height()==w.findChild<QPushButton*>("details")->height());
    auto *normal=w.findChild<QPushButton*>("scan");
    auto *external=w.findChild<QCheckBox*>("external");
    auto *snapshots=w.findChild<QCheckBox*>("snapshots");
    assert(snapshots->isVisible());
    const auto priorRequests=authorizations,priorLocks=powerRequests;
    auto *status=w.findChild<QLabel*>("status");
    auto *items=w.findChild<QTreeView*>("items");
    auto *banner=w.findChild<QWidget*>("brandHeader");
    const auto initialBadge=banner->accessibleName();
    const auto previous=status->text();
    QTimer safety;
    QObject::connect(&safety,&QTimer::timeout,[]{
        if (auto dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            std::cerr<<dialog->text().toStdString()<<std::endl;dialog->accept();
        }
    });
    if (expected.approved) safety.start(10);
    const int rows=items->model()->rowCount();
    const bool initialAdmin=std::string_view(trigger)=="admin";
    const bool focused=std::string_view(trigger)=="focusFolder";
    if (focused) {
        QTimer::singleShot(0,&w,[]{
            auto menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            auto action=menu->findChild<QAction*>("focusFolder");
            assert(action && action->isEnabled());
            menu->setActiveAction(action);
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Return,{});
            QApplication::sendEvent(menu,&key);
        });
        w.findChild<QAbstractButton*>("directory1")->customContextMenuRequested({5,5});
    } else {
        if (initialAdmin && !button->isChecked()) button->click();
        if (!initialAdmin && std::string_view(trigger)!="scan")
            w.findChild<QAbstractButton*>(trigger)->click();
        assert(button->isChecked() && button->isEnabled() && normal->isEnabled());
        assert(discoveries==before && authorizations==priorRequests && powerRequests==priorLocks);
        assert(status->text()==previous && banner->accessibleName()==initialBadge);
        assert(items->model()->rowCount()==rows);
        normal->click();
    }
    if (caller.empty()) assert(authorizations==priorRequests+1 && powerRequests==priorLocks);
    assert(!w.findChild<QAction*>("scanProfile")->isEnabled());
    assert(!w.findChild<QAbstractButton*>("disklensVersion")->isEnabled());
    const bool history=snapshots->isChecked();
    assert(external->isChecked()==expected.external);
    assert(!snapshots->isEnabled());
    assert(!button->isEnabled() && !normal->isEnabled() && !external->isEnabled());
    assert(!w.findChild<QPushButton*>("home")->isEnabled());
    if (!expected.approved) {
        QTimer close;
        QObject::connect(&close,&QTimer::timeout,[]{
            if (auto dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                if (legacyHelper && simulation.pacing==Pacing{}) {
                    assert(dialog->text().contains("0.6.0alpha1") && dialog->text().contains("Selected targets"));
                } else if (legacyHelper) {
                    assert(dialog->text().contains("0.6.0alpha5") && dialog->text().contains("Balanced"));
                } else {
                    assert(dialog->text().contains(installed || !caller.empty()?"denied":"no longer available"));
                    assert(!dialog->text().contains("0.6.0alpha"));
                }
                dialog->accept();
            }
        });
        close.start(5);
        waitFor([&]{return button->isEnabled();});
        assert(status->text()==previous && discoveries==before && items->model()->rowCount()==rows);
        assert(banner->accessibleName()==initialBadge);
        assert(history==snapshots->isChecked() && expected.external==external->isChecked());
        assert(button->isChecked() && powerRequests==priorLocks);
        if (caller.empty()) assert(authorizations==priorRequests+1);
    } else {
        if (caller.empty()) {
            waitFor([&]{return normal->text()=="Stop";});
            waitFor([&]{
                for (auto label:w.findChildren<QLabel*>())
                    if (label->text().contains("shutdown locks held")) return true;
                return false;
            });
            assert(banner->accessibleName().contains("Admin scan"));
            assert(!w.findChild<QAction*>("scanProfile")->isEnabled());
            auto image=banner->grab().toImage();
            assert(image.pixelColor(1,image.height()-2)==colors.gold);
            auto *reveal=w.findChild<QPushButton*>("showScanFolder");
            auto *folder=w.findChild<QLabel*>("scanFolder");
            auto *rate=w.findChild<QLabel*>("scanRate");
            assert(!reveal->isChecked() && folder->text()=="Folder names hidden");
            if (!initialAdmin) assert(w.findChild<QWidget*>("scanDial")->isVisible());
            if (focused) {
                assert(status->text().endsWith("Selected folder"));
                for (auto *text:w.findChildren<QLabel*>()) {
                    if (!text->isVisible()) continue;
                    assert(!text->text().contains("Protected") && !text->toolTip().contains("Protected"));
                }
            }
            auto *pause=w.findChild<QPushButton*>("pause");
            pause->click();
            assert(pause->text()=="Resume" && banner->accessibleName().contains("Admin scan"));
            assert(!w.close() && w.isVisible());
            auto *guard=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            assert(guard && guard->objectName()=="scanCloseNotice");
            guard->reject();
            assert(pause->text()=="Resume" && normal->text()=="Stop");
            pause->click();
            const bool capture=!expected.external && (initialAdmin || (history && status->text().endsWith("Internal drives only")));
            if (capture || focused) slowFixture(true);
            runFixture.release();
            if (capture || focused) {
                waitFor([&]{return rate->text().endsWith("/s") && rate->text()!="0/s";});
                assert(w.findChild<QLabel*>("scanMount")->text()=="…/Internal");
                assert(w.findChild<QLabel*>("scanVolumes")->text()=="Volume 1 of 1  ·  0 finished");
                auto *peak=w.findChild<QLabel*>("helperPeak");
                assert(peak->isVisible() && peak->text().startsWith("Helper peak"));
                assert(peak->fontMetrics().horizontalAdvance(peak->text())<=peak->width());
                assert(folder->text()=="Folder names hidden" && reveal->isEnabled());
                if (capture) preview(w);
                reveal->click();
                waitFor([&]{return folder->text()=="…/Protected";});
                pause->click();
                assert(rate->text()=="—" && pause->text()=="Resume");
                reveal->click();
                assert(folder->text()=="Folder names hidden");
                reveal->click();
                assert(folder->text()=="…/Protected");
                slowFixture(false);
                pause->click();
            }
        }
        waitFor([&]{return button->isEnabled();});
        assert(w.findChild<QLabel*>("scanMount")->text().isEmpty());
        assert(w.findChild<QLabel*>("helperPeak")->text().isEmpty());
        assert(w.findChild<QLabel*>("scanFolder")->text().isEmpty());
        assert(!w.findChild<QPushButton*>("showScanFolder")->isChecked());
        assert(discoveries==before+1 && status->text().startsWith("Admin scan  ·  Scan complete"));
        assert(banner->accessibleName().contains("Admin results"));
        assert(w.findChild<QPushButton*>("home")->isEnabled());
        assert(w.findChild<QAction*>("scanProfile")->isEnabled());
        assert(button->text()=="Admin mode" && button->isChecked() && normal->text()=="Rescan");
        if (focused || !w.findChild<QLabel*>("scopeLabel")->isHidden()) {
            assert(items->model()->rowCount()==(history?3001:3000));
            assert(items->model()->index(0,0).data()==(history?"Snapshot":"Largest"));
            assert(w.findChild<QLabel*>("scopeLabel")->text().endsWith("/Internal/Protected"));
            const auto usage=w.findChild<QWidget*>("summary")->accessibleName();
            struct stat info{};
            assert(stat("Internal/Protected/Largest",&info)==0);
            assert(usage.startsWith("Space used "+amount(info.st_blocks*512ULL)+" Live files and folders"));
            assert(!usage.contains(" of ") && !usage.contains("fstatvfs"));
            return;
        }
        assert(w.findChild<QWidget*>("summary")->accessibleName().contains(expected.external?
            "160.0 MiB of 256.0 MiB":"80.0 MiB of 128.0 MiB"));
        const auto summary=w.findChild<QWidget*>("summary")->accessibleName();
        assert(summary.contains("Queried via fstatvfs() · ") && summary.count("Last at ")==2);
        if (caller.empty() && initialAdmin && !expected.external) preview(w);
        assert(items->model()->rowCount()==(expected.external?2:1));
        auto folder=items->model()->index(0,0);
        assert(folder.data()=="Protected");
        const int children=items->model()->rowCount(folder);
        if (caller.empty() && expected.external) {
            assert(status->text().contains("Condensed list") && children>=20 && children<3000);
            assert(items->model()->index(1,0).data()=="External.txt");
        } else assert(children==(history?3001:3000));
        auto child=items->model()->index(0,0,folder);
        assert(child.data()==(history?"Snapshot":"Largest") && child.parent()==folder);
        if (history) {
            assert(child.siblingAtColumn(ItemModel::Type).data()=="Snapshot");
            assert(folder.siblingAtColumn(ItemModel::Type).data()=="Live only");
            assert(w.findChild<QAbstractButton*>("file1")->accessibleName().contains("Largest"));
        }
        if (expected.external) {
            // An admin report, including a condensed one, must be filtered
            // locally. No further helper request, inventory or power lock.
            const auto calls=authorizations,locks=powerRequests;
            w.findChild<QPushButton*>("driveFilter")->click();
            auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            assert(d && d->objectName()=="driveFilterDialog");
            d->findChild<QPushButton*>("showOnlyDrive")->click();
            assert(items->model()->rowCount()==1 && items->model()->index(0,0).data()=="Protected");
            d->findChild<QPushButton*>("invertDrives")->click();
            assert(items->model()->rowCount()==1 && items->model()->index(0,0).data()=="External.txt");
            assert(!w.findChild<QTabBar*>("mapScope")->isTabEnabled(1));
            d->findChild<QPushButton*>("showAllDrives")->click();
            d->accept();
            assert(items->model()->rowCount()==2 && w.findChild<QWidget*>("summary")->accessibleName()==summary);
            assert(authorizations==calls && discoveries==before+1 && powerRequests==locks);
        }
    }
    assert(normal->isEnabled() && external->isEnabled());
}

// Never inspect the test host's real storage or active package.
HelperSetup currentSetup() {
    HelperSetup setup;
    setup.inspect=[] {return HelperSetup::Status{HelperSetup::Current,version};};
    return setup;
}

void checkLegacyScope() {
    auto old=currentSetup();
    auto mixed=fixture;
    mixed.volumes[0].external=mixed.volumes[0].multipleDevices=true;
    old.inspect=[] {return HelperSetup::Status{HelperSetup::Older,"0.10.0"};};
    old.allowsScope=[mixed](const ScanTarget &target,bool external) {
        assert(QThread::currentThread()!=qApp->thread());
        return !target.needsPoolAwareHelper(mixed,external);
    };
    Window window(nullptr,[mixed]{return mixed;},{},simulate,old);
    window.show();
    auto mode=window.findChild<QPushButton*>("admin");
    auto scan=window.findChild<QPushButton*>("scan");
    waitFor([&]{return mode->isVisible();});
    mode->click();
    bool explained=false;
    QTimer dismiss;
    QObject::connect(&dismiss,&QTimer::timeout,[&]{
        if (auto box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            explained=box->windowTitle()=="Admin helper update required";
            box->accept();
        }
    });
    dismiss.start(5);
    scan->click();
    assert(!mode->isEnabled());
    waitFor([&]{return explained && mode->isEnabled();});
    assert(scan->isEnabled() && mode->isChecked() && !authorizations && !discoveries && !powerRequests);
}

// Standard and privileged fixtures deliberately share no filenames. Returning
// to the original report must require neither a second scan nor a new search.
void checkModeReturn() {
    auto regular=fixture;
    regular.volumes.resize(1);
    auto &disk=regular.volumes.front();
    disk.path=QDir::currentPath().toStdString()+"/Regular";
    disk.fs="ext4";
    unsigned inventories=0;
    Window w(nullptr,[&]{++inventories;return regular;},{},simulate,currentSetup());
    w.show();
    auto mode=w.findChild<QPushButton*>("admin");
    auto home=w.findChild<QPushButton*>("home");
    auto back=w.findChild<QPushButton*>("backToResults");
    auto target=w.findChild<QPushButton*>("target");
    auto start=w.findChild<QPushButton*>("scan");
    auto details=w.findChild<QPushButton*>("details");
    auto tabs=w.findChild<QTabBar*>("tabs");
    auto search=w.findChild<QLineEdit*>("search");
    auto mount=w.findChild<QComboBox*>("volumes");
    auto items=w.findChild<QTreeView*>("items");
    auto model=static_cast<ItemModel*>(items->model());
    auto tree=w.findChild<QTreeView*>("tree");
    auto scope=w.findChild<QLabel*>("scopeLabel");
    auto readyScope=w.findChild<QLabel*>("readyScope");
    auto summary=w.findChild<QWidget*>("summary");
    waitFor([&]{return mode->isVisible();});
    auto pick=[&](bool folder) {
        QTimer::singleShot(0,&w,[&]{
            auto picker=w.findChild<QDialog*>("targetDialog");
            auto run=picker->findChild<QPushButton*>("startTarget");
            waitFor([&]{return run->isEnabled();});
            picker->findChild<QTabBar*>("targetTabs")->setCurrentIndex(folder?3:0);
            if (folder) picker->findChild<QLineEdit*>("targetPath")->setText(QString::fromStdString(disk.path+"/Library"));
            run->click();
        });
        target->click();
    };
    pick(true);
    waitFor([&]{return details->isEnabled();});
    auto changeRows=w.findChild<QTreeView*>("changeTable")->model();
    auto again=w.findChild<QPushButton*>("compareAgain");
    auto changeKind=w.findChild<QTabBar*>("changeKind");
    auto changeFilter=w.findChild<QTabBar*>("changeFilter");
    auto changeMetric=w.findChild<QComboBox*>("changeMetric");
    auto changePath=w.findChild<QLabel*>("changePath");
    tabs->setCurrentIndex(5);
    assert(again->isVisible() && !changeRows->rowCount());
    again->click();
    waitFor([&]{return details->isEnabled();});
    changeKind->setCurrentIndex(1);
    changeFilter->setCurrentIndex(3);
    changeMetric->setCurrentIndex(1);
    assert(changeRows->rowCount()==2 && changePath->accessibleName().contains("/Regular/Library/"));
    const auto regularPath=changePath->accessibleName();
    const auto original=summary->accessibleName();
    assert(scope->text().endsWith("/Regular/Library"));
    auto metric=w.findChild<QComboBox*>("rankMetric");
    metric->setCurrentIndex(1);
    tabs->setCurrentIndex(1);
    auto hierarchy=static_cast<TreeModel*>(tree->model());
    hierarchy->sortBy(TreeModel::Apparent);
    auto root=tree->model()->index(0,0);
    tree->expand(root);
    tree->setCurrentIndex(tree->model()->index(0,0,root));
    const auto selected=tree->currentIndex().data();
    assert(selected.isValid());
    tabs->setCurrentIndex(2);
    mount->setCurrentIndex(1);
    search->setText("Projects");
    waitFor([&]{return model->rowCount()==1 && model->index(0,0).data()=="Projects";});
    model->sortBy(ItemModel::Apparent);
    model->reverseSizeOrder();
    items->expand(model->index(0,0));
    items->setCurrentIndex(model->index(0,0,model->index(0,0)));
    assert(items->currentIndex().data()=="Notes.md");
    selectProfile(w,{ScanProfile::Performance,{}});
    for (bool fromHome:{false,true}) {
        auto before=authorizations;
        const auto locks=powerRequests;
        auto reads=inventories;
        if (fromHome) home->click();
        mode->click();
        assert(mode->isChecked() && mode->isEnabled() && home->isVisible()!=fromHome);
        assert(items->currentIndex().data()=="Notes.md" && before==authorizations && reads==inventories);
        if (fromHome) {
            simulation={false,false,{15,3}};
            QTimer dismiss;
            QObject::connect(&dismiss,&QTimer::timeout,[]{
                if (auto box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    assert(box->text().contains("denied"));
                    assert(!box->text().contains("0.6.0alpha"));
                    box->accept();
                }
            });
            dismiss.start(5);
            pick(false);
            assert(!back->isEnabled());
            waitFor([&]{return back->isEnabled();});
            dismiss.stop();
            assert(readyScope->isVisible() && readyScope->text().endsWith("/Regular/Library"));
            assert(mode->isChecked() && back->isVisible() && !details->isEnabled());
            assert(authorizations==before+1 && locks==powerRequests && inventories==reads+1);
            assert(items->currentIndex().data()=="Notes.md" && search->text()=="Projects");
            ++before;
            ++reads;
        }
        simulation={true,false,{15,3}};
        pick(false);
        assert(!home->isEnabled() && !back->isEnabled() && authorizations==before+1);
        waitFor([&]{return start->text()=="Stop";});
        runFixture.release();
        waitFor([&]{return details->isEnabled();});
        if (fixtureWorker.joinable()) fixtureWorker.join();
        assert(model->index(0,0).data()=="Protected" && search->text().isEmpty());
        // A first approved scan must never compare against standard data.
        tabs->setCurrentIndex(5);
        assert(again->isVisible() && !changeRows->rowCount() && changePath->accessibleName().isEmpty());
        again->click();
        assert(authorizations==before+2 && !mode->isEnabled());
        waitFor([&]{return start->text()=="Stop";});
        runFixture.release();
        waitFor([&]{return details->isEnabled();});
        if (fixtureWorker.joinable()) fixtureWorker.join();
        assert(!again->isVisible() && changeMetric->currentIndex()==0);
        changeKind->setCurrentIndex(1);
        changeFilter->setCurrentIndex(3);
        assert(changeRows->rowCount()>=3000 && changePath->accessibleName().contains("Protected"));
        assert(changePath->toolTip().contains("Protected"));
        assert(metric->currentIndex()==0 && model->sortMetric()==SizeMetric::Allocated);
        assert(hierarchy->sortMetric()==SizeMetric::Allocated);
        assert(!model->isAscending() && mount->currentIndex()==0);
        tabs->setCurrentIndex(2);
        search->setText("Protected");
        search->insert(" temporary");
        if (fromHome) home->click();
        mode->click();
        assert(!mode->isChecked() && home->isVisible()!=fromHome);
        if (fromHome) {
            assert(back->isVisible() && back->text()=="Back to results");
            assert(readyScope->text().endsWith("/Regular/Library"));
            back->click();
        }
        QApplication::processEvents();
        assert(tabs->currentIndex()==2 && tabs->isVisible() && details->isEnabled());
        assert(scope->text().endsWith("/Regular/Library") && original==summary->accessibleName());
        assert(search->text()=="Projects" && !search->isUndoAvailable() && mount->currentIndex()==1);
        assert(model->isAscending() && model->rowCount()==1 && items->isExpanded(model->index(0,0)));
        assert(metric->currentIndex()==1 && model->sortMetric()==SizeMetric::Apparent);
        assert(hierarchy->sortMetric()==SizeMetric::Apparent);
        assert(items->currentIndex().data()=="Notes.md" && tree->currentIndex().data()==selected);
        assert(tree->isExpanded(tree->model()->index(0,0)));
        assert(locks+4==powerRequests && before+2==authorizations && reads+1==inventories);
        assert(changeMetric->currentIndex()==1 && changeRows->rowCount()==2 && changeFilter->currentIndex()==3);
        assert(changePath->accessibleName()==regularPath && !changePath->toolTip().contains("Protected"));
        assert(w.findChild<QPushButton*>("profile")->text()=="Performance");
        QTimer::singleShot(0,&w,[]{
            auto box=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto info=box->findChild<QPlainTextEdit*>()->toPlainText();
            assert(info.contains("Standard scan") && info.contains("Balanced") && !info.contains("Protected"));
            box->accept();
        });
        details->click();
    }
}

}

int main(int argc,char **argv) {
    assert(getuid()!=0 && lens::restrictFilesystem());
    checkInterruptedScan();
    checkInterruptedScan(0x444c5301);
    checkInterruptedScan(0x444c5302);
    checkInterruptedScan(0x444c5303);
    checkActivityPackets();
    checkTypePackets();
    auto cwd=QDir::currentPath().toStdString();
    bool withBus=argc==2 && std::string_view(argv[1])=="--bus";
    if (withBus) assert(qgetenv("DBUS_SYSTEM_BUS_ADDRESS").startsWith(QByteArray::fromStdString("unix:path="+cwd+"/testbus,")));
    struct statx st{};
    assert(statx(AT_FDCWD,"Internal",0,STATX_MNT_ID,&st)==0);
    fixtureSubvolumes("Internal/Protected/Snapshot","Internal/Protected");
    fixture.volumes={{st.stx_mnt_id,cwd+"/Internal","/dev/test","btrfs","/",false,false},
                     {st.stx_mnt_id,cwd+"/External","/dev/test2","ext4","/",true,false}};
    QApplication app(argc,argv);
    configureApp();
    if (withBus) {
        caller=QDBusConnection::systemBus().baseService().toStdString();
        assert(!caller.empty());
    } else {
        checkRequests();
        checkMissingBlocks();
        checkCondensedRanks();
        checkCondensedRanks(true);
        checkRejectedTarget({{MountRef(fixture.volumes[1])},{}},"external drive");
        auto stale=ScanTarget::forFolder(fixture,cwd+"/Internal/Protected",false);
        ++stale.mounts.front().id;
        checkRejectedTarget(stale,"mount has changed");
        for (auto phase:{Progress::Walking,Progress::Compacting,Progress::Transferring,Progress::Ranking})
            checkCancellation(phase);
    }
    auto denied=fixture;
    ++denied.volumes[0].id;
    std::atomic<int> standardScans=0;
    Window w(nullptr,[&]{++standardScans;return denied;},{},withBus?SystemCall{}:SystemCall(simulate),currentSetup());
    auto *button=w.findChild<QPushButton*>("admin");
    assert(button->isHidden());
    w.resize(1120,820);
    w.show();
    auto *status=w.findChild<QLabel*>("status");
    auto *rescan=w.findChild<QPushButton*>("scan");
    assert(rescan->text()=="Start scan" && !button->isChecked() && standardScans==0);
    if (!withBus) {
        QApplication::processEvents();
        assert(button->isHidden() && discoveries==0);
        button->click();
        assert(!button->isChecked() && !authorizations && !standardScans);
        installed=true;
        checkLegacyScope();
        // Helper discovery and mode switches on the start screen must be passive.
        unsigned inventories=0;
        auto setup=currentSetup();
        Window idle(nullptr,[&]{++inventories;return fixture;},{},simulate,setup);
        idle.resize(840,680);
        idle.show();
        auto mode=idle.findChild<QPushButton*>("admin");
        auto home=idle.findChild<QPushButton*>("home");
        auto back=idle.findChild<QPushButton*>("backToResults");
        auto tabs=idle.findChild<QTabBar*>("tabs");
        auto start=idle.findChild<QPushButton*>("scan");
        auto details=idle.findChild<QPushButton*>("details");
        auto banner=idle.findChild<QWidget*>("brandHeader");
        auto snapshots=idle.findChild<QCheckBox*>("snapshots");
        waitFor([&]{return mode->isVisible();});
        mode->click();
        assert(mode->isChecked() && banner->accessibleName().contains("Admin selected"));
        assert(!details->isEnabled() && !idle.findChild<QTabBar*>("tabs")->isEnabled());
        assert(!home->isVisible() && !back->isVisible());
        preview(idle);
        snapshots->click();
        mode->click();
        assert(!mode->isChecked() && banner->accessibleName()=="iruixos DiskLens");
        mode->click();
        assert(!inventories && !standardScans && !authorizations && !powerRequests && !discoveries);
        simulation={false,false};
        QTimer dismiss;
        QObject::connect(&dismiss,&QTimer::timeout,[]{
            if (auto box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        dismiss.start(5);
        start->click();
        assert(authorizations==1 && !mode->isEnabled() && !snapshots->isEnabled());
        waitFor([&]{return mode->isEnabled();});
        assert(!details->isEnabled() && mode->isChecked() && snapshots->isChecked());
        assert(start->isVisible() && start->text()=="Start scan" && !powerRequests && !standardScans);
        assert(!inventories && !discoveries);
        dismiss.stop();

        // The very first completed scan can be a protected target with
        // snapshots enabled. Browsing still only loads the normal inventory.
        simulation={true,false};
        QTimer::singleShot(0,&idle,[&]{
            auto picker=idle.findChild<QDialog*>("targetDialog");
            auto run=picker->findChild<QPushButton*>("startTarget");
            waitFor([&]{return run->isEnabled();});
            assert(inventories==1 && authorizations==1 && !powerRequests && !discoveries);
            assert(run->text()=="Scan as admin");
            picker->findChild<QTabBar*>("targetTabs")->setCurrentIndex(3);
            picker->findChild<QLineEdit*>("targetPath")->setText(QString::fromStdString(cwd+"/Internal/Protected"));
            run->click();
        });
        idle.findChild<QPushButton*>("target")->click();
        assert(authorizations==2 && !mode->isEnabled());
        waitFor([&]{return start->text()=="Stop";});
        runFixture.release();
        waitFor([&]{return details->isEnabled();});
        assert(inventories==1 && discoveries==1 && powerRequests==2 && mode->isChecked());
        assert(idle.findChild<QLabel*>("scopeLabel")->text().endsWith("/Internal/Protected"));
        auto rankScope=idle.findChild<QTabBar*>("rankScope");
        auto ranking=idle.findChild<QComboBox*>("directoryMode");
        auto measure=idle.findChild<QComboBox*>("rankMetric");
        assert(measure->isEnabled() && !measure->currentIndex());
        measure->setCurrentIndex(1);
        auto firstFolder=idle.findChild<QAbstractButton*>("directory1");
        assert(rankScope->isVisible() && snapshots->isChecked() && ranking->isEnabled());
        rankScope->setCurrentIndex(1);
        ranking->setCurrentIndex(2);
        assert(firstFolder->accessibleName().contains("Snapshot") && firstFolder->toolTip().contains("Protected"));
        assert(firstFolder->accessibleDescription().contains("Direct files"));
        assert(firstFolder->accessibleName().contains("apparent"));
        assert(banner->accessibleName().contains("Admin results"));
        // Recolour a protected report without losing the badge or causing
        // another authorization, traversal, lock or selection change.
        const auto name=firstFolder->accessibleName();
        QTimer::singleShot(0,&idle,[&]{
            auto d=idle.findChild<QDialog*>("settingsDialog");
            auto themes=d->findChild<QButtonGroup*>("themePicker");
            for (int i=1;i<int(Theme::Count);++i) {
                themes->button(i)->click();
                auto image=banner->grab().toImage();
                const auto stripe=Theme(i)==Theme::Skyline?QColor("#f5b52f"):colors.gold;
                assert(theme::current()==Theme(i) && image.pixelColor(1,image.height()-2)==stripe);
                assert(banner->accessibleName().contains("Admin results") && mode->isChecked());
                assert(firstFolder->accessibleName()==name);
            }
            d->reject();
        });
        idle.findChild<QPushButton*>("settings")->click();
        assert(theme::current()==Theme::Dark && firstFolder->accessibleName()==name);
        assert(inventories==1 && discoveries==1 && powerRequests==2 && authorizations==2);
        auto summary=idle.findChild<QWidget*>("summary");
        tabs->setCurrentIndex(3);
        auto map=idle.findChild<QListView*>("mapList");
        auto trail=idle.findChild<QLabel*>("mapBreadcrumbs");
        auto card=idle.findChild<QAbstractButton*>("driveCard0");
        assert(map->isVisible() && map->model()->rowCount()>0 && trail->accessibleName().contains("Protected"));
        auto mapScope=idle.findChild<QTabBar*>("mapScope");
        assert(mapScope->isTabEnabled(1));
        mapScope->setCurrentIndex(1);
        assert(map->model()->rowCount()>0);
        mapScope->setCurrentIndex(0);
        assert(trail->accessibleName().contains("Protected"));
        tabs->setCurrentIndex(4);
        auto typeScope=idle.findChild<QTabBar*>("typeScope");
        auto typeTable=idle.findChild<QTreeWidget*>("typeTable");
        auto typeButton=idle.findChild<QPushButton*>("showTypeFiles");
        auto kinds=idle.findChild<QComboBox*>("kind");
        assert(typeScope->isTabEnabled(1) && typeTable->topLevelItemCount()==1);
        typeScope->setCurrentIndex(1);
        assert(typeTable->currentItem()->text(1)=="1" && typeButton->isEnabled());
        typeButton->click();
        assert(kinds->currentText()=="Unclassified · Snapshots" && tabs->currentIndex()==2);
        auto filterSummary=idle.findChild<QLabel*>("filterSummary");
        QTimer::singleShot(0,&idle,[&]{
            auto box=idle.findChild<QDialog*>("filterDialog");
            assert(box && box->findChild<QComboBox*>("modified")->isEnabled());
            auto sizes=box->findChild<QComboBox*>("filterMetric");
            assert(sizes->isEnabled());
            sizes->setCurrentIndex(1);
            box->findChild<QLineEdit*>("lowerSize")->setText("3.25");
            auto source=box->findChild<QComboBox*>("itemSource");
            assert(!source->isEnabled() && source->currentIndex()==AdvancedFilters::Snapshots);
            box->findChild<QLineEdit*>("extensions")->setText("protected-extension");
            box->findChild<QPushButton*>("applyFilters")->click();
        });
        idle.findChild<QPushButton*>("filters")->click();
        assert(filterSummary->isVisible() && filterSummary->toolTip().contains("protected-extension"));
        assert(filterSummary->toolTip().contains("Apparent > 3.25 GiB"));
        assert(authorizations==2 && powerRequests==2 && discoveries==1);
        tabs->setCurrentIndex(0);
        card->click();
        assert(idle.findChild<QTreeWidget*>("driveMounts")->topLevelItemCount()>0);
        const auto original=summary->accessibleName();
        auto readyScope=idle.findChild<QLabel*>("readyScope");
        auto scope=idle.findChild<QLabel*>("scopeLabel");
        assert(home->isVisible() && home->isEnabled() && !back->isVisible());
        tabs->setCurrentIndex(1);
        home->click();
        assert(readyScope->isVisible() && readyScope->text().endsWith("/Internal/Protected"));
        assert(!tabs->isVisible() && !home->isVisible() && back->isVisible());
        assert(mode->isChecked() && banner->accessibleName().contains("Admin selected"));
        assert(!details->isEnabled() && start->text()=="Start scan");
        assert(!idle.findChild<QCheckBox*>("external")->isVisible());
        back->click();
        assert(tabs->currentIndex()==1 && original==summary->accessibleName());
        assert(scope->isVisible() && scope->text().endsWith("/Internal/Protected"));
        assert(banner->accessibleName().contains("Admin results") && mode->isChecked());
        assert(home->isVisible() && !back->isVisible() && !readyScope->isVisible());
        auto search=idle.findChild<QLineEdit*>("search");
        search->setText("Largest");
        search->insert(" protected name");
        mode->click();
        assert(start->text()=="Start scan" && inventories==1 && authorizations==2 && powerRequests==2);
        assert(!details->isEnabled() && snapshots->isChecked());
        assert(tabs->isVisible() && tabs->currentIndex()==1 && tabs->isEnabled() && home->isVisible());
        assert(idle.findChild<QTreeView*>("tree")->isVisible() && !readyScope->isVisible());
        assert(summary->isVisible() && summary->accessibleName().isEmpty());
        assert(search->text().isEmpty() && !search->isUndoAvailable());
        assert(!filterSummary->isVisible() && filterSummary->text().isEmpty() && filterSummary->toolTip().isEmpty());
        assert(!idle.findChild<QDialog*>("filterDialog"));
        assert(readyScope->toolTip().isEmpty() && !scope->text().contains("Protected") && scope->toolTip().isEmpty());
        assert(!map->model()->rowCount() && trail->text().isEmpty() && trail->accessibleName().isEmpty());
        assert(idle.findChild<QLabel*>("mapPath")->toolTip().isEmpty());
        assert(idle.findChild<QWidget*>("mapCanvas")->accessibleDescription().isEmpty());
        assert(!mapScope->isTabEnabled(1) && !mapScope->currentIndex());
        assert(!typeScope->isTabEnabled(1) && !typeScope->currentIndex());
        assert(!typeTable->topLevelItemCount() && !typeButton->isEnabled() && kinds->count()==3);
        assert(idle.findChild<QLabel*>("typeTotal")->text().isEmpty());
        assert(idle.findChild<QLabel*>("typeDetails")->text().isEmpty());
        assert(idle.findChild<QWidget*>("typeRing")->accessibleName().isEmpty());
        assert(idle.findChild<QTreeWidget*>("driveMounts")->topLevelItemCount()==0);
        assert(card->accessibleName().isEmpty() && card->toolTip().isEmpty());
        assert(idle.findChild<QTreeView*>("items")->model()->rowCount()==0);
        assert(idle.findChild<QTreeView*>("tree")->model()->rowCount()==0);
        assert(!rankScope->isVisible() && !ranking->currentIndex() && !ranking->isEnabled());
        assert(!measure->isEnabled() && measure->currentIndex()==0 && measure->toolTip().isEmpty());
        assert(measure->accessibleDescription().isEmpty());
        assert(ranking->accessibleDescription().isEmpty() && firstFolder->accessibleDescription().isEmpty());
        assert(firstFolder->toolTip().isEmpty());
        tabs->setCurrentIndex(0);
        assert(snapshots->isVisible() && !mode->isChecked());
        assert(idle.findChild<QAbstractButton*>("directory1")->accessibleName().isEmpty());
        assert(idle.findChild<QAbstractButton*>("file1")->toolTip().isEmpty());
        mode->click();
        assert(tabs->isVisible() && start->text()=="Start scan" && mode->isChecked());
        mode->click();
        assert(tabs->isVisible() && !mode->isChecked() && banner->accessibleName()=="iruixos DiskLens");
        preview(idle);
        home->click();
        assert(!tabs->isVisible() && !home->isVisible() && !back->isVisible());
        assert(readyScope->isVisible() && !readyScope->text().contains("Protected"));
        assert(!mode->isChecked() && snapshots->isVisible() && snapshots->isChecked());
        assert(inventories==1 && authorizations==2 && powerRequests==2);
        start->click();
        waitFor([&]{return details->isEnabled();});
        assert(inventories==2 && authorizations==2 && powerRequests==4);
        assert(!mode->isChecked() && tabs->isVisible() && home->isVisible());
        assert(!scope->isVisible() && !summary->accessibleName().isEmpty());
        assert(idle.findChild<QAbstractButton*>("file2")->isEnabled());
        assert(idle.close());
    }
    rescan->click();
    waitFor([&]{return button->isEnabled() && button->isVisible();});
    assert(discoveries==(withBus?0:1) && standardScans==1);
    assert(status->text().startsWith("Partial results"));
    auto initialStatus=status->text();
    auto initialSummary=w.findChild<QWidget*>("summary")->accessibleName();
    int initialTreeRows=w.findChild<QTreeView*>("tree")->model()->rowCount();
    button->click();
    assert(button->isChecked() && status->text().startsWith("Partial results"));
    button->click();
    assert(!button->isChecked() && standardScans==1 && rescan->text()=="Rescan");
    exercise(w,{false,false});
    exercise(w,{true,false});
    const int standardBefore=standardScans;
    w.findChild<QAction*>("circular")->trigger();
    selectProfile(w,{ScanProfile::Eco,{}});
    if (!withBus) {
        legacyHelper=true;
        exercise(w,{false,false,{19,24}},"scan");
        legacyHelper=false;
    }
    exercise(w,{false,false,{19,24}},"snapshots");
    exercise(w,{true,false,{19,24}},"scan");
    w.findChild<QAction*>("pyramid")->trigger();
    selectProfile(w,{ScanProfile::Custom,{18,7}});
    exercise(w,{false,true,{18,7}},"external");
    w.findChild<QAction*>("disk-stack")->trigger();
    exercise(w,{true,true,{18,7}},"scan");
    exercise(w,{true,true,{18,7}},"scan");
    exercise(w,{true,true,{18,7}},"snapshots");
    selectProfile(w,{});
    exercise(w,{true,false},"external");
    if (!withBus) {
        legacyHelper=true;
        exercise(w,{false,false},"focusFolder");
        legacyHelper=false;
    }
    selectProfile(w,{ScanProfile::Performance,{}});
    if (!withBus) {
        legacyHelper=true;
        exercise(w,{false,false,{15,3}},"focusFolder");
        legacyHelper=false;
    }
    exercise(w,{false,false,{15,3}},"focusFolder");
    exercise(w,{true,false,{15,3}},"focusFolder");
    exercise(w,{true,false,{15,3}},"snapshots");
    selectProfile(w,{});
    exercise(w,{true,false},"snapshots");
    assert(standardScans==standardBefore);
    auto search=w.findChild<QLineEdit*>("search");
    search->setText("Protected");
    search->insert(" / search");
    const auto priorRequests=authorizations,priorLocks=powerRequests;
    button->click();
    QApplication::processEvents();
    assert(!button->isChecked() && !QApplication::activeModalWidget() && rescan->text()=="Rescan");
    assert(w.findChild<QPushButton*>("home")->isVisible() && w.findChild<QTabBar*>("tabs")->isVisible());
    assert(status->text()==initialStatus && w.findChild<QWidget*>("summary")->accessibleName()==initialSummary);
    assert(w.findChild<QWidget*>("brandHeader")->accessibleName()=="iruixos DiskLens");
    assert(w.findChild<QPushButton*>("details")->isEnabled() && search->text().isEmpty() && !search->isUndoAvailable());
    assert(w.findChild<QTreeView*>("items")->model()->rowCount()==0);
    assert(initialTreeRows>0 && w.findChild<QTreeView*>("tree")->model()->rowCount()==initialTreeRows);
    assert(w.findChild<QLabel*>("scopeLabel")->text().isEmpty());
    assert(w.findChild<QAbstractButton*>("directory1")->accessibleName().isEmpty());
    assert(standardScans==standardBefore && authorizations==priorRequests && powerRequests==priorLocks);
    QTimer::singleShot(0,&w,[&]{
        auto dialog=w.findChild<QDialog*>("targetDialog");
        auto run=dialog->findChild<QPushButton*>("startTarget");
        waitFor([&]{return run->isEnabled();});
        assert(!dialog->findChild<QTreeView*>("targetBrowser"));
        assert(dialog->findChild<QLineEdit*>("targetPath")->text().isEmpty());
        assert(dialog->findChild<QTabBar*>("targetTabs")->currentIndex()==0);
        run->click();
    });
    w.findChild<QPushButton*>("target")->click();
    waitFor([&]{return button->isEnabled();});
    assert(status->text().startsWith("Partial results") && standardScans==standardBefore+2);
    assert(search->text().isEmpty());
    assert(!button->isChecked());
    w.findChild<QCheckBox*>("external")->click();
    w.findChild<QCheckBox*>("snapshots")->click();
    assert(standardScans==standardBefore+2 && button->isEnabled());
    rescan->click();
    waitFor([&]{return button->isEnabled();});
    assert(standardScans==standardBefore+3);
    exercise(w,{true,true});
    if (fixtureWorker.joinable()) fixtureWorker.join();
    if (!withBus) {
        checkModeReturn();
        installed=false;
        const int before=standardScans;
        const int authorized=discoveries;
        exercise(w,{false,true},"snapshots");
        assert(standardScans==before && button->isVisible() && button->isChecked());
        button->click();
        waitFor([&]{return button->isEnabled() && button->isHidden();});
        assert(discoveries==authorized && standardScans==before && status->text().startsWith("Partial results"));
        assert(rescan->text()=="Rescan" && w.findChild<QPushButton*>("home")->isVisible());
    }
    std::cerr<<"Read-only helper and admin UI checks passed.\n";
}
