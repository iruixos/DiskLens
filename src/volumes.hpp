#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lens {
struct Volume {
    uint64_t id;
    std::string path, source, fs, root;
    bool external = false;
    bool preservesAtime = false;
    std::string format{};
    std::string drive{}, label{};
    std::string blockDevice{}; // Canonical block device, shared by subvolumes of a Btrfs pool.
    // Optional local kernel metadata. Absent fields are unknown.
    struct Hardware {
        std::string model, medium, partitions;
        bool encrypted=false;
    } hardware{};
    bool multipleDevices=false; // Local discovery only, outside the helper wire format.
};

struct ExcludedMount {
    Volume mount;
    std::string reason;
};

struct Inventory {
    std::vector<Volume> volumes;
    unsigned unidentified = 0;
    std::vector<ExcludedMount> excluded{};
};

Inventory discover(const std::string &mountinfo = "/proc/self/mountinfo",
                   const std::string &sys = "/sys", const std::string &udev = "/run/udev/data");
}
