#include "preference.hpp"
#include <QByteArray>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace lens {
namespace {
constexpr char filename[]="iruixos-disklens.conf";
constexpr std::string_view classic="DiskLens.circular=0\n";
constexpr std::string_view circularDial="DiskLens.circular=1\n";
// Keep both legacy choices byte-for-byte and all following offsets fixed.
// A distinct key keeps malformed legacy booleans invalid.
constexpr std::array indicatorRecords={classic,circularDial,
    std::string_view("DiskLens.progress=P\n"),std::string_view("DiskLens.progress=D\n")};
static_assert(indicatorRecords.size()==indicators.size());
static_assert(std::ranges::all_of(indicatorRecords,[](auto s){return s.size()==classic.size();}));
// The two original records stay at their original offsets. Append each
// fixed-length extension only on explicit changes that need it.
constexpr std::string_view prefix="DiskLens.scan.v1=";
constexpr std::string_view modes="EBPC";
constexpr auto scanEnd=classic.size()+prefix.size()+std::string_view("B,15,12\n").size();
constexpr std::string_view uiPrefix="DiskLens.ui.v1=";
// Scale, rank count, tab, decimal units, precision, percentages, reduced
// motion, sleep, shutdown, hide folder names, remember settings.
constexpr auto uiEnd=scanEnd+uiPrefix.size()+std::string_view("100,05,0,0,A,1,0,1,1,0,1\n").size();
constexpr std::string_view themePrefix="DiskLens.theme.v1=";
constexpr auto themeEnd=uiEnd+themePrefix.size()+2; // one digit and a newline
// Keep the original length and offsets, even when returning to a legacy
// theme. Earlier builds leave an unrecognised record untouched.
constexpr std::string_view extended="DL.theme.2=";
constexpr std::string_view themeKeys="0123456AUGSDK";
constexpr std::string_view hex="0123456789abcdef";
static_assert(extended.size()+std::string_view("D,ffc440\n").size()==themeEnd-uiEnd);
static_assert(themeKeys.size()==size_t(Theme::Count));
constexpr std::string_view precisions="A012";

struct Record {
    Settings values;
    size_t length;
};

bool privateFile(const struct stat &s) {
    return S_ISREG(s.st_mode) && s.st_uid==getuid() && s.st_nlink==1 &&
           !(s.st_mode & (S_IWGRP|S_IWOTH)) &&
           (s.st_size==off_t(classic.size()) || s.st_size==off_t(scanEnd) ||
            s.st_size==off_t(uiEnd) || s.st_size==off_t(themeEnd));
}

bool valid(const Settings &v) {
    return size_t(v.indicator)<indicators.size() && v.theme>=Theme::Dark && v.theme<Theme::Count &&
        v.highlight<=0xffffff &&
        size_t(v.profile.mode)<modes.size() && v.profile.custom.valid() &&
        std::ranges::find(Settings::scales,v.scale)!=Settings::scales.end() &&
        std::ranges::find(Settings::limits,v.rankCount)!=Settings::limits.end() &&
        v.landingTab>=0 && v.landingTab<6 && v.sizes.precision>=-1 && v.sizes.precision<=2;
}

std::string encode(const Settings &v,size_t length) {
    // Opt-out records always use the original zero marker, independent of
    // the current default. Loading one uses fresh settings for this session.
    std::string record(v.remember?indicatorRecords[size_t(v.indicator)]:classic);
    auto pair=[](unsigned n){return std::string{char('0'+n/10),char('0'+n%10)};};
    if (length>=scanEnd)
        record+=std::string(prefix)+modes[v.profile.mode]+','+pair(v.profile.custom.niceLevel)+','+
                pair(v.profile.custom.breakMs)+'\n';
    if (length>=uiEnd) {
        record+=std::string(uiPrefix)+char('0'+v.scale/100)+pair(v.scale%100)+','+pair(v.rankCount)+','+
                char('0'+v.landingTab)+','+char('0'+v.sizes.decimal)+','+precisions[1+v.sizes.precision];
        for (bool flag:{v.percentages,v.reducedMotion,v.protectSleep,v.protectShutdown,v.hideFolders,v.remember}) {
            record+=',';
            record+=flag?'1':'0';
        }
        record+='\n';
    }
    if (length==themeEnd) {
        const char key=themeKeys[size_t(v.theme)];
        if (v.theme<=Theme::Light && v.highlight==defaultHighlight)
            record+=std::string(themePrefix)+key+'\n';
        else {
            record+=std::string(extended)+key+',';
            for (int shift=20;shift>=0;shift-=4) record+=hex[(v.highlight>>shift)&15];
            record+='\n';
        }
    }
    return record;
}

// Check the exact canonical bytes as well as field ranges. Never truncate,
// replace, or "repair" a file we cannot identify as our own.
std::optional<Record> readChoice(int fd) {
    struct stat s{};
    char bytes[themeEnd];
    if (fd<0 || fstat(fd,&s) || !privateFile(s) ||
        pread(fd,bytes,sizeof(bytes),0)!=s.st_size) return {};
    const std::string_view raw(bytes,s.st_size);
    Settings v;
    const auto record=std::ranges::find(indicatorRecords,raw.substr(0,classic.size()));
    if (record==indicatorRecords.end()) return {};
    v.indicator=Indicator(record-indicatorRecords.begin());
    auto number=[](std::string_view text,int i){return (text[i]-'0')*10+text[i+1]-'0';};
    if (raw.size()>=scanEnd) {
        const auto scan=raw.substr(classic.size()+prefix.size());
        const auto mode=modes.find(scan[0]);
        if (mode==modes.npos) return {};
        v.profile={static_cast<ScanProfile::Mode>(mode),{unsigned(number(scan,2)),unsigned(number(scan,5))}};
    }
    if (raw.size()>=uiEnd) {
        const auto ui=raw.substr(scanEnd+uiPrefix.size());
        const auto precision=precisions.find(ui[11]);
        if (precision==precisions.npos) return {};
        v.scale=(ui[0]-'0')*100+number(ui,1);
        v.rankCount=number(ui,4);
        v.landingTab=ui[7]-'0';
        v.sizes={ui[9]=='1',int(precision)-1};
        v.percentages=ui[13]=='1';
        v.reducedMotion=ui[15]=='1';
        v.protectSleep=ui[17]=='1';
        v.protectShutdown=ui[19]=='1';
        v.hideFolders=ui[21]=='1';
        v.remember=ui[23]=='1';
        if (raw.size()==themeEnd) {
            const auto extra=raw.substr(uiEnd);
            if (extra.starts_with(extended)) {
                const auto index=themeKeys.find(extra[extended.size()]);
                if (index==themeKeys.npos) return {};
                v.theme=Theme(index);
                v.highlight=0;
                for (char digit:extra.substr(extended.size()+2,6)) {
                    const auto nibble=hex.find(digit);
                    if (nibble==hex.npos) return {};
                    v.highlight=v.highlight*16+unsigned(nibble);
                }
            } else {
                const char key=raw[themeEnd-2];
                if (key<'0' || key>'6') return {};
                v.theme=Theme(key-'0');
            }
        }
        if (!v.remember) {
            v=Settings{};
            v.remember=false;
        }
    }
    if (!valid(v) || encode(v,raw.size())!=raw) return {};
    return Record{v,raw.size()};
}

int openPreference(int dir) {
    struct stat s{};
    if (fstat(dir,&s) || s.st_uid!=getuid() || (s.st_mode & (S_IWGRP|S_IWOTH))) return -1;
    constexpr int flags=O_NOFOLLOW|O_CLOEXEC|O_NOATIME|O_NONBLOCK|O_NOCTTY;
    int fd=openat(dir,filename,flags|O_RDWR|O_CREAT|O_EXCL,0600);
    if (fd>=0) {
        const auto initial=encode(Settings{},classic.size());
        if (write(fd,initial.data(),initial.size())==ssize_t(initial.size())) return fd;
        close(fd);
        return -1;
    }
    if (fstatat(dir,filename,&s,AT_SYMLINK_NOFOLLOW) || !privateFile(s)) return -1;
    fd=openat(dir,filename,flags|O_RDWR);
    if (fd<0) fd=openat(dir,filename,flags|O_RDONLY);
    if (fd>=0 && !readChoice(fd)) {
        close(fd);
        return -1;
    }
    return fd;
}
}
Preferences::Preferences() {
    if (!getuid() || geteuid()!=getuid()) return;
    const char *xdg=std::getenv("XDG_CONFIG_HOME"), *home=std::getenv("HOME");
    std::string path;
    if (xdg && *xdg=='/') path=xdg;
    else if (home && *home=='/') path=std::string(home)+"/.config";
    else return;
    constexpr int flags=O_PATH|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW;
    int dir=open(path.c_str(),flags);
    if (dir<0 && errno==ENOENT) {
        if (mkdir(path.c_str(),0700) && errno!=EEXIST) return;
        dir=open(path.c_str(),flags);
    }
    if (dir<0) return;
    fd=openPreference(dir);
    close(dir);
}

