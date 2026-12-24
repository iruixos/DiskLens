#include "scanner.hpp"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <linux/btrfs.h>
#include <linux/btrfs_tree.h>
#include <memory>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <unordered_set>
#include <unordered_map>

namespace lens {

void ReportStats::Ranking::addDirect(DirectFolder folder) {
    if (direct.size()==maxRanks && !folder.precedes(direct.back())) return;
    if (direct.size()==maxRanks) direct.pop_back();
    auto pos=std::ranges::lower_bound(direct,folder,&DirectFolder::precedes);
    direct.insert(pos,folder);
}

// Counters and mount totals are committed as entries are visited. A partially
// remapped, accumulated or sorted index is unsafe to expose to either model.
void Report::discardIndex() {
    stopped=true;
    clearIndex();
    for (auto &stats:byMount) stats.clearIndex();
    datedEntries=0;
    missingSizes=false;
    for (auto &v:perVolume) {
        v.hiddenDirs=v.dirs;
        v.hiddenFiles=v.files;
        v.apparent=0;
    }
    std::vector<Entry>().swap(items);
    std::vector<char>().swap(names);
    for (auto v:{&order,&starts,&children,&positions,&snapshotRoots,&apparentOrder,&apparentChildren})
        std::vector<Id>().swap(*v);
}

Space Report::space() const {
    Space sum;
    for (size_t i=0;i<perVolume.size();++i) {
        const auto &v=perVolume[i];
        if (v.filesystem==none) {++sum.unavailable;continue;}
        if (v.filesystem!=i) continue;
        if (v.capacity>UINT64_MAX-sum.capacity || v.used>v.capacity) return {0,0,1};
        sum.capacity+=v.capacity;
        sum.used+=v.used;
    }
    return sum;
}

std::string Report::path(Id id) const {
    std::vector<Id> parts;
    for (; id!=none; id=items[id].parent) parts.push_back(id);
    std::string value;
    for (auto it=parts.rbegin(); it!=parts.rend(); ++it) {
        if (!value.empty() && value.back()!='/') value+='/';
        value+=name(*it);
    }
    return value;
}

Id Report::add(std::string_view text, Id parent, uint32_t volume, uint64_t bytes, uint16_t flags,
               int64_t modified,uint64_t apparent) {
    if (items.size()>=std::numeric_limits<int>::max() || names.size()+text.size()+1>=none)
        throw std::length_error("This scan exceeds the in-memory index limit.");
    Id id=items.size();
    // Relative to the selected root. Derive this once even for legacy admin reports.
    if (parent!=none && (text.starts_with('.') || items[parent].has(Hidden))) flags|=Hidden;
    items.push_back({bytes,parent,static_cast<Id>(names.size()),volume,flags,modified,apparent});
    names.insert(names.end(),text.begin(),text.end());
    names.push_back(0);
    return id;
}

namespace {
struct Identity {
    uint64_t device, inode, subvolume;
    bool operator==(const Identity &) const = default;
};
struct Hash {
    size_t operator()(const Identity &i) const {
        return i.inode ^ (i.device*0x9e3779b97f4a7c15ULL) ^ (i.subvolume*0xc6a4a7935bd1e995ULL);
    }
};
Identity identity(const struct statx &s) {
    uint64_t subvol=0;
#ifdef STATX_SUBVOL
    if (s.stx_mask & STATX_SUBVOL) subvol=s.stx_subvol;
#endif
    return {(uint64_t(s.stx_dev_major)<<32) | s.stx_dev_minor, s.stx_ino, subvol};
}
bool metadata(int dir, const char *name, struct statx &s) {
    int flags=AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_DONT_SYNC;
    if (!*name) flags|=AT_EMPTY_PATH;
    unsigned mask=STATX_BASIC_STATS|STATX_MNT_ID;
#ifdef STATX_SUBVOL
    mask|=STATX_SUBVOL;
#endif
    if (statx(dir,name,flags,mask,&s)) return false;
    if (!(s.stx_mask & STATX_MNT_ID)) { errno=ENOTSUP; return false; }
    return true;
}
struct Close { void operator()(DIR *d) const { closedir(d); } };
using Stream=std::unique_ptr<DIR,Close>;
struct Frame {
    Stream dir;
    Id id;
    uint64_t direct=0,directLength=0;
    bool hasFiles=false;
};

// A directory can be unreadable even when its filesystem statistics are
// available. O_PATH allows the lookup without enumerating its contents.
void measureSpace(Report &result,std::stop_token stop) {
    std::unordered_map<std::string,Id> known;
    for (Id i=0;i<result.volumes.size() && !stop.stop_requested();++i) {
        const auto &m=result.volumes[i];
        auto &v=result.perVolume[i];
        open_how how{};
        how.resolve=RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS;
        const bool btrfs=m.fs=="btrfs";
        how.flags=O_CLOEXEC|O_DIRECTORY|(btrfs?O_RDONLY:O_PATH);
        if (btrfs && !m.preservesAtime) how.flags|=O_NOATIME;
        int fd=syscall(SYS_openat2,AT_FDCWD,m.path.c_str(),&how,sizeof(how));
        if (fd<0 && btrfs && !stop.stop_requested()) {
            how.flags=O_CLOEXEC|O_DIRECTORY|O_PATH;
            fd=syscall(SYS_openat2,AT_FDCWD,m.path.c_str(),&how,sizeof(how));
        }
        if (fd<0) continue;
        struct statx st{};
        struct statvfs stats{};
        // A stop cannot interrupt a request already in the kernel. Check
        // again before starting the next operation on the same device.
        bool valid=!stop.stop_requested() && metadata(fd,"",st) && st.stx_mnt_id==m.id;
        if (valid && !stop.stop_requested()) {
            const auto begin=std::chrono::steady_clock::now();
            valid=fstatvfs(fd,&stats)==0;
            const auto elapsed=std::chrono::steady_clock::now()-begin;
            if (result.times.query==noTime) result.times.query=0;
            result.times.query+=std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
        }
        std::string fsid;
        if (valid && btrfs && !(how.flags&O_PATH) && !stop.stop_requested()) {
            btrfs_ioctl_fs_info_args fs{};
            if (ioctl(fd,BTRFS_IOC_FS_INFO,&fs)==0)
                fsid="uuid:"+std::string(reinterpret_cast<const char *>(fs.fsid),sizeof(fs.fsid));
        }
        close(fd);
        if (stop.stop_requested()) break;
        if (!valid) continue;

        // Btrfs assigns different st_dev and statfs IDs to subvolumes. Its
        // filesystem UUID spans all member devices. Also remember the block
        // device so an inaccessible subvolume can share the same measurement.
        // Distinct partitions on the same physical disk must still add up.
        std::string key;
        if (btrfs) {
            key=m.blockDevice.empty()?m.source:m.blockDevice;
            if (key.empty() && fsid.empty()) continue;
            key=key.empty()?fsid:"btrfs:"+key;
        } else key=std::to_string(st.stx_dev_major)+":"+std::to_string(st.stx_dev_minor);
        auto seen=known.find(key);
        if (seen==known.end() && !fsid.empty()) seen=known.find(fsid);
        if (seen!=known.end()) {
            v.filesystem=seen->second;
        } else {
            if (!stats.f_frsize || !stats.f_blocks || stats.f_bfree>stats.f_blocks ||
                stats.f_blocks>UINT64_MAX/stats.f_frsize) continue;
            v.capacity=stats.f_blocks*stats.f_frsize;
            v.used=(stats.f_blocks-stats.f_bfree)*stats.f_frsize;
            v.filesystem=i;
        }
        known.emplace(std::move(key),v.filesystem);
        if (!fsid.empty()) known.emplace(std::move(fsid),v.filesystem);
    }
}

// Only candidate subvolume roots need an ioctl. A normal directory called
// ".snapshots" must remain visible, as must live mounted roots after rollback.
bool nestedSnapshot(int fd,const struct statx &st,bool &unavailable) {
    if (st.stx_ino!=BTRFS_FIRST_FREE_OBJECTID) return false;
    btrfs_ioctl_get_subvol_info_args info{};
    if (ioctl(fd,BTRFS_IOC_GET_SUBVOL_INFO,&info)<0) {
        unavailable=true;
        return false;
    }
    return std::any_of(std::begin(info.parent_uuid),std::end(info.parent_uuid),[](auto b){return b!=0;});
}

struct DirectoryFd {
    int fd=-1;
    ~DirectoryFd(){if (fd>=0) close(fd);}
    void reset(int next) {
        if (fd>=0) close(fd);
        fd=next;
        if (fd<0) throw TargetError("The folder is unavailable. Check permissions, mount boundaries and symbolic links.");
    }
};

// The picker and the scanner must both protect access times and stay on
// the selected mount when opening an individual directory for enumeration.
int readDirectory(const Volume &mount,int parent,const char *name) {
    open_how how{};
    how.flags=O_DIRECTORY|O_RDONLY|O_CLOEXEC|O_NOFOLLOW;
    if (!mount.preservesAtime) how.flags|=O_NOATIME;
    how.resolve=RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS;
    if (parent!=AT_FDCWD) how.resolve|=RESOLVE_NO_XDEV|RESOLVE_BENEATH;
    return syscall(SYS_openat2,parent,name,&how,sizeof(how));
}

// Start at a discovered mount and keep the validated final descriptor for
// traversal. Checking just the final pathname would miss snapshot ancestors.
// A cancelled walk leaves the descriptor at an intermediate component.
// Never use it as the requested folder unless validation completed.
[[nodiscard]] bool openFolder(DirectoryFd &current,const Volume &m,const std::string &path,
                              const std::stop_token &stop) {
    if (stop.stop_requested()) return false;
    open_how how{};
    how.flags=O_DIRECTORY|O_PATH|O_CLOEXEC;
    how.resolve=RESOLVE_NO_SYMLINKS|RESOLVE_NO_MAGICLINKS;
    current.reset(syscall(SYS_openat2,AT_FDCWD,m.path.c_str(),&how,sizeof(how)));
    if (stop.stop_requested()) return false;
    struct statx st{};
    if (!metadata(current.fd,"",st) || st.stx_mnt_id!=m.id)
        throw TargetError("The selected mount has changed. Choose the location again.");
    how.resolve|=RESOLVE_BENEATH|RESOLVE_NO_XDEV;
    size_t start=m.path=="/"?1:m.path.size()+1;
    while (start<path.size()) {
        if (stop.stop_requested()) return false;
        const auto end=path.find('/',start);
        const auto component=path.substr(start,end-start);
        current.reset(syscall(SYS_openat2,current.fd,component.c_str(),&how,sizeof(how)));
        if (stop.stop_requested()) return false;
        if (!metadata(current.fd,"",st) || st.stx_mnt_id!=m.id)
            throw TargetError("The folder changed during the scan. Choose the location again.");
        if (m.fs=="btrfs" && st.stx_ino==BTRFS_FIRST_FREE_OBJECTID) {
            if (stop.stop_requested()) return false;
            DirectoryFd candidate;
            candidate.reset(readDirectory(m,current.fd,"."));
            if (stop.stop_requested()) return false;
            bool unknown=false;
            if (nestedSnapshot(candidate.fd,st,unknown) || unknown)
                throw TargetError("This folder is inside a snapshot or unverified subvolume. Scan its mount with Include snapshots.");
        }
        if (end==path.npos) break;
        start=end+1;
    }
    return !stop.stop_requested();
}

// Use only the last component of a nested mount or the last two names
// on the open stack. Keep the same bound for local scans and the pipe.
std::string shortName(std::string_view name,bool abbreviated) {
    std::string_view prefix=abbreviated?"…/":"";
    if (prefix.size()+name.size()>ScanActivity::maxName) {
        prefix="…";
        name.remove_prefix(name.size()-(ScanActivity::maxName-prefix.size()));
        // Don't cut into the middle of a UTF-8 character.
        while (!name.empty() && (name.front()&0xc0)==0x80) name.remove_prefix(1);
    }
    return std::string(prefix).append(name);
}

std::string mountName(std::string_view path) {
    const auto slash=path.rfind('/');
    if (slash!=path.npos && slash>0) return shortName(path.substr(slash+1),true);
    return shortName(path,false);
}

class Walker {
    // Both global orders and sibling lists share offsets. Allow another
    // ID per row for alternate filtered results without duplicating entries.
    static constexpr size_t indexCost=3*sizeof(Entry)+8*sizeof(Id);
    Report result;
    ScanActivity activity;
    std::unordered_set<Identity,Hash> roots, visitedRoots, hardlinks;
    std::vector<Frame> stack;
    Progress &progress;
    std::stop_token cancel;
    Pacer pacer;
    uint32_t index=0;
    uint64_t nextCompact;

