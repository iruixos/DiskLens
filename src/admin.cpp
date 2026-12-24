#include "admin.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <future>
#include <poll.h>
#include <stdexcept>
#include <csignal>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#include <thread>

namespace lens::admin {
namespace {
// Local, same-machine protocol. Encode fields separately, never copy C++
// object representations (pointers, padding, string internals) across the bus.
constexpr uint32_t beforeTimings=0x444c5302, beforeSnapshots=0x444c5303, magic=0x444c5304;
constexpr uint8_t update=1, finished=2, condensedReport=3, targetFailed=4, activityUpdate=5;
constexpr uint8_t typedReport=6, typedCondensed=7, rankedCondensed=8;
constexpr uint8_t datedReport=9, datedCondensed=10;
constexpr uint8_t sizedReport=11, sizedCondensed=12, mountCondensed=13;
// Each additional initial resume opts into the next backward-compatible
// extension. No new commands or D-Bus methods are required.
constexpr unsigned activityLevel=1, typeLevel=2, rankingLevel=3, dateLevel=4, sizeLevel=5, mountLevel=6;

void check(bool valid) {
    if (!valid) throw std::runtime_error("Invalid or incompatible administrator scan data.");
}
// Both ends write from dedicated threads. A disconnected reader must
// interrupt the scan without terminating the process.
void blockBrokenPipe() {
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask,SIGPIPE);
    check(pthread_sigmask(SIG_BLOCK,&mask,nullptr)==0);
}
struct PeerClosed : std::runtime_error {
    PeerClosed():std::runtime_error("The administrator scan connection closed.") {}
};
void sendBytes(int fd,const void *bytes,size_t count) {
    auto p=static_cast<const char *>(bytes);
    while (count) {
        auto n=write(fd,p,count);
        if (n<0 && errno==EINTR) continue;
        if (n<0 && errno==EAGAIN) {
            pollfd writable{fd,POLLOUT,0};
            if (poll(&writable,1,10000)>0) continue;
        }
        if (n<0 && errno==EPIPE) throw PeerClosed{};
        if (n<=0) throw std::runtime_error("The administrator scan connection closed.");
        p+=n;
        count-=n;
    }
}

class Writer {
    int fd;
    std::array<char,65536> buffer;
    size_t used=0;
public:
    explicit Writer(int output):fd(output){}
    void flush() {sendBytes(fd,buffer.data(),used);used=0;}
    void bytes(const void *src,size_t n) {
        if (n>buffer.size()-used) flush();
        if (n>buffer.size()) {sendBytes(fd,src,n);return;}
        std::memcpy(buffer.data()+used,src,n);
        used+=n;
    }
    void u8(uint8_t n) {bytes(&n,sizeof(n));}
    void u32(uint32_t n) {bytes(&n,sizeof(n));}
    void u64(uint64_t n) {bytes(&n,sizeof(n));}
    void text(std::string_view s) {u32(s.size());bytes(s.data(),s.size());}
    void totals(const Totals &t) {u64(t.bytes);u64(t.files);u64(t.dirs);u64(t.skipped);}
    void timings(const Timings &t) {u64(t.query);u64(t.dirs);u64(t.files);u64(t.skipped);}
    void volume(const Volume &v) {
        u64(v.id);text(v.path);text(v.source);text(v.fs);text(v.root);
        u8(v.external);u8(v.preservesAtime);text(v.format);text(v.drive);text(v.label);
    }
    void report(const Report &r,unsigned unknown,unsigned level) {
        const bool condensed=r.condensed();
        const bool sendTypes=level>=typeLevel;
        const bool sendRanks=condensed && level>=rankingLevel;
        const bool sendDates=level>=dateLevel;
        const bool sendSizes=level>=sizeLevel;
        // A complete index already contains every file. Only send the
        // extra per-mount information when compaction dropped entries.
        const bool sendMounts=level>=mountLevel && condensed && r.collectedByMount;
        if (sendMounts) u8(mountCondensed);
        else if (sendSizes) u8(condensed?sizedCondensed:sizedReport);
        else if (sendDates) u8(condensed?datedCondensed:datedReport);
        else if (sendRanks) u8(rankedCondensed);
        else if (sendTypes) u8(condensed?typedCondensed:typedReport);
        else u8(condensed?condensedReport:finished);
        u32(unknown);totals(r.total);
        timings(r.times);
        u64(r.links);u64(r.special);u64(r.aliases);u64(r.atimeSkips);
        u8(r.stopped);u8(r.includeSnapshots);u8(r.snapshotInfoUnavailable);u32(r.lastMount);
        u32(r.volumes.size());
        for (size_t i=0;i<r.volumes.size();++i) {
            volume(r.volumes[i]);
            const auto &info=r.perVolume[i];
            totals(info);u8(info.visited);u8(info.alias);
            u32(info.filesystem);u64(info.used);u64(info.capacity);u64(info.snapshotsExcluded);
            u64(info.snapshotsIncluded);u64(info.snapshotBytes);
            if (condensed) {u64(info.hiddenFiles);u64(info.hiddenDirs);}
        }
        if (sendTypes) {
            u8(typeCount);
            for (const auto &scope:r.fileTypes.scopes)
                for (const auto &t:scope) {u64(t.bytes);u64(t.files);}
        }
        u32(r.excluded.size());
        for (const auto &e:r.excluded) {volume(e.mount);text(e.reason);}
        u32(r.issues.size());
        for (const auto &s:r.issues) text(s);
        u32(r.items.size());
        u32(r.names.size());
        for (Id id=0;id<r.items.size();++id) {
            const auto &e=r.items[id];
            // Hidden is derived from the path by both peers. Preserve the original flag byte.
            u64(e.bytes);u32(e.parent);u32(e.volume);u8(e.flags&0xff);
            if (sendDates) u64(e.modified);
            // Full directories start at zero. Only a condensed directory
            // needs to send the subtotal of children dropped from the index.
            if (sendSizes && (!e.has(Directory) || e.has(Condensed))) u64(e.apparent);
            text(r.name(id));
        }
        // Only condensed reports need direct rankings. Two bounded lists
        // per requested metric refer to retained IDs.
        auto direct=[&](const ReportStats &stats) {
            for (auto metric:{SizeMetric::Allocated,SizeMetric::Apparent}) {
                if (metric==SizeMetric::Apparent && !sendSizes) break;
                for (bool history:{false,true}) {
                    const auto &list=stats.ranking(history,metric).direct;
                    u8(list.size());
                    for (auto folder:list) {u32(folder.id);u64(folder.bytes);}
                }
            }
        };
        if (sendRanks) direct(r);
        if (sendMounts) for (const auto &stats:r.byMount) {
            for (const auto &scope:stats.fileTypes.scopes)
                for (const auto &t:scope) {u64(t.bytes);u64(t.files);}
            direct(stats);
        }
        flush();
    }
};

class Reader {
    int fd;
    std::array<char,65536> buffer;
    size_t offset=0,end=0;
    uint64_t remaining;
    const std::atomic<bool> &closing;
public:
    Reader(int input,const Progress &p):fd(input),remaining(p.budget+(16ULL<<20)),closing(p.closing){}
    void bytes(void *dest,size_t count) {
        check(count<=remaining);
        remaining-=count;
        auto p=static_cast<char*>(dest);
        while (count) {
            if (offset==end) {
                pollfd readable{fd,POLLIN,0};
                int rc=0;
                for (int retry=0;retry<120 && !closing && !rc;++retry) rc=poll(&readable,1,250);
                if (rc<0 && errno==EINTR) continue;
                if (rc<=0 || closing) throw std::runtime_error("Administrator scan interrupted.");
                auto n=read(fd,buffer.data(),buffer.size());
                if (n<0 && (errno==EINTR || errno==EAGAIN)) continue;
                if (n<=0) throw std::runtime_error("The administrator scan ended before results arrived.");
                offset=0;
                end=n;
            }
            auto take=std::min(end-offset,count);
            std::memcpy(p,buffer.data()+offset,take);
            p+=take;
            offset+=take;
            count-=take;
        }
    }
    uint8_t u8() {uint8_t n;bytes(&n,sizeof(n));return n;}
    uint32_t u32() {uint32_t n;bytes(&n,sizeof(n));return n;}
    uint64_t u64() {uint64_t n;bytes(&n,sizeof(n));return n;}
    bool flag() {auto n=u8();check(n<=1);return n!=0;}
    std::string text(size_t limit=65536) {
        auto length=u32();
        check(length<=limit && length<=remaining);
        std::string s(length,'\0');
        bytes(s.data(),length);
        check(s.find('\0')==std::string::npos);
        return s;
    }
    Totals totals() {return {u64(),u64(),u64(),u64()};}
    Timings timings() {return {u64(),u64(),u64(),u64()};}
    Volume volume() {
        Volume v;
        v.id=u64();v.path=text();v.source=text();v.fs=text();v.root=text();
        v.external=flag();v.preservesAtime=flag();v.format=text();v.drive=text();v.label=text();
        check(v.path.starts_with('/') && v.path.find("/../")==std::string::npos && !v.path.ends_with("/.."));
        return v;
    }
    Report report(bool external,unsigned &unknown,uint8_t message,uint32_t protocol,std::stop_token stop,
                  Progress &progress) {
        const bool hasMounts=message==mountCondensed;
        const bool hasSizes=message==sizedReport || message==sizedCondensed || hasMounts;
        const bool hasDates=message==datedReport || message==datedCondensed || hasSizes;
        const bool hasRanks=message==rankedCondensed || message==datedCondensed || message==sizedCondensed || hasMounts;
        const bool condensed=message==condensedReport || message==typedCondensed || hasRanks;
        const bool hasTypes=message==typedReport || message==typedCondensed || hasRanks || hasDates;
        const auto &target=progress.target;
        Report r;
        r.legacyDates=!hasDates;
        r.legacySizes=!hasSizes;
        r.targeted=!target.all();
        r.folder=target.folder;
        unknown=u32();r.total=totals();
        if (protocol!=beforeTimings) r.times=timings();
        r.links=u64();r.special=u64();r.aliases=u64();r.atimeSkips=u64();
        r.stopped=flag();r.includeSnapshots=flag();r.snapshotInfoUnavailable=flag();r.lastMount=u32();
        check(r.includeSnapshots==progress.includeSnapshots && r.total.files<=UINT64_MAX-r.total.dirs);
        auto volumes=u32();
        check(volumes<=65536 && (r.lastMount==none || r.lastMount<volumes));
        uint64_t expectedFiles=r.total.files, expectedDirs=r.total.dirs, remainingBytes=r.total.bytes;
        for (unsigned i=0;i<volumes;++i) {
            auto v=volume();
            check(external || !v.external);
            r.volumes.push_back(std::move(v));
            r.perVolume.push_back({totals(),flag(),flag()});
            auto &info=r.perVolume.back();
            check(info.bytes<=remainingBytes);
            remainingBytes-=info.bytes;
            info.filesystem=u32();info.used=u64();info.capacity=u64();info.snapshotsExcluded=u64();
            check(info.used<=info.capacity);
            if (info.filesystem==i) check(info.capacity>0);
            else {
                check(!info.capacity && !info.used);
                check(info.filesystem==none || (info.filesystem<i &&
                    r.perVolume[info.filesystem].filesystem==info.filesystem));
            }
            check(!info.snapshotsExcluded || (!r.includeSnapshots && r.volumes.back().fs=="btrfs"));
            if (protocol==magic) {
                info.snapshotsIncluded=u64();info.snapshotBytes=u64();
                check(info.snapshotsIncluded<=info.dirs && info.snapshotBytes<=info.bytes);
                check(!info.snapshotsIncluded || (r.includeSnapshots && r.volumes.back().fs=="btrfs"));
                check(!info.snapshotBytes || info.snapshotsIncluded);
            }
            if (condensed) {
                info.hiddenFiles=u64();info.hiddenDirs=u64();
                check(info.hiddenFiles<=info.files && info.hiddenFiles<=expectedFiles);
                check(info.hiddenDirs<=info.dirs && info.hiddenDirs<=expectedDirs);
                expectedFiles-=info.hiddenFiles;
                expectedDirs-=info.hiddenDirs;
            }
        }
        check(!remainingBytes && r.links<=r.total.files);
        if (hasTypes) {
            check(u8()==typeCount);
            uint64_t files=r.total.files-r.links;
            const uint64_t live=r.liveBytes();
            for (bool history:{false,true}) {
                uint64_t bytes=history?r.total.bytes-live:live;
                for (auto &t:r.fileTypes.scopes[history]) {
                    t={u64(),u64()};
                    check(t.bytes<=bytes && t.files<=files && (!t.bytes || t.files));
                    check(!history || r.includeSnapshots || !t.files);
                    bytes-=t.bytes;
                    files-=t.files;
                }
            }
            check(!files);
        } else r.fileTypes.indexedOnly=expectedFiles!=r.total.files;
        if (!target.all()) {
            check(volumes==target.mounts.size());
            target.select(Inventory{r.volumes},external);
        }
        // The following index transfer can take a while. Stop displaying
        // the last folder and publish the final counters as soon as known.
        ScanActivity done;
        done.summary=r.summary();
        done.helperPeak=progress.activity().helperPeak;
        done.volumes=volumes;
        done.position=r.lastMount==none?0:r.lastMount+1;
        done.completed=r.stopped && done.position?done.position-1:done.position;
        progress.publish(done);
        auto excluded=u32();
        check(excluded<=65536);
        for (unsigned i=0;i<excluded;++i) r.excluded.push_back({volume(),text()});
        auto issues=u32();
        check(issues<=24);
        for (unsigned i=0;i<issues;++i) r.issues.push_back(text(1<<20));
        const auto entries=u32(),names=u32();
        check(uint64_t(entries)*sizeof(Entry)+names<=remaining && expectedDirs<=entries && expectedFiles<=entries);
        if (entries>stoppedRowLimit && stop.stop_requested()) {
            if (!hasTypes) r.fileTypes.indexedOnly=true;
            r.discardIndex();
            return r;
        }
        r.items.reserve(entries);
        r.names.reserve(names);
        uint64_t files=0,dirs=0;
        for (Id i=0;i<entries;++i) {
            if ((i&511)==0 && stop.stop_requested() && entries>stoppedRowLimit) {
                if (!hasTypes) r.fileTypes={.indexedOnly=true};
                r.discardIndex();
                return r;
            }
            auto size=u64();
            auto parent=u32(),mount=u32();
            auto flags=u8();
            const int64_t modified=hasDates?int64_t(u64()):unknownModified;
            check(mount<volumes);
            if (flags&(InSnapshot|SnapshotRoot|ContainsSnapshots))
                check(protocol==magic && r.includeSnapshots && r.volumes[mount].fs=="btrfs");
            if (flags&(SnapshotRoot|ContainsSnapshots)) check(flags&Directory);
            if (flags&Condensed) check(condensed && (flags&Directory));
            const auto apparent=!hasSizes?unknownSize:(!(flags&Directory) || (flags&Condensed))?u64():0;
            auto name=text();
            check(r.names.size()+name.size()+1<=names && !name.empty());
            if (flags&Root) {
                check(parent==none && (flags&Directory) && name==r.scanRoot(mount));
                check(!(flags&(InSnapshot|SnapshotRoot)));
            } else {
                check(parent<i && r.items[parent].has(Directory) && r.items[parent].volume==mount);
                check(bool(flags&InSnapshot)==(bool(flags&SnapshotRoot) || r.items[parent].has(InSnapshot)));
                check(name!="." && name!=".." && name.find('/')==std::string::npos);
                if (flags&Directory) ++dirs; else ++files;
            }
            r.add(name,parent,mount,size,flags,modified,apparent);
            if (!hasTypes && !(flags&(Directory|Duplicate))) r.fileTypes.add(name,size,flags&InSnapshot);
        }
        check(r.names.size()==names && dirs==expectedDirs && files==expectedFiles);
        if (hasRanks) {
            check(r.condensed());
            r.collectedRankings=true;
            auto readDirect=[&](ReportStats &stats,bool history,bool apparent,Id mount) {
                auto &list=stats.ranking(history,apparent?SizeMetric::Apparent:SizeMetric::Allocated).direct;
                uint64_t available=0,fileCount=0;
                for (auto category:stats.fileTypes.scopes[history]) {
                    available+=category.bytes;
                    fileCount+=category.files;
                }
                const auto count=u8();
                check(count<=maxRanks && count<=fileCount);
                for (unsigned i=0;i<count;++i) {
                    const DirectFolder folder{u32(),u64()};
                    check(folder.id<entries && (apparent?folder.bytes!=unknownSize:folder.bytes<=available));
                    const auto &e=r.items[folder.id];
                    check(mount==none || e.volume==mount);
                    check(e.has(Directory) && !(e.flags&(Root|Duplicate)) && e.has(InSnapshot)==history);
                    check(list.empty() || list.back().precedes(folder));
                    check(std::ranges::none_of(list,[&](auto f){return f.id==folder.id;}));
                    if (!apparent) available-=folder.bytes;
                    list.push_back(folder);
                }
            };
            auto allDirect=[&](ReportStats &stats,Id mount) {
                for (bool apparent:{false,true}) {
                    if (apparent && !hasSizes) break;
                    for (bool history:{false,true}) readDirect(stats,history,apparent,mount);
                }
            };
            allDirect(r,none);
            if (hasMounts) {
                check(volumes>1 && uint64_t(volumes)*2*typeCount*16<=remaining);
                auto left=r.fileTypes.scopes;
                r.byMount.resize(volumes);
                for (Id i=0;i<volumes;++i) {
                    const auto &m=r.perVolume[i];
                    auto filesLeft=m.files;
                    auto &stats=r.byMount[i];
                    for (bool history:{false,true}) {
                        auto bytesLeft=history?m.snapshotBytes:m.liveBytes();
                        for (unsigned k=0;k<typeCount;++k) {
                            auto &limit=left[history][k];
                            auto &t=stats.fileTypes.scopes[history][k];
                            t={u64(),u64()};
                            check(t.bytes<=bytesLeft && t.files<=filesLeft && (!t.bytes || t.files));
                            check(t.bytes<=limit.bytes && t.files<=limit.files);
                            check(!history || !t.files || m.snapshotsIncluded);
                            limit.bytes-=t.bytes; limit.files-=t.files;
                            bytesLeft-=t.bytes; filesLeft-=t.files;
                        }
                    }
                    allDirect(stats,i);
                }
                for (const auto &types:left)
                    for (auto t:types) check(!t.files && !t.bytes);
                r.collectedByMount=true;
            }
        }
        return r;
    }
};
}

