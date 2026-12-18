// Test binaries only. Simulate kernel metadata without mounting a disk or
// creating real Btrfs snapshots. All directory traversal and guards stay live.
#include <cassert>
#include <atomic>
#include <chrono>
#include <thread>
#include <cerrno>
#include <cstring>
#include <functional>
#include <string_view>
#include <linux/btrfs.h>
#include <linux/btrfs_tree.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

namespace {
std::atomic<bool> slow=false;
std::atomic<bool> rankingSizes=false;
std::atomic<bool> sizeExamples=false,missingLength=false;
std::atomic<bool> missingBlocks=false;
std::atomic<int> changeScan=0;
ino_t snapshot=0,live=0,another=0,unknown=0;
bool isSnapshot(ino_t id) {return id==snapshot || (another && id==another);}
}

// Stretch one traversal across several desktop and helper refreshes. No
// synthetic counts, labels or timings are injected into the progress panel.
void slowFixture(bool enabled) {slow=enabled;}

// A test can hold a single request open or request Stop as it completes.
// Only the selected scan thread observes the hook.
thread_local std::function<void(std::string_view)> storageRequest;

// Only enabled while scanning the ranking fixtures. Each byte in a test
// file represents one GiB of allocation, so ties are filesystem-independent.
void fixtureRankingSizes(bool enabled) {rankingSizes=enabled;}
void fixtureSizeExamples(bool enabled,bool missing) {sizeExamples=enabled;missingLength=missing;}
void fixtureMissingBlocks(bool enabled) {missingBlocks=enabled;}
void fixtureChanges(int scan) {changeScan=scan;}

void fixtureSubvolumes(const char *history,const char *active) {
    struct stat s{};
    another=0;
    assert(stat(history,&s)==0);
    snapshot=s.st_ino;
    assert(stat(active,&s)==0);
    live=s.st_ino;
}

void fixtureSecondSnapshot(const char *path) {
    struct stat s{};
    assert(stat(path,&s)==0);
    another=s.st_ino;
}

void fixtureUnknownSnapshot(const char *path) {
    if (!path) {unknown=0;return;}
    struct stat s{};
    assert(stat(path,&s)==0);
    unknown=s.st_ino;
}

