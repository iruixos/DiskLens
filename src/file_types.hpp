#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace lens {
// Stable order for the optional file totals packet shared with the helper.
enum class FileType : uint8_t {
    Video, Games, Models, Archives, Machines, DiskImages, Documents,
    Pictures, Audio, Code, Packages, Unclassified, Count
};
inline constexpr unsigned typeCount=unsigned(FileType::Count);
FileType classify(std::string_view name);

struct TypeTotal {
    uint64_t bytes=0,files=0;
    bool operator==(const TypeTotal &) const =default;
};
using TypeTotals=std::array<TypeTotal,typeCount>;
struct FileBreakdown {
    std::array<TypeTotals,2> scopes{};
    // An older helper can only supply names that survived compaction.
    bool indexedOnly=false;
    void add(std::string_view name,uint64_t bytes,bool history) {
        auto &total=scopes[history][unsigned(classify(name))];
        total.bytes+=bytes;
        ++total.files;
    }
};
}
