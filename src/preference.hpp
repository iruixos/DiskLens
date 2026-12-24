#pragma once
#include "workload.hpp"
#include <array>

namespace lens {
// Stable indices in the optional theme record. Append new themes before Count.
enum class Theme { Dark, Terminal, Glacier, Solar, Ultraviolet, Contrast, Light,
                   Atlas, Aurora, Graphite, SeaGlass, Developer, Skyline, Count };
inline constexpr unsigned defaultHighlight=0xffc53d;

enum class Indicator { Classic, Circular, Pyramid, DiskStack };
struct IndicatorOption { const char *id, *title; };
inline constexpr std::array indicators={
    IndicatorOption{"classic","Classic bar"},
    IndicatorOption{"circular","Circular"},
    IndicatorOption{"pyramid","Pyramid (experimental)"},
    IndicatorOption{"disk-stack","Disk Stack (experimental)"}
};

struct SizeFormat {
    bool decimal=false;
    int precision=-1; // automatic, or 0..2 decimal places for units larger than bytes
    bool operator==(const SizeFormat &) const=default;
};

// Only explicitly chosen preferences belong here. Targets, filenames,
// history, admin mode, external drives and snapshots are always session data.
struct Settings {
    static constexpr std::array scales={80,90,100,110,125,150};
    static constexpr std::array limits={5,10,20};
    Indicator indicator=Indicator::Circular;
    Theme theme=Theme::Dark;
    unsigned highlight=defaultHighlight; // RGB, used only by The Developer
    ScanProfile profile;
    SizeFormat sizes;
    int scale=100,rankCount=5,landingTab=0;
    bool percentages=true,reducedMotion=false;
    bool protectSleep=true,protectShutdown=true;
    bool hideFolders=false,remember=true;
    bool operator==(const Settings &) const=default;
};

// Only the desktop app opens its own settings file, before applying Landlock.
class Preferences {
    int fd=-1;
public:
    Preferences();
    ~Preferences();
    Preferences(const Preferences &)=delete;
    Preferences &operator=(const Preferences &)=delete;
    Settings load() const;
    bool writable() const;
    bool save(const Settings &before,const Settings &after,bool explicitAnimation=false);
};

// Call before constructing QApplication. Preserve any existing desktop scaling.
void applyScale(int percent);
}