extern "C" int __real_statx(int,const char *,int,unsigned,struct statx *);
extern "C" int __wrap_statx(int fd,const char *name,int flags,unsigned mask,struct statx *s) {
    static thread_local unsigned calls=0;
    if (slow && !(++calls&15)) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    int result=__real_statx(fd,name,flags,mask,s);
    if (storageRequest) storageRequest(name);
    if (const int pass=changeScan;!result && pass) {
        if (S_ISDIR(s->stx_mode)) s->stx_blocks=0;
        if (S_ISREG(s->stx_mode)) {
            const std::string_view path(name);
            if (pass==3 && path=="Linux images.iso") {errno=EACCES;return -1;}
            if ((pass==1 && path=="Import.raw") || (pass!=1 && path=="Last render.mkv")) {
                ++s->stx_mnt_id; // a path outside the scanned filesystem
                return result;
            }
            uint64_t tenths=42;
            if (path=="Game library.dat") tenths=pass==1?3128:3452;
            if (path=="Linux images.iso") tenths=pass==1?241:383;
            if (path=="Expedition.mkv") tenths=612;
            if (path=="Last render.mkv") tenths=116;
            if (path=="Import.raw") tenths=73;
            if (path=="Build cache.tar") tenths=pass==1?124:89;
            if (path=="Travel.flac") tenths=pass==1?80:96;
            if (path=="Last week.img") tenths=pass==1?100:128;
            s->stx_blocks=((tenths<<21)+5)/10;
            s->stx_size=path=="Game library.dat"?((pass==1?400ULL:395ULL)<<30):s->stx_blocks*512;
        }
    }
    if (!result && rankingSizes) {
        if (S_ISREG(s->stx_mode)) {
            s->stx_blocks=s->stx_size*(1ULL<<21);
            s->stx_size<<=30;
            // Give the compaction fixtures different leaders in each order.
            if (!std::strcmp(name,"Small.bin")) s->stx_size=(600ULL<<30)-s->stx_size;
        }
        if (S_ISDIR(s->stx_mode)) s->stx_blocks=0;
    }
    if (!result && sizeExamples) {
        constexpr uint64_t MiB=1ULL<<20;
        const std::string_view file(name);
        if (S_ISDIR(s->stx_mode)) s->stx_blocks=8;
        if (S_ISREG(s->stx_mode)) {
            // Leave the sparse images untouched. Simulate a compressed file,
            // a pair of reflinks, and a snapshot referencing the same extents.
            auto sizes=[&](uint64_t length,uint64_t blocks) {
                s->stx_size=length*MiB;
                s->stx_blocks=blocks*MiB/512;
            };
            if (file=="Expedition.mkv") sizes(6144,6144);
            if (file=="Concert.mp4") sizes(2048,2048);
            if (file=="Sensor data.bin") sizes(1024,128);
            if (file=="Take 01.raw" || file=="Take 02.raw") sizes(512,512);
            if (file=="Original.tar" || file=="Mirror.tar") sizes(256,256);
            if (file=="Previous.img") sizes(128*1024,24);
            if (file=="Notes.md" && missingLength) s->stx_mask&=~STATX_SIZE;
        }
    }
    if (!result && missingBlocks) {
        const std::string_view part(name);
        if (part=="Sensor data.bin" || part=="Original.tar" || part=="Mirror.tar" ||
            part=="External.txt" || part=="Studio") {
            s->stx_mask&=~STATX_BLOCKS;
            s->stx_blocks=part=="Sensor data.bin"?0:999999999;
        }
    }
    if (!result && S_ISREG(s->stx_mode) && std::strcmp(name,"shared.bin")==0)
        s->stx_blocks=128*1024; // 64 MiB referenced in each historical tree.
    if (!result && S_ISDIR(s->stx_mode) && (isSnapshot(s->stx_ino) || s->stx_ino==live || s->stx_ino==unknown)) {
        s->stx_dev_minor=s->stx_ino==snapshot?61001:s->stx_ino==live?61002:s->stx_ino==unknown?61004:61003;
        s->stx_ino=BTRFS_FIRST_FREE_OBJECTID;
    }
    return result;
}

extern "C" int __wrap_ioctl(int fd,unsigned long request,void *arg) {
    if (storageRequest) storageRequest("ioctl");
    struct stat st{};
    assert(fstat(fd,&st)==0);
    if (request==BTRFS_IOC_FS_INFO) {
        if (!isSnapshot(st.st_ino) && st.st_ino!=live) {errno=ENOTTY;return -1;}
        static_cast<btrfs_ioctl_fs_info_args*>(arg)->fsid[0]=1;
        return 0;
    }
    assert(request==BTRFS_IOC_GET_SUBVOL_INFO);
    auto *info=static_cast<btrfs_ioctl_get_subvol_info_args*>(arg);
    if (!isSnapshot(st.st_ino) && st.st_ino!=live) {errno=ENOTTY;return -1;}
    *info={};
    if (isSnapshot(st.st_ino)) info->parent_uuid[15]=1;
    return 0;
}

extern "C" int __real_fstatvfs(int,struct statvfs *);
extern "C" int __wrap_fstatvfs(int fd,struct statvfs *s) {
    if (storageRequest) storageRequest("fstatvfs");
    if (__real_fstatvfs(fd,s)<0) return -1;
    // Different fragment and I/O sizes, with some free blocks reserved.
    s->f_frsize=1024;
    s->f_bsize=4096;
    s->f_blocks=128*1024;
    s->f_bfree=48*1024;
    s->f_bavail=40*1024;
    if (rankingSizes || sizeExamples || changeScan) {
        s->f_blocks=(changeScan?1024ULL:512ULL)<<20;
        s->f_bfree=208ULL<<20;
        s->f_bavail=192ULL<<20;
    }
    return 0;
}
