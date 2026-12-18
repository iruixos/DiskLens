#include "target.hpp"
#include <algorithm>
#include <charconv>
#include <limits.h>

namespace lens {
namespace {
constexpr size_t maxMounts=512;
void require(bool ok) {
    if (!ok) throw TargetError("Invalid scan target. Choose the location again.");
}
void checkPath(std::string_view path) {
    if (!path.starts_with('/') || path.size()>=PATH_MAX || path.find('\0')!=path.npos ||
        path.find("//")!=path.npos || (path.size()>1 && path.ends_with('/')) ||
        path.find("/../")!=path.npos || path.ends_with("/..") ||
        path.find("/./")!=path.npos || path.ends_with("/."))
        throw TargetError("Use an absolute folder path without . or .. components.");
}
bool contains(const std::string &base,const std::string &path) {
    return !base.empty() && (base=="/" || path==base || (path.starts_with(base) && path[base.size()]=='/'));
}
void checkExternal(const Volume &v,bool external) {
    if (v.external && !external)
        throw TargetError("This location is on an external drive. Enable external drives to select it.");
}
const Volume &containingMount(const Inventory &inventory,const std::string &path,bool external) {
    checkPath(path);
    const Volume *found=nullptr;
    for (const auto &v:inventory.volumes)
        if (contains(v.path,path) && (!found || v.path.size()>found->path.size())) found=&v;
    for (const auto &x:inventory.excluded)
        if (contains(x.mount.path,path) && (!found || x.mount.path.size()>=found->path.size())) found=nullptr;
    if (!found) throw TargetError("Choose a folder on a supported, mounted local drive.");
    checkExternal(*found,external);
    return *found;
}
}

ScanTarget ScanTarget::forFolder(const Inventory &inventory,std::string path,bool external) {
    if (path.size()>1 && path.back()=='/' && path[path.size()-2]!='/') path.pop_back();
    const auto &m=containingMount(inventory,path,external);
    return {{MountRef(m)},path==m.path?std::string():std::move(path)};
}

Inventory ScanTarget::select(const Inventory &inventory,bool external) const {
    require(!mounts.empty() && mounts.size()<=maxMounts);
    if (!folder.empty()) {
        require(mounts.size()==1);
        auto &m=containingMount(inventory,folder,external);
        if (folder==m.path || MountRef(m)!=mounts.front())
            throw TargetError("The folder's mount has changed. Choose the location again.");
    }
    Inventory selected;
    // Keep discovery order for alias suppression and reject incomplete sets.
    for (const auto &v:inventory.volumes) {
        if (std::find(mounts.begin(),mounts.end(),MountRef(v))==mounts.end()) continue;
        checkExternal(v,external);
        selected.volumes.push_back(v);
    }
    if (selected.volumes.size()!=mounts.size())
        throw TargetError("A selected mount changed or disconnected. Choose the location again.");
    return selected;
}

// Older helpers classify only the Btrfs source device. Do not send them a
// request that might silently include an excluded filesystem.
bool ScanTarget::needsPoolAwareHelper(const Inventory &inventory,bool external) const {
    auto selected=[&](const Volume &v) {
        return all() || std::find(mounts.begin(),mounts.end(),MountRef(v))!=mounts.end();
    };
    for (const auto &x:inventory.excluded)
        if (x.mount.fs=="btrfs" && selected(x.mount)) return true;
    if (!external) for (const auto &v:inventory.volumes)
        if (v.fs=="btrfs" && v.multipleDevices && v.external && selected(v)) return true;
    return false;
}

// NUL-separated fields preserve Linux path bytes, including non-UTF-8 names.
std::string ScanTarget::encode() const {
    require(!mounts.empty() && mounts.size()<=maxMounts);
    std::string bytes;
    auto add=[&](const std::string &s){
        require(s.find('\0')==s.npos && s.size()+bytes.size()<maxBytes);
        bytes+=s;
        bytes+='\0';
    };
    add(folder);
    for (auto &m:mounts) {
        add(std::to_string(m.id));add(m.path);add(m.source);add(m.root);add(m.fs);
    }
    return bytes;
}

ScanTarget ScanTarget::decode(std::string_view bytes) {
    require(bytes.size()<=maxBytes);
    auto field=[&]{
        const auto len=bytes.find('\0');
        require(len!=bytes.npos);
        std::string value(bytes.substr(0,len));
        bytes.remove_prefix(len+1);
        return value;
    };
    ScanTarget target;
    target.folder=field();
    if (!target.folder.empty()) checkPath(target.folder);
    while (!bytes.empty()) {
        require(target.mounts.size()<maxMounts);
        Volume v{};
        const auto number=field();
        const auto end=number.data()+number.size();
        auto [last,ec]=std::from_chars(number.data(),end,v.id);
        require(ec==std::errc() && last==end && v.id);
        v.path=field();v.source=field();v.root=field();v.fs=field();
        checkPath(v.path);
        target.mounts.emplace_back(v);
    }
    require(!target.mounts.empty() && (target.folder.empty() || target.mounts.size()==1));
    return target;
}
}