    void finishFolder(const Frame &frame) {
        const auto &folder=result.items[frame.id];
        if (!frame.hasFiles || folder.has(Root)) return;
        auto record=[&](ReportStats &stats) {
            const bool snapshot=folder.has(InSnapshot);
            if (frame.direct!=unknownSize)
                stats.ranking(snapshot,SizeMetric::Allocated).addDirect({frame.id,frame.direct});
            if (frame.directLength!=unknownSize)
                stats.ranking(snapshot,SizeMetric::Apparent).addDirect({frame.id,frame.directLength});
        };
        record(result);
        if (!result.byMount.empty()) record(result.byMount[folder.volume]);
    }

    uint64_t estimate() const {
        // Leave room for vector growth, the sort and filter indexes and the
        // device/inode sets. This is a conservative estimate, not RSS.
        return result.items.size()*indexCost+
               result.names.size()*3+hardlinks.size()*80;
    }

    // Bound the browse index, never the traversal. Preserve the largest rows
    // of each kind on each mount, their ancestors and the entire open path.
    void compact(bool ranksOnly=false) {
        auto &items=result.items;
        const auto n=items.size();
        std::vector<Id> remap(n,none), candidates[2];
        std::vector<uint64_t> sizes(n),lengths(n);
        for (const auto &frame:stack) remap[frame.id]=0;
        // Retain the per-mount leaders and translate their IDs when the
        // compacted index moves. The combined list alone can lose a drive.
        auto eachLeader=[&](auto visit) {
            auto process=[&](ReportStats &s) {
                for (auto scope:{&s.live,&s.history,&s.apparentLive,&s.apparentHistory})
                    for (auto &folder:scope->direct) visit(folder);
            };
            process(result);
            for (auto &s:result.byMount) process(s);
        };
        eachLeader([&](DirectFolder &f){remap[f.id]=0;});
        uint64_t directoryCost=0;
        for (size_t i=n;i-->0;) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto &e=items[i];
            if (e.has(Root)) {remap[i]=0;continue;}
            if (e.has(Duplicate)) continue;
            sizes[i]+=e.bytes;
            lengths[i]=addLength(lengths[i],e.apparent);
            if (e.countsInParent()) {
                sizes[e.parent]+=sizes[i];
                lengths[e.parent]=addLength(lengths[e.parent],lengths[i]);
            }
            if (e.missingBlocks()) sizes[i]=unknownSize; // Sort last, after adding only known bytes.
            if (e.has(Directory)) directoryCost+=indexCost+3*std::strlen(result.name(i));
        }
        // Prefer keeping the full folder hierarchy. Trim closed branches only
        // if directories themselves account for much of the memory budget.
        const bool keepFolders=!ranksOnly && directoryCost<progress.budget/3;
        unsigned comparisons=0;
        for (Id first=0;first<n;) {
            Id end=first+1;
            while (end<n && items[end].volume==items[first].volume) ++end;
            for (bool dirs:{false,true}) {
                for (auto &group:candidates) group.clear();
                for (Id id=first;id<end;++id) {
                    if (!(id&8191)) pacer.indexCheckpoint();
                    const auto &e=items[id];
                    if (e.has(Root) || e.has(Directory)!=dirs) continue;
                    if (dirs && keepFolders) remap[id]=0;
                    else if (!e.has(Duplicate)) candidates[e.has(InSnapshot)].push_back(id);
                }
                // Snapshot references must not crowd the live rankings out of the index.
                auto retain=[&](std::vector<Id> &group,size_t keep,const std::vector<uint64_t> &values) {
                    if (keep<group.size()) {
                        std::nth_element(group.begin(),group.begin()+keep,group.end(),[&](Id a,Id b){
                            if (!(++comparisons&8191)) pacer.indexCheckpoint();
                            return sizeFirst(values[a],values[b],a,b);
                        });
                    }
                    for (size_t i=0;i<std::min(keep,group.size());++i) remap[group[i]]=0;
                };
                for (auto &group:candidates) {
                    const auto keep=ranksOnly?maxRanks:std::max<size_t>(maxRanks,group.size()/4);
                    retain(group,keep,sizes);
                    // A large sparse file can use no blocks. Reserve a full
                    // leaderboard by length without doubling the retained quarter.
                    if (group.size()>keep) retain(group,maxRanks,lengths);
                    // One large branch can occupy the entire overall list.
                    // Reserve independent places before dropping siblings.
                    if (dirs && group.size()>keep) {
                        std::erase_if(group,[&](Id id){
                            if (!(++comparisons&8191)) pacer.indexCheckpoint();
                            return !result.independentDirectory(id);
                        });
                        retain(group,maxRanks,sizes);
                        retain(group,maxRanks,lengths);
                    }
                }
            }
            first=end;
        }
        // Transfer only unlisted bytes. Listed children are summed once later
        // by rankMetadata, including after multiple rounds of compaction.
        for (size_t i=n;i-->0;) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto &e=items[i];
            if (e.has(Root)) continue;
            if (remap[i]!=none) {remap[e.parent]=0;continue;}
            auto &parent=items[e.parent];
            parent.includeChild(e);
            parent.flags|=Condensed;
            auto &v=result.perVolume[e.volume];
            if (e.has(Directory)) ++v.hiddenDirs; else ++v.hiddenFiles;
        }
        Id count=0,offset=0;
        for (Id id=0;id<n;++id) {
            if (!(id&8191)) pacer.indexCheckpoint();
            if (remap[id]==none) continue;
            auto e=items[id];
            if (!e.has(Root)) e.parent=remap[e.parent];
            const auto length=std::strlen(result.name(id))+1;
            std::memmove(result.names.data()+offset,result.name(id),length);
            e.offset=offset;
            offset+=length;
            remap[id]=count;
            items[count++]=e;
        }
        items.resize(count);
        result.names.resize(offset);
        for (auto &frame:stack) frame.id=remap[frame.id];
        eachLeader([&](DirectFolder &f){f.id=remap[f.id];});
        // Even very small budgets need room for a path and the dashboard.
        nextCompact=std::max<uint64_t>(progress.budget,estimate()+std::max<uint64_t>(4096,progress.budget/16));
    }