Preferences::~Preferences() {
    if (fd>=0) close(fd);
}

Settings Preferences::load() const {
    auto current=readChoice(fd);
    return current?current->values:Settings{};
}

bool Preferences::writable() const {
    const int flags=fcntl(fd,F_GETFL);
    return flags>=0 && (flags&O_ACCMODE)==O_RDWR && readChoice(fd).has_value();
}

bool Preferences::save(const Settings &before,const Settings &after,bool explicitAnimation) {
    if (!before.remember && !after.remember) return true;
    auto current=readChoice(fd);
    if (!current || !valid(after)) return false;
    auto stored=current->values;
    if (!after.remember) {
        // Reset the existing records in place. Retain only the opt-out.
        stored=Settings{};
        stored.remember=false;
    } else {
        // Do not silently opt back in if storage was disabled in another window.
        if (!stored.remember && before.remember) return false;
        // Preserve one-launch --progress overrides and unrelated quick changes.
        if (!before.remember) {
            stored=after;
            if (!explicitAnimation && before.indicator==after.indicator) stored.indicator=current->values.indicator;
        }
        else {
            if (explicitAnimation || before.indicator!=after.indicator) stored.indicator=after.indicator;
            if (before.profile!=after.profile) stored.profile=after.profile;
            if (before.theme!=after.theme) stored.theme=after.theme;
            if (before.highlight!=after.highlight) stored.highlight=after.highlight;
            if (before.rankCount!=after.rankCount) stored.rankCount=after.rankCount;
            if (before.landingTab!=after.landingTab) stored.landingTab=after.landingTab;
            if (before.sizes!=after.sizes) stored.sizes=after.sizes;
            if (before.scale!=after.scale) stored.scale=after.scale;
            if (before.percentages!=after.percentages) stored.percentages=after.percentages;
            if (before.reducedMotion!=after.reducedMotion) stored.reducedMotion=after.reducedMotion;
            if (before.protectSleep!=after.protectSleep) stored.protectSleep=after.protectSleep;
            if (before.protectShutdown!=after.protectShutdown) stored.protectShutdown=after.protectShutdown;
            if (before.hideFolders!=after.hideFolders) stored.hideFolders=after.hideFolders;
        }
    }
    if (stored==current->values) return true;
    size_t length=current->length;
    Settings legacy;
    legacy.indicator=stored.indicator;
    legacy.profile=stored.profile;
    if (stored.theme!=Theme::Dark || stored.highlight!=defaultHighlight) length=themeEnd;
    else if (stored!=legacy) length=std::max(length,uiEnd);
    else if (stored.profile!=ScanProfile{}) length=std::max(length,scanEnd);
    const auto old=encode(current->values,current->length);
    const auto bytes=encode(stored,length);
    // Keep quick changes narrow, especially the legacy one-byte flag.
    const auto start=std::mismatch(old.begin(),old.end(),bytes.begin()).first-old.begin();
    size_t end=bytes.size();
    if (end==old.size()) while (end>size_t(start) && bytes[end-1]==old[end-1]) --end;
    return pwrite(fd,bytes.data()+start,end-start,start)==ssize_t(end-start);
}

void applyScale(int percent) {
    if (percent==100 || std::ranges::find(Settings::scales,percent)==Settings::scales.end()) return;
    const double factor=qgetenv("QT_SCALE_FACTOR").toDouble();
    const auto base=std::isfinite(factor) && factor>0?factor:1.;
    qputenv("QT_SCALE_FACTOR",QByteArray::number(base*percent/100.,'g',12));
}
}
