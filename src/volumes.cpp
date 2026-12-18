#include "volumes.hpp"
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <unistd.h>

namespace lens {
namespace {
namespace fs = std::filesystem;
using std::string;
using Paths = std::unordered_map<string,fs::path>;
enum class Device { Internal, External, Unknown, Excluded };

string line(const fs::path &file) {
    string value;
    std::getline(std::ifstream(file), value);
    return value;
}

string unescape(const string &s) {
    string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size()) {
            string octal = s.substr(i + 1, 3);
            if (octal == "040" || octal == "011" || octal == "012" || octal == "134") {
                out += static_cast<char>(std::stoi(octal, nullptr, 8));
                i += 3;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

bool option(const string &options, const string &flag) {
    return ("," + options + ",").find("," + flag + ",") != string::npos;
}

bool hasBus(const fs::path &device, const string &prefix) {
    for (const auto &part : device)
        if (part.string().starts_with(prefix)) return true;
    return false;
}

string formatLabel(const string &fsType,const fs::path &device,const fs::path &udev) {
    if (fsType=="ntfs3") return "NTFS (ntfs3)";
    if (fsType=="ntfs") return "NTFS";
    if (fsType=="fuse.ntfs-3g" || fsType=="ntfs-3g") return "NTFS (NTFS-3G)";
    if (fsType=="exfat" || fsType=="fuse.exfat") return "exFAT";
    if (fsType=="btrfs") return "Btrfs";
    if (fsType=="hfsplus") return "HFS+";
    if (fsType=="xfs") return "XFS";
    if (fsType=="f2fs") return "F2FS";
    if (fsType=="fat32") return "FAT32";
    if (fsType!="vfat" && fsType!="msdos" && fsType!="fat" && fsType!="fuseblk") return fsType;

    // vfat covers several FAT versions. fuseblk can represent NTFS-3G,
    // exFAT, or another driver. Use existing udev data, never probe a disk.
    std::ifstream props(udev/("b"+line(device/"dev")));
    string prop;
    while (std::getline(props,prop)) {
        if (fsType=="fuseblk") {
            if (prop=="E:ID_FS_TYPE=ntfs") return "NTFS (FUSE)";
            if (prop=="E:ID_FS_TYPE=exfat") return "exFAT (FUSE)";
        } else if (prop=="E:ID_FS_VERSION=FAT32" || prop=="E:ID_FS_VERSION=FAT16" ||
                   prop=="E:ID_FS_VERSION=FAT12") return prop.substr(prop.find('=')+1);
    }
    return fsType=="fuseblk"?"FUSE block device":"FAT ("+fsType+")";
}

string volumeLabel(const fs::path &device, const fs::path &udev) {
    std::ifstream properties(udev/("b"+line(device/"dev")));
    string prop,label;
    while (std::getline(properties,prop)) {
        if (prop.starts_with("E:ID_FS_LABEL=")) label=prop.substr(prop.find('=')+1);
        if (!prop.starts_with("E:ID_FS_LABEL_ENC=")) continue;
        string decoded;
        for (size_t i=prop.find('=')+1;i<prop.size();++i) {
            if (i+3<prop.size() && prop.compare(i,2,"\\x")==0) {
                unsigned value=0;
                const char *digits=prop.data()+i+2;
                auto result=std::from_chars(digits,digits+2,value,16);
                if (result.ptr==digits+2 && value) {
                    decoded+=static_cast<char>(value);
                    i+=3;
                    continue;
                }
            }
            decoded+=prop[i];
        }
        return decoded;
    }
    return label;
}

Device classify(fs::path device, const fs::path &udev, std::set<string> &disks,
                Volume::Hardware *details, unsigned depth = 0) {
    if (depth > 16) return Device::Unknown;
    std::error_code ec;
    device = fs::canonical(device, ec);
    if (ec) return Device::Unknown;
    if (fs::exists(device/"partition", ec)) {
        if (details) {
            if (!details->partitions.empty()) details->partitions+=" + ";
            details->partitions+=device.filename().string();
        }
        device = device.parent_path();
    }
    const auto name = device.filename().string();
    if (name.starts_with("loop") || name.starts_with("zram") || name.starts_with("ram") ||
        name.starts_with("nbd") || name.starts_with("rbd") || name.starts_with("sr") ||
        hasBus(device, "iscsi")) return Device::Excluded;

    // Follow dm-crypt, LVM and RAID to the disks behind the virtual device.
    if (details && name.starts_with("dm-") && line(device/"dm/uuid").starts_with("CRYPT-"))
        details->encrypted=true;
    bool stacked = false, external = false;
    fs::directory_iterator child(device/"slaves", ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return Device::Unknown;
    for (; child != fs::directory_iterator(); child.increment(ec)) {
        if (ec) return Device::Unknown;
        auto kind = classify(child->path(), udev, disks, details, depth+1);
        if (kind == Device::Unknown || kind == Device::Excluded) return kind;
        external |= kind == Device::External;
        stacked = true;
    }
    if (ec && ec != std::errc::no_such_file_or_directory) return Device::Unknown;
    if (stacked) return external ? Device::External : Device::Internal;
    if (name.starts_with("dm-") || name.starts_with("md")) return Device::Unknown;
    disks.insert(name);
    if (details && disks.size()==1) {
        details->model=line(device/"device/model");
        details->model.erase(details->model.find_last_not_of(" \t\r")+1);
        const auto rotational=line(device/"queue/rotational");
        if (rotational=="1") details->medium="HDD";
        else if (rotational=="0") details->medium=name.starts_with("nvme")?"NVMe SSD":"Solid state";
    } else if (details) {
        // A stacked device can span drives with different models and media.
        details->model.clear();
        details->medium.clear();
    }
    const auto removable = line(device/"removable");
    if (removable == "1" || hasBus(device, "usb") || hasBus(device, "thunderbolt") ||
        hasBus(device, "firewire") || line(device/"device/type") == "SD")
        return Device::External;
    std::ifstream properties(udev / ("b" + line(device/"dev")));
    string entry;
    while (std::getline(properties, entry)) {
        if (entry == "E:ID_BUS=usb" || entry == "E:ID_BUS=ieee1394" ||
            entry == "E:ID_DRIVE_EXTERNAL=1" || entry == "E:ID_DRIVE_FLASH_SD=1" ||
            entry == "E:ID_DRIVE_THUMB=1" || entry == "E:ID_DRIVE_EJECTABLE=1" ||
            (entry.starts_with("E:ID_PATH=") && entry.find("-usb-") != string::npos))
            return Device::External;
    }
    // PCIe devices attached through a removable Thunderbolt/USB4 bridge.
    for (auto p = device.parent_path(); p != p.root_path() && p.filename() != "devices"; p=p.parent_path())
        if (line(p/"removable") == "removable" || line(p/"untrusted") == "1")
            return Device::External;
    const auto transport = line(device/"device/transport");
    if (transport == "tcp" || transport == "rdma" || transport == "fc") return Device::Excluded;
    return removable == "0" ? Device::Internal : Device::Unknown;
}

struct Pool {
    Device kind=Device::Internal;
    std::set<string> disks;
    Volume::Hardware hardware;
    string first;
    size_t count=0;
};
using Pools=std::unordered_map<string,std::shared_ptr<Pool>>;

// The device printed in mountinfo is just one member, even on a mirror.
// Work only with the kernel's active membership, never an on-disk probe.
// A degraded pool may have no link for a missing member at all.
bool completePool(const fs::path &path,size_t count) {
    std::error_code ec;
    fs::directory_iterator info(path/"devinfo",ec);
    if (ec==std::errc::no_such_file_or_directory) return true; // Older sysfs layouts.
    size_t present=0;
    for (;info!=fs::directory_iterator();info.increment(ec)) {
        if (ec || line(info->path()/"missing")!="0") return false;
        ++present;
    }
    return !ec && present==count;
}

Pools btrfsPools(const fs::path &sys,const fs::path &udev,bool details) {
    Pools pools;
    std::error_code ec;
    for (fs::directory_iterator dir(sys/"fs/btrfs",ec);dir!=fs::directory_iterator();dir.increment(ec)) {
        if (ec) return {};
        std::error_code error;
        auto pool=std::make_shared<Pool>();
        for (fs::directory_iterator member(dir->path()/"devices",error);
             member!=fs::directory_iterator();member.increment(error)) {
            const auto name=member->path().filename().string();
            ++pool->count;
            if (pool->first.empty() || name<pool->first) pool->first=name;
            auto [previous,unique]=pools.emplace(name,pool);
            if (!unique) previous->second->kind=Device::Unknown;
            std::error_code match;
            if (!unique || !fs::equivalent(sys/"class/block"/name,member->path(),match)) {
                pool->kind=Device::Unknown;
                continue;
            }
            auto kind=classify(member->path(),udev,pool->disks,details?&pool->hardware:nullptr);
            if (kind==Device::Unknown || kind==Device::Excluded) pool->kind=Device::Unknown;
            else if (kind==Device::External && pool->kind==Device::Internal) pool->kind=Device::External;
        }
        if (error || !completePool(dir->path(),pool->count)) pool->kind=Device::Unknown;
    }
    if (ec) return {};
    return pools;
}
}

Inventory discover(const string &mountinfo, const string &sys, const string &udev) {
    std::ifstream mounts(mountinfo);
    if (!mounts) throw std::runtime_error("Could not read the list of mounted filesystems.");
    Paths devices;
    const fs::path blocks = fs::path(sys)/"class/block";
    for (const auto &entry : fs::directory_iterator(blocks)) {
        auto dev = entry.path();
        const string number = line(dev/"dev");
        devices[number] = dev;
        devices["/dev/" + dev.filename().string()] = dev;
        if (auto name=line(dev/"dm/name"); !name.empty()) devices["/dev/mapper/" + name] = dev;
        std::ifstream props(fs::path(udev) / ("b" + number));
        string prop;
        while (std::getline(props, prop))
            if (prop.starts_with("S:")) devices["/dev/" + prop.substr(2)] = dev;
    }
    Inventory result;
    const auto pools=btrfsPools(sys,udev,geteuid()!=0);
    static const std::unordered_set<string> local = {
        "btrfs","ext2","ext3","ext4","xfs","vfat","fat","fat32","msdos","exfat","fuse.exfat",
        "ntfs","ntfs3","ntfs-3g","fuse.ntfs-3g","fuseblk","f2fs","jfs","hfs","hfsplus",
        "nilfs2","bcachefs","reiserfs","udf","erofs","squashfs"
    };
    static const std::unordered_set<string> remote = {
        "nfs","nfs4","cifs","smb3","fuse.sshfs","fuse.rclone","ceph","davfs","fuse.glusterfs"
    };
    string text;
    while (std::getline(mounts, text)) {
        const auto sep = text.find(" - ");
        if (sep == string::npos) continue;
        std::istringstream head(text.substr(0, sep)), tail(text.substr(sep+3));
        Volume v{};
        string parent, number, options;
        if (!(head >> v.id >> parent >> number >> v.root >> v.path >> options) ||
            !(tail >> v.fs >> v.source)) continue;
        if (remote.contains(v.fs)) {
            // Inventory only. Never probe a remote path or display its credentials.
            v.path=unescape(v.path);
            v.drive="Network";
            v.source.clear();
            result.excluded.push_back({v,"Excluded"});
            continue;
        }
        if (!local.contains(v.fs)) continue;
        v.root = unescape(v.root);
        v.path = unescape(v.path);
        v.source = unescape(v.source);
        if (v.path.empty() || v.path[0]!='/') continue;
        auto dev = devices.find(number);
        // Btrfs reports an anonymous virtual device number for a subvolume.
        if (dev == devices.end() && v.source.starts_with("/dev/")) dev=devices.find(v.source);
        std::set<string> disks;
        // Display metadata is local to the desktop. The root scanner never
        // needs the extra sysfs reads and has no protocol fields for them.
        auto details=geteuid()==0?nullptr:&v.hardware;
        auto kind=Device::Unknown;
        if (dev!=devices.end()) {
            v.blockDevice=dev->second.filename().string();
            if (v.fs=="btrfs") {
                if (auto it=pools.find(v.blockDevice);it!=pools.end()) {
                    const auto &pool=*it->second;
                    kind=pool.kind;
                    disks=pool.disks;
                    v.hardware=pool.hardware;
                    // Subvolumes reached via different members share capacity.
                    v.blockDevice=pool.first;
                    v.multipleDevices=pool.count>1;
                }
            } else kind=classify(dev->second,udev,disks,details);
        }
        if (kind == Device::Excluded) continue;
        if (kind == Device::Unknown) {
            ++result.unidentified;
            v.drive="Unknown";
            result.excluded.push_back({v,v.fs=="btrfs"?"Btrfs members unavailable":"Unclassified"});
            continue;
        }
        for (const auto &disk:disks) {
            if (!v.drive.empty()) v.drive+=" + ";
            v.drive+=disk;
        }
        v.label=volumeLabel(dev->second,udev);
        v.external = kind == Device::External;
        v.format = formatLabel(v.fs,dev->second,udev);
        v.preservesAtime = option(options,"noatime") || option(options,"nodiratime") || option(options,"ro");
        result.volumes.push_back(std::move(v));
    }
    // Prefer the original location to a second bind mount of a subtree.
    std::stable_sort(result.volumes.begin(), result.volumes.end(), [](const auto &a, const auto &b) {
        if (a.root.size() != b.root.size()) return a.root.size()<b.root.size();
        return a.path.size()<b.path.size();
    });
    return result;
}
}