    void issue(Id id, int error, const char *name=nullptr, bool atime=false) {
        ++result.total.skipped;
        result.times.skipped=pacer.elapsedNs();
        if (result.total.skipped==1 || (result.total.skipped&511)==0) publish();
        ++result.perVolume[index].skipped;
        result.items[id].flags |= Partial;
        if (atime) ++result.atimeSkips;
        if (result.issues.size()<24) {
            auto path=result.path(id);
            if (name) path+=(path.ends_with('/')?"":"/")+std::string(name);
            const auto reason=atime?"Cannot suppress access time updates":
                error==ENODATA?"Allocated size unavailable":strerror(error);
            result.issues.push_back(path+"  —  "+reason);
        }
    }

    void count(Id id) {
        auto &entry=result.items[id];
        auto &v=result.perVolume[index];
        if (entry.has(SnapshotRoot) || result.items[entry.parent].has(InSnapshot)) entry.flags|=InSnapshot;
        if (!entry.has(Duplicate)) {
            // Record once here, before compaction can drop the name or row.
            if (!entry.has(Directory)) {
                result.fileTypes.add(result.name(id),entry.bytes,entry.has(InSnapshot));
                if (!result.byMount.empty())
                    result.byMount[index].fileTypes.add(result.name(id),entry.bytes,entry.has(InSnapshot));
            }
            result.total.bytes+=entry.bytes;
            v.bytes+=entry.bytes;
            if (entry.has(InSnapshot)) v.snapshotBytes+=entry.bytes;
            else if (result.targeted) activity.summary.used+=entry.bytes;
            if (entry.has(SnapshotRoot)) ++v.snapshotsIncluded;
        }
        if (entry.has(Directory)) {
            ++v.dirs; ++result.total.dirs;
            result.times.dirs=pacer.elapsedNs();
        } else {
            ++v.files; ++result.total.files;
            result.times.files=pacer.elapsedNs();
        }
        if (((result.total.dirs+result.total.files)&511)==0) publish();
    }

