#pragma once
#include "volumes.hpp"
#include <stdexcept>
#include <string_view>

namespace lens {
struct TargetError : std::runtime_error {using std::runtime_error::runtime_error;};

// A selection is a set of expected mounts. Only the scanner's own inventory
// determines which devices are external and which mount flags are safe.
struct MountRef {
    uint64_t id;
    std::string path,source,root,fs;
    explicit MountRef(const Volume &v):id(v.id),path(v.path),source(v.source),root(v.root),fs(v.fs){}
    bool operator==(const MountRef &) const=default;
};

struct ScanTarget {
    std::vector<MountRef> mounts;
    std::string folder;
    bool all() const {return mounts.empty() && folder.empty();}
    bool operator==(const ScanTarget &) const=default;
    static ScanTarget forFolder(const Inventory &,std::string path,bool external);
    Inventory select(const Inventory &,bool external) const;
    bool needsPoolAwareHelper(const Inventory &,bool external) const;
    // Only ScanTarget requests carry a payload. Empty or corrupt requests
    // must never turn into a scan of all drives.
    static constexpr size_t maxBytes=128*1024;
    std::string encode() const;
    static ScanTarget decode(std::string_view bytes);
};
}
