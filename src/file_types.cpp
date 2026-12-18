#include "file_types.hpp"
#include <algorithm>

namespace lens {
namespace {
using enum FileType;
struct Suffix { std::string_view text; FileType type; };
constexpr auto suffixes=[]{
    auto list=std::to_array<Suffix>({
        {"mkv",Video},{"mp4",Video},{"webm",Video},{"mov",Video},{"avi",Video},
        {"m4v",Video},{"mpg",Video},{"mpeg",Video},{"wmv",Video},{"flv",Video},
        {"m2ts",Video},{"ogv",Video},{"3gp",Video},
        {"pak",Games},{"vpk",Games},{"bundle",Games},{"bsa",Games},{"ba2",Games},
        {"safetensors",Models},{"gguf",Models},{"onnx",Models},{"tflite",Models},
        {"ggml",Models},{"mlmodel",Models},
        {"zip",Archives},{"7z",Archives},{"tar",Archives},{"zst",Archives},
        {"gz",Archives},{"tgz",Archives},{"bz2",Archives},{"xz",Archives},{"rar",Archives},
        {"lz",Archives},{"lz4",Archives},{"lzma",Archives},{"txz",Archives},
        {"tbz2",Archives},{"cab",Archives},{"cpio",Archives},{"tar.zst",Archives},
        {"tar.gz",Archives},{"tar.xz",Archives},{"tar.bz2",Archives},
        {"qcow2",Machines},{"qcow",Machines},{"vmdk",Machines},{"vdi",Machines},
        {"vhd",Machines},{"vhdx",Machines},{"ova",Machines},
        {"iso",DiskImages},{"img",DiskImages},{"dmg",DiskImages},{"squashfs",DiskImages},
        {"img.xz",DiskImages},{"img.gz",DiskImages},{"img.zst",DiskImages},
        {"iso.xz",DiskImages},{"iso.gz",DiskImages},{"iso.zst",DiskImages},
        {"pdf",Documents},{"odt",Documents},{"docx",Documents},{"doc",Documents},
        {"ods",Documents},{"xls",Documents},{"xlsx",Documents},{"odp",Documents},
        {"ppt",Documents},{"pptx",Documents},{"rtf",Documents},{"txt",Documents},
        {"md",Documents},{"epub",Documents},{"csv",Documents},{"pages",Documents},
        {"jpg",Pictures},{"jpeg",Pictures},{"png",Pictures},{"gif",Pictures},
        {"svg",Pictures},{"svgz",Pictures},{"webp",Pictures},{"avif",Pictures},
        {"heic",Pictures},{"heif",Pictures},{"tiff",Pictures},{"tif",Pictures},
        {"bmp",Pictures},{"jxl",Pictures},{"dng",Pictures},{"cr2",Pictures},
        {"nef",Pictures},{"arw",Pictures},{"psd",Pictures},{"xcf",Pictures},{"kra",Pictures},
        {"mp3",Audio},{"wav",Audio},{"flac",Audio},{"aac",Audio},{"m4a",Audio},
        {"opus",Audio},{"ogg",Audio},{"oga",Audio},{"wma",Audio},{"aiff",Audio},
        {"alac",Audio},{"m4b",Audio},{"mid",Audio},
        {"c",Code},{"h",Code},{"cc",Code},{"cpp",Code},{"hpp",Code},{"cxx",Code},
        {"py",Code},{"js",Code},{"jsx",Code},{"tsx",Code},{"rs",Code},{"go",Code},
        {"java",Code},{"kt",Code},{"cs",Code},{"rb",Code},{"php",Code},{"sh",Code},
        {"swift",Code},{"css",Code},{"html",Code},{"qml",Code},{"lua",Code},
        {"deb",Packages},{"rpm",Packages},{"appimage",Packages},{"flatpak",Packages},
        {"apk",Packages},{"msi",Packages},{"whl",Packages},{"pkg.tar",Packages},
        {"pkg.tar.zst",Packages},{"pkg.tar.xz",Packages},{"pkg.tar.gz",Packages}
    });
    std::ranges::sort(list,{},&Suffix::text);
    return list;
}();
constexpr size_t longest=[]{
    size_t length=0;
    for (auto s:suffixes) length=std::max(length,s.text.size());
    return length;
}();
}

FileType classify(std::string_view name) {
    // Bound work for long names. Fold ASCII only, even for non-UTF-8 paths.
    // A leading dot by itself starts a hidden name, not an extension.
    if (name.size()<3 || name.back()=='.') return Unclassified;
    char tail[longest+1];
    size_t start=sizeof(tail);
    for (size_t i=name.size()-1;i && start;--i) {
        const char c=name[i];
        tail[--start]=c>='A' && c<='Z'?char(c+('a'-'A')):c;
    }
    std::string_view text(tail+start,sizeof(tail)-start);
    for (auto dot=text.find('.');dot!=text.npos;dot=text.find('.')) {
        text.remove_prefix(dot+1);
        const auto it=std::ranges::lower_bound(suffixes,text,{},&Suffix::text);
        if (it!=suffixes.end() && it->text==text) return it->type;
    }
    // Ambiguous suffixes such as .dat, .bin and .ts stay unclassified.
    return Unclassified;
}
}