    void publish() {
        auto &summary=activity.summary;
        summary.counts=result.total;
        summary.times=result.times;
        if (result.targeted) summary.partialUsage=result.partialTarget();
        progress.publish(activity);
    }

    void enter(int parent, const char *name, Id id, const struct statx *expected) {
        const Volume &mount=result.volumes[index];
        // Only directory descriptors are opened. The kernel checks all path components.
        int fd=readDirectory(mount,parent,name);
        if (fd<0) {
            const int err=errno;
            issue(id,err,nullptr,err==EPERM && !mount.preservesAtime);
            return;
        }
        // The caller just appended this row. No totals include it yet.
        // Stop must not count an unverified subvolume as a live directory.
        auto discard=[&] {
            close(fd);
            result.names.resize(result.items[id].offset);
            result.items.pop_back();
        };
        if (cancel.stop_requested()) return discard();
        struct statx st{};
        if (!metadata(fd,"",st)) {
            int err=errno;
            close(fd); issue(id,err); return;
        }
        if (cancel.stop_requested()) return discard();
        if (st.stx_mnt_id!=mount.id || (expected && identity(st)!=identity(*expected))) {
            close(fd); issue(id,ESTALE); return;
        }
        if (mount.fs=="btrfs" && !result.items[id].has(Root) &&
            nestedSnapshot(fd,st,result.snapshotInfoUnavailable)) {
            if (!result.includeSnapshots) {
                ++result.perVolume[index].snapshotsExcluded;
                return discard();
            }
            result.items[id].flags|=SnapshotRoot;
        }
        if (cancel.stop_requested()) return discard();
        Stream stream(fdopendir(fd));
        if (!stream) {
            int err=errno;
            close(fd); issue(id,err); return;
        }
        // No symlinks or mount crossings are allowed below a root. Only a
        // second starting point (bind mount or home fallback) can overlap it.
        const auto key=identity(st);
        if ((result.items[id].has(Root) || roots.contains(key)) && !visitedRoots.insert(key).second) {
            ++result.aliases;
            if (result.items[id].has(Root)) result.perVolume[index].alias=true;
            result.items[id].flags|=Duplicate;
            result.items[id].bytes=0;
            return;
        }
        stack.push_back({std::move(stream),id});
    }