void serve(Channel channel,const Inventory &inventory,bool external,Progress &progress) {
    blockBrokenPipe();
    Writer out(channel.output);
    out.u32(magic);
    out.flush();
    // A closed window or abandoned authorization must never start a scan.
    pollfd control{channel.input,POLLIN,0};
    char command;
    if (poll(&control,1,5000)<=0 || read(channel.input,&command,1)!=1 || (command!='G' && command!='A')) return;
    progress.includeSnapshots=command=='A';
    // Older helpers interpret extra R bytes as harmless resumes. A pause
    // or stop ends negotiation, so later resumes cannot change the layout.
    unsigned level=0;
    bool negotiating=true;
    std::string lastMount,lastFolder;
    std::promise<Report> result;
    auto completed=result.get_future();
    std::jthread worker([&](std::stop_token stop){
        try {
            lowerWorkerPriority(progress.pacing);
            result.set_value(collectMetadata(inventory,external,progress,stop));
        } catch (...) {result.set_exception(std::current_exception());}
    });
    using namespace std::chrono_literals;
    for (;;) {
        // Even an empty scan needs the flags written atomically with G/A.
        const bool ready=completed.wait_for(0ms)==std::future_status::ready;
        if (ready && !negotiating) break;
        int rc=poll(&control,1,ready?0:200);
        if (ready && !rc) break;
        if (rc<0 && errno==EINTR) continue;
        if (rc<0 || (control.revents&(POLLERR|POLLHUP|POLLNVAL))) return;
        if (rc>0) {
            if (read(channel.input,&command,1)!=1) return;
            if (negotiating && command=='R') {
                if (++level==mountLevel) negotiating=false;
            } else {
                negotiating=false;
                if (command=='S') worker.request_stop();
                else if (command=='P' || command=='R') progress.setPaused(command=='P');
                else return;
            }
        }
        if (ready) continue;
        const bool detailed=level>=activityLevel;
        const auto sample=progress.activity();
        const auto &summary=sample.summary;
        out.u8(detailed?activityUpdate:update);
        out.u32(detailed || !sample.position?sample.position:sample.position-1);
        out.totals(summary.counts);
        // A target subtotal has no capacity. Partial filesystem measurements
        // still need the final mount report to identify missing filesystems.
        const bool hide=progress.target.all() && summary.partialUsage;
        out.u64(hide?UINT64_MAX:summary.used);
        out.u64(hide?0:summary.capacity);out.timings(summary.times);
        if (detailed) {
            out.u32(sample.volumes);out.u32(sample.completed);
            out.u8(progress.stage==Progress::Compacting);
            // One helper process per scan. Linux reports peak RSS in KiB.
            // This also works after Landlock has denied file contents.
            struct rusage usage{};
            out.u64(getrusage(RUSAGE_SELF,&usage)==0?uint64_t(usage.ru_maxrss)*1024:0);
            // Don't repeatedly send names while paused or in one folder.
            const bool changed=sample.mount!=lastMount || sample.folder!=lastFolder;
            out.u8(changed);
            if (changed) {
                out.text(sample.mount);out.text(sample.folder);
                lastMount=sample.mount;lastFolder=sample.folder;
            }
        }
        out.flush();
    }
    // The desktop can stop a large transfer after receiving the totals.
    try {
        Report r;
        try {r=completed.get();}
        catch (const TargetError &e) {
            out.u8(targetFailed);out.text(e.what());out.flush();
            return;
        }
        out.report(r,progress.target.all()?inventory.unidentified:0,level);
    }
    catch (const PeerClosed &) {return;}
}