    void traverse(const std::string &path,int pinned=AT_FDCWD) {
        auto startRoot=[&](int parent,const char *name) {
            const Id root=result.add(path,none,index,0,Root|Directory,unknownModified,0);
            enter(parent,name,root,nullptr);
        };
        if (!result.folder.empty()) {
            DirectoryFd location;
            if (!openFolder(location,result.volumes[index],path,cancel)) return;
            startRoot(location.fd,".");
            if (stack.empty() && !cancel.stop_requested())
                throw TargetError("Cannot read this folder with access-time protection. Check permissions or try Scan as admin.");
        } else startRoot(pinned,pinned==AT_FDCWD?path.c_str():".");
        const uint64_t mount=result.volumes[index].id;
        using Clock=std::chrono::steady_clock;
        auto nextSample=Clock::time_point{};
        unsigned steps=0;
        while (!stack.empty() && !cancel.stop_requested()) {
            pacer.checkpoint();
            if (cancel.stop_requested()) break;
            if (estimate()>=nextCompact) {
                progress.enter(Progress::Compacting);
                try {
                    compact();
                    // Deep retained branches can include many ancestors.
                    if (estimate()>progress.budget*7/8) compact(true);
                } catch (const Pacer::IndexStopped &) {
                    stack.clear();
                    result.discardIndex();
                    return;
                }
                progress.enter(Progress::Walking);
                if (cancel.stop_requested()) break;
            }
            DIR *stream=stack.back().dir.get();
            Id parent=stack.back().id;
            // No extra metadata requests or full-path reconstruction, even
            // for deep trees. Slow media can take seconds to fill a batch.
            if (!(steps++&15) && Clock::now()>=nextSample) {
                nextSample=Clock::now()+std::chrono::milliseconds(500);
                const auto depth=stack.size();
                if (depth==1) activity.folder=mountName(path);
                else if (depth==2) activity.folder=shortName(result.name(parent),true);
                else {
                    std::string tail=result.name(stack[depth-2].id);
                    activity.folder=shortName(tail.append("/").append(result.name(parent)),true);
                }
                publish();
            }
            errno=0;
            auto *item=readdir(stream);
            if (cancel.stop_requested()) break;
            if (!item) {
                if (errno) issue(parent,errno);
                finishFolder(stack.back());
                stack.pop_back();
                continue;
            }
            const char *name=item->d_name;
            if (name[0]=='.' && (!name[1] || (name[1]=='.' && !name[2]))) continue;
            const int fd=dirfd(stream);
            struct statx st{};
            if (!metadata(fd,name,st)) { issue(parent,errno,name); continue; }
            if (cancel.stop_requested()) break;
            // Includes bind mounts, other subvolumes, network and virtual mounts.
            if (st.stx_mnt_id!=mount) continue;
            const bool known=(st.stx_mask&STATX_BLOCKS) && st.stx_blocks<=UINT64_MAX/512;
            const uint64_t allocated=known?st.stx_blocks*512ULL:0;
            const int64_t modified=(st.stx_mask&STATX_MTIME)?st.stx_mtime.tv_sec:unknownModified;
            if (S_ISREG(st.stx_mode)) {
                const uint64_t length=(st.stx_mask&STATX_SIZE)?st.stx_size:unknownSize;
                bool duplicate=false;
                if (st.stx_nlink>1) {
                    const auto key=identity(st);
                    duplicate=hardlinks.contains(key);
                    if (!duplicate) {
                        // Never double-count a link when the identity set is full.
                        if (hardlinks.size()>=std::max<uint64_t>(64,progress.budget/240)) {
                            issue(parent,ENOMEM,name);
                            continue;
                        }
                        hardlinks.insert(key);
                    }
                }
                if (duplicate) ++result.links;
                else {
                    stack.back().direct=addLength(stack.back().direct,known?allocated:unknownSize);
                    stack.back().directLength=addLength(stack.back().directLength,length);
                    stack.back().hasFiles=true;
                }
                const Id id=result.add(name,parent,index,allocated,duplicate?Duplicate:0,modified,length);
                if (!known) issue(id,ENODATA);
                count(id);
            } else if (S_ISDIR(st.stx_mode)) {
                const Id id=result.add(name,parent,index,allocated,Directory,modified,0);
                enter(fd,name,id,&st);
                if (id<result.items.size()) {
                    if (!known && !(result.items[id].flags&(Duplicate|Partial))) issue(id,ENODATA);
                    count(id);
                }
            } else ++result.special;
        }
        for (auto &frame:stack) {
            result.items[frame.id].flags|=Partial;
            finishFolder(frame);
        }
        stack.clear();
    }

public:
    Walker(Progress &p,std::stop_token t):progress(p),cancel(t),pacer(p,t),nextCompact(p.budget) {}
    Report run(const Inventory &inventory,bool external,const ScanTarget &fallback) {
        result.collectedRankings=true;
        result.targeted=!progress.target.all();
        result.folder=progress.target.folder;
        result.excluded=inventory.excluded;
        for (const auto &m:inventory.volumes) {
            if (!m.external || external) result.volumes.push_back(m);
            else result.excluded.push_back({m,"External off"});
        }
        result.perVolume.resize(result.volumes.size());
        if (result.volumes.size()>1) {
            result.byMount.resize(result.volumes.size());
            result.collectedByMount=true;
        }
        result.includeSnapshots=progress.includeSnapshots;
        measureSpace(result,cancel);
        activity.volumes=result.volumes.size();
        activity.summary=result.summary();
        publish();
        pacer.startWalk();
        progress.enter(Progress::Walking);
        auto watch=[this](const std::string &path) {
            struct statx st{};
            if (metadata(AT_FDCWD,path.c_str(),st) && S_ISDIR(st.stx_mode)) roots.insert(identity(st));
        };
        const Volume *homeMount=nullptr;
        DirectoryFd home;
        struct statx homeInfo{};
        for (const auto &m:result.volumes) {
            if (cancel.stop_requested()) break;
            watch(m.path);
            if (fallback.folder.empty() || MountRef(m)!=fallback.mounts.front()) continue;
            try {
                if (!openFolder(home,m,fallback.folder,cancel)) break;
                if (metadata(home.fd,"",homeInfo)) {
                    roots.insert(identity(homeInfo));
                    homeMount=&m;
                }
            } catch (const TargetError &) {
                // The optional fallback cannot cross a symlink, snapshot or mount.
            }
        }
        for (index=0; index<result.volumes.size() && !cancel.stop_requested(); ++index) {
            result.lastMount=index;
            result.perVolume[index].visited=true;
            const auto &m=result.volumes[index];
            activity.position=index+1;
            activity.mount=mountName(m.path);
            activity.folder.clear();
            publish();
            traverse(result.scanRoot(index));
            // / or /home may disallow O_NOATIME. A user's own home can still be read.
            if (!cancel.stop_requested() && homeMount==&m && result.perVolume[index].skipped &&
                !visitedRoots.contains(identity(homeInfo))) traverse(fallback.folder,home.fd);
            if (!cancel.stop_requested()) activity.completed=index+1;
        }
        result.stopped=cancel.stop_requested();
        if (result.stopped && result.items.size()>stoppedRowLimit) result.discardIndex();
        activity.folder.clear();
        activity.mount.clear();
        publish();
        return std::move(result);
    }
};

void buildTree(Report &r,Pacer &pacer) {
    // Scatter the size-sorted IDs into contiguous sibling lists. Each mount
    // has a separate root, including a home fallback on a partial mount.
    r.starts.resize(r.items.size()+r.volumes.size()+1);
    r.children.resize(r.order.size());
    r.positions.resize(r.items.size());
    auto rank=[&](Id id,Report::Ranking &scope) {
        const auto &entry=r.items[id];
        if (entry.has(Duplicate)) return;
        if (scope.independent.size()<maxRanks && r.independentDirectory(id))
            scope.independent.push_back(id);
        auto &top=entry.has(Directory)?scope.dirs:scope.files;
        if (top.size()<maxRanks) top.push_back(id);
    };
    for (size_t i=0;i<r.order.size();++i) {
        if ((i&8191)==0) pacer.indexCheckpoint();
        const auto id=r.order[i];
        ++r.starts[r.parentNode(id)];
        const auto &entry=r.items[id];
        if (entry.has(SnapshotRoot) && !entry.has(Duplicate)) r.snapshotRoots.push_back(id);
        if (!entry.missingBlocks()) {
            rank(id,entry.has(InSnapshot)?r.history:r.live);
            if (!r.byMount.empty()) rank(id,r.byMount[entry.volume].ranking(entry.has(InSnapshot),SizeMetric::Allocated));
        }
    }
    for (size_t i=1;i<r.starts.size();++i) {
        if ((i&8191)==0) pacer.indexCheckpoint();
        r.starts[i]+=r.starts[i-1];
    }
    for (size_t i=r.order.size();i>0;--i) {
        if ((i&8191)==0) pacer.indexCheckpoint();
        Id id=r.order[i-1];
        Id slot=--r.starts[r.parentNode(id)];
        r.positions[id]=slot;
        r.children[slot]=id;
    }
    if (r.canCompare()) {
        auto next=r.starts;
        r.apparentChildren.resize(r.apparentOrder.size());
        for (size_t i=0;i<r.apparentOrder.size();++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const Id id=r.apparentOrder[i];
            r.apparentChildren[next[r.parentNode(id)]++]=id;
            const auto &entry=r.items[id];
            if (entry.apparent!=unknownSize) {
                rank(id,entry.has(InSnapshot)?r.apparentHistory:r.apparentLive);
                if (!r.byMount.empty()) rank(id,r.byMount[entry.volume].ranking(entry.has(InSnapshot),SizeMetric::Apparent));
            }
        }
    }
    // Reconstruct immediate file allocations for existing helpers and
    // synthetic reports. Directory blocks and duplicate names never count.
    if (!r.collectedRankings || (!r.byMount.empty() && !r.collectedByMount)) {
        for (Id id=0;id<r.items.size();++id) {
            if (!(id&8191)) pacer.indexCheckpoint();
            const auto &e=r.items[id];
            if (!e.has(Directory) || (e.flags&(Root|Duplicate))) continue;
            uint64_t bytes=0,length=0;
            bool found=false;
            for (auto i=r.starts[id];i<r.starts[id+1];++i) {
                if (!(i&8191)) pacer.indexCheckpoint();
                const auto &child=r.items[r.children[i]];
                if (child.flags&(Directory|Duplicate)) continue;
                bytes=addLength(bytes,child.size(SizeMetric::Allocated));
                length=addLength(length,child.apparent);
                found=true;
            }
            auto record=[&](ReportStats &stats) {
                if (found && bytes!=unknownSize) stats.ranking(e.has(InSnapshot),SizeMetric::Allocated).addDirect({id,bytes});
                if (found && length!=unknownSize) stats.ranking(e.has(InSnapshot),SizeMetric::Apparent).addDirect({id,length});
            };
            if (!r.collectedRankings) record(r);
            if (!r.byMount.empty() && !r.collectedByMount) record(r.byMount[e.volume]);
        }
    }
}

}