Report receive(Channel channel,bool external,Progress &progress,std::stop_token stop,unsigned &unknown) {
    blockBrokenPipe();
    Reader in(channel.input,progress);
    const auto protocol=in.u32();
    if (protocol==0x444c5301)
        throw std::runtime_error("Update disklens-admin to 0.5.3 before starting an administrator scan.");
    check(protocol==magic || protocol==beforeSnapshots || protocol==beforeTimings);
    // An older helper cannot identify snapshot boundaries in its report.
    // Check the header before asking it to walk millions of historical files.
    if (progress.includeSnapshots && protocol!=magic)
        throw std::runtime_error("Update disklens-admin to 0.5.3 to include snapshots in administrator scans.");
    const bool timed=protocol!=beforeTimings;
    sendBytes(channel.output,progress.includeSnapshots?"ARRRRRR":"GRRRRRR",protocol==magic?mountLevel+1:1);
    char previous='R';
    ScanActivity sample;
    uint8_t message;
    for (;;) {
        message=in.u8();
        if (message==finished || message==condensedReport) break;
        if (protocol==magic && (message==typedReport || message==typedCondensed || message==rankedCondensed ||
                                message==datedReport || message==datedCondensed ||
                                message==sizedReport || message==sizedCondensed || message==mountCondensed)) break;
        if (message==targetFailed && !progress.target.all()) throw TargetError(in.text(1024));
        const bool detailed=message==activityUpdate && protocol==magic;
        check(detailed || message==update);
        const auto current=in.u32();
        check(detailed?current<=65536:current<65536);
        sample.position=detailed?current:current+1;
        auto &summary=sample.summary;
        summary.counts=in.totals();
        check(summary.counts.files<=UINT64_MAX-summary.counts.dirs);
        summary.used=in.u64();
        if (timed) {
            summary.capacity=in.u64();
            summary.times=in.timings();
        }
        auto stage=Progress::Walking;
        if (detailed) {
            sample.volumes=in.u32();
            sample.completed=in.u32();
            check(sample.volumes<=65536 && sample.position<=sample.volumes &&
                  sample.completed<=sample.position && sample.position-sample.completed<=1);
            if (!progress.target.all() && sample.volumes)
                check(sample.volumes==progress.target.mounts.size());
            const bool compacting=in.flag();
            sample.helperPeak=in.u64();
            if (!sample.position) stage=Progress::Discovering;
            else if (compacting) stage=Progress::Compacting;
            if (in.flag()) {
                sample.mount=in.text(ScanActivity::maxName);
                sample.folder=in.text(ScanActivity::maxName);
            }
        }
        if (!progress.target.all()) {
            // Alpha 1 sent filesystem usage for every scope. Its progress
            // byte count includes snapshot references, so wait for per-mount
            // totals when snapshots are enabled with that helper.
            if (summary.capacity || summary.used==UINT64_MAX)
                summary.used=progress.includeSnapshots?UINT64_MAX:summary.counts.bytes;
            summary.capacity=0;
            summary.partialUsage=summary.counts.skipped!=0;
        }
        progress.publish(sample);
        if (progress.stage!=stage) progress.enter(stage);
        const char command=stop.stop_requested()?'S':progress.isPaused()?'P':'R';
        if (previous!=command) {
            // The helper may already be sending the completed result.
            if (write(channel.output,&command,1)==1) previous=command;
        }
    }
    progress.enter(Progress::Transferring);
    auto r=in.report(external,unknown,message,protocol,stop,progress);
    rankMetadata(r,progress,stop);
    auto validate=[&](const ReportStats &stats) {
        for (auto scope:{&stats.live,&stats.history})
            for (auto folder:scope->direct) check(folder.bytes<=r.items[folder.id].bytes);
        for (auto scope:{&stats.apparentLive,&stats.apparentHistory})
            for (auto folder:scope->direct) check(folder.bytes<=r.items[folder.id].apparent);
    };
    if (r.collectedRankings) validate(r);
    if (r.collectedByMount) for (const auto &stats:r.byMount) validate(stats);
    return r;
}
}