std::vector<std::string> listFolders(const Volume &mount,const std::string &path,std::stop_token stop,
                                     const ScanTarget &home) {
    // Pin and validate the whole path, including Btrfs snapshot ancestors.
    if (stop.stop_requested()) return {};
    DirectoryFd location;
    if (!openFolder(location,mount,path,stop)) return {};
    int fd=readDirectory(mount,location.fd,".");
    if (stop.stop_requested()) {
        if (fd>=0) close(fd);
        return {};
    }
    if (fd<0 && (errno==EPERM || errno==EACCES) && path==mount.path &&
        !home.folder.empty() && home.mounts.size()==1 && home.mounts.front()==MountRef(mount)) {
        // A root-owned /home may disallow O_NOATIME. Offer the user's
        // verified home path without relaxing the guard or reading siblings.
        DirectoryFd own;
        if (!openFolder(own,mount,home.folder,stop)) return {};
        return {home.folder.substr(path=="/"?1:path.size()+1)};
    }
    if (fd<0) throw TargetError("Cannot list this folder with read-only protection.");
    Stream stream(fdopendir(fd));
    if (!stream) {
        close(fd);
        throw TargetError("Cannot read this folder.");
    }
    std::vector<std::string> names;
    ScanControl control;
    Pacer pacer(control,stop);
    while (!stop.stop_requested()) {
        errno=0;
        const auto *item=readdir(stream.get());
        if (stop.stop_requested()) return {};
        if (!item) {
            if (errno) throw TargetError("Could not finish reading this folder.");
            break;
        }
        if (item->d_type!=DT_DIR && item->d_type!=DT_UNKNOWN) continue;
        const char *name=item->d_name;
        if (!strcmp(name,".") || !strcmp(name,"..")) continue;
        pacer.checkpoint();
        if (stop.stop_requested()) return {};
        struct statx st{};
        if (!metadata(fd,name,st) || !S_ISDIR(st.stx_mode) || st.stx_mnt_id!=mount.id) continue;
        if (stop.stop_requested()) return {};
        if (mount.fs=="btrfs" && st.stx_ino==BTRFS_FIRST_FREE_OBJECTID) {
            DirectoryFd candidate;
            candidate.fd=readDirectory(mount,fd,name);
            if (stop.stop_requested()) return {};
            bool unknown=false;
            if (candidate.fd<0 || nestedSnapshot(candidate.fd,st,unknown) || unknown) continue;
        }
        names.emplace_back(name);
    }
    if (stop.stop_requested()) return {};
    return names;
}

Report collectMetadata(const Inventory &inventory,bool external,Progress &progress,std::stop_token cancel,
                       const std::string &home) {
    // Resolve against the full inventory before narrowing the selection.
    // A separately mounted home must never fall back to its parent mount.
    ScanTarget fallback;
    if (progress.target.folder.empty() && !home.empty()) {
        try {fallback=ScanTarget::forFolder(inventory,home,external);}
        catch (const TargetError &) {} // Home may be on excluded storage.
    }
    if (!progress.target.all()) {
        const auto selected=progress.target.select(inventory,external);
        return Walker(progress,cancel).run(selected,external,fallback);
    }
    return Walker(progress,cancel).run(inventory,external,fallback);
}

// The input IDs are ascending. Stable byte passes preserve that tie break
// without chasing two entries per comparison on large scans. The sibling
// buffer is still empty and will be completely filled by buildTree.
static void rankSizes(Report &r,std::vector<Id> &ids,SizeMetric metric,Pacer &pacer) {
    if (ids.size()<4096) {
        unsigned comparisons=0;
        std::sort(ids.begin(),ids.end(),[&](Id a,Id b) {
            if (!(++comparisons&8191)) pacer.indexCheckpoint();
            return r.largerFirst(a,b,metric);
        });
        return;
    }
    auto key=[&](Id id) {
        const auto size=r.items[id].size(metric);
        // Largest known size first, zero next to last, unknown last.
        return size==unknownSize?unknownSize:unknownSize-1-size;
    };
    std::array<std::array<Id,256>,8> bins{};
    for (size_t i=0;i<ids.size();++i) {
        if (!(i&8191)) pacer.indexCheckpoint();
        auto value=key(ids[i]);
        for (auto &pass:bins) {
            ++pass[value&255];
            value>>=8;
        }
    }
    r.children.resize(ids.size());
    for (unsigned byte=0;byte<bins.size();++byte) {
        auto &offset=bins[byte];
        if (std::ranges::find(offset,ids.size())!=offset.end()) continue;
        Id next=0;
        for (auto &count:offset) {
            const auto start=next;
            next+=count;
            count=start;
        }
        for (size_t i=0;i<ids.size();++i) {
            if (!(i&8191)) pacer.indexCheckpoint();
            const auto id=ids[i];
            r.children[offset[(key(id)>>(8*byte))&255]++]=id;
        }
        ids.swap(r.children);
    }
}

static void rankRows(Report &result,Pacer &pacer) {
    pacer.indexCheckpoint();
    if (result.ageReference==unknownModified) result.ageReference=std::time(nullptr);
    const bool condensed=result.condensed();
    if (!result.collectedByMount && result.volumes.size()>1) {
        result.byMount.resize(result.volumes.size());
        for (size_t i=0;i<result.byMount.size();++i)
            result.byMount[i].fileTypes.indexedOnly=result.perVolume[i].hiddenFiles!=0;
    }
    result.order.reserve(result.items.size());
    result.datedEntries=0;
    bool lengths=false;
    // Children always follow their parents. Accumulate once, in reverse.
    for (size_t n=result.items.size(); n>0; --n) {
        if ((n&8191)==0) pacer.indexCheckpoint();
        Id id=n-1;
        const auto &e=result.items[id];
        if (e.has(Root)) {
            auto &v=result.perVolume[e.volume];
            if (!e.has(Duplicate)) v.apparent=addLength(v.apparent,e.apparent);
            continue;
        }
        if (e.apparent!=unknownSize) lengths=true;
        else result.missingSizes=true;
        if (e.modified!=unknownModified) ++result.datedEntries;
        if (!(e.flags&(Directory|Duplicate))) {
            const auto band=unsigned(fileAge(e.modified,result.ageReference));
            const AgeTotal file{e.missingBlocks()?0:e.bytes,1,e.missingBlocks()};
            result.ages[e.has(InSnapshot)][band].include(file);
            if (!result.byMount.empty()) result.byMount[e.volume].ages[e.has(InSnapshot)][band].include(file);
            if (condensed) {
                auto type=unsigned(classify(result.name(id)));
                ++result.indexedFiles[e.has(InSnapshot)][type];
                if (!result.byMount.empty()) ++result.byMount[e.volume].indexedFiles[e.has(InSnapshot)][type];
            }
            if (!result.byMount.empty() && !result.collectedByMount)
                result.byMount[e.volume].fileTypes.add(result.name(id),e.bytes,e.has(InSnapshot));
        }
        result.items[e.parent].includeChild(e);
        result.order.push_back(id);
    }
    std::reverse(result.order.begin(),result.order.end());
    if (lengths) result.apparentOrder=result.order;
    rankSizes(result,result.order,SizeMetric::Allocated,pacer);
    if (lengths) {
        pacer.indexCheckpoint();
        rankSizes(result,result.apparentOrder,SizeMetric::Apparent,pacer);
    }
    buildTree(result,pacer);
}

void rankMetadata(Report &result,Progress &progress,std::stop_token cancel) {
    if (result.totalsOnly()) return;
    if (cancel.stop_requested()) {
        result.stopped=true;
        if (result.items.size()>stoppedRowLimit) return result.discardIndex();
        progress.setPaused(false);
        cancel={};
    }
    Pacer pacer(progress,cancel);
    progress.enter(Progress::Ranking);
    try {
        rankRows(result,pacer);
        if (cancel.stop_requested()) result.discardIndex();
    } catch (const Pacer::IndexStopped &) {
        result.discardIndex();
    }
}

Report scan(const Inventory &inventory,bool external,Progress &progress,std::stop_token cancel,
            const std::string &home) {
    auto result=collectMetadata(inventory,external,progress,cancel,home);
    rankMetadata(result,progress,cancel);
    return result;
}
}
