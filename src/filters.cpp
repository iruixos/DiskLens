#include "widgets.hpp"
#include <QDateTime>
#include <QRegularExpression>
#include <algorithm>

namespace lens {
const QStringList SizeBound::units={"B","KiB","MiB","GiB","TiB"};

std::optional<uint64_t> SizeBound::bytes() const {
    // Both comparisons use the floor. "Larger than" is strict and "up to" inclusive.
    // Parse decimal fractions exactly, including at a one-byte boundary.
    if (text.isEmpty() || unit<0 || unit>=units.size()) return {};
    const uint64_t scale=uint64_t(1)<<(10*unit);
    uint64_t whole=0,fraction=0,denominator=1;
    bool decimal=false,digit=false;
    for (auto ch:text) {
        if (ch=='.' && !decimal) {decimal=true;continue;}
        if (ch<'0' || ch>'9') return {};
        digit=true;
        const unsigned value=ch.unicode()-'0';
        if (decimal) {
            if (denominator==1000000) return {};
            fraction=fraction*10+value;
            denominator*=10;
        } else {
            if (whole>(UINT64_MAX-value)/10) return {};
            whole=whole*10+value;
        }
    }
    const auto extra=fraction*scale/denominator;
    if (!digit || whole>(UINT64_MAX-extra)/scale) return {};
    return whole*scale+extra;
}

QStringList AdvancedFilters::suffixes() const {
    if (extensions.isEmpty()) return {};
    static const QRegularExpression separators(R"([,;\s]+)");
    auto parts=extensions.split(separators,Qt::SkipEmptyParts);
    for (auto &part:parts) {
        if (part.startsWith("*.")) part.remove(0,1);
        if (!part.startsWith('.')) part.prepend('.');
    }
    return parts;
}

QString AdvancedFilters::error() const {
    const auto min=lower.bytes(),max=upper.bytes();
    if ((!lower.text.isEmpty() && !min) || (!upper.text.isEmpty() && !max))
        return "Enter a size like 1.5 with up to six decimal places, or leave it blank.";
    if (min==UINT64_MAX || (min && max && *min>=*max))
        return "The upper limit must be larger than the lower limit.";
    if (!extensions.isEmpty()) {
        const auto parts=suffixes();
        if (parts.isEmpty() || std::any_of(parts.begin(),parts.end(),[](const QString &s) {
            return s.endsWith('.') || s.contains("..") || s.contains('/') || s.contains('*') || s.contains('?');
        })) return "Enter extensions such as mkv, mp4 or tar.gz. Use the name search for wildcards.";
    }
    if (((modified==Since || modified==Between) && !from.startOfDay().isValid()) ||
        ((modified==Through || modified==Between) && !to.endOfDay().isValid()))
        return "Choose a valid local date.";
    if (modified==Between && from>to) return "Choose an end date on or after the start date.";
    return {};
}

QStringList AdvancedFilters::summary() const {
    QStringList parts;
    if (!lower.text.isEmpty() || !upper.text.isEmpty()) {
        QString text=sizeMetric==SizeMetric::Allocated?"Allocated":"Apparent";
        if (!lower.text.isEmpty()) text+=" > "+lower.text+" "+SizeBound::units[lower.unit];
        if (!upper.text.isEmpty()) {
            if (!lower.text.isEmpty()) text+=" and";
            text+=" ≤ "+upper.text+" "+SizeBound::units[upper.unit];
        }
        parts<<text;
    }
    if (!extensions.isEmpty()) parts<<suffixes().join(", ");
    if (source!=Both) parts<<(source==Live?"Live only":"Snapshots only");
    if (hidden!=Include) parts<<(hidden==Only?"Hidden only":"Excluding hidden");
    switch (modified) {
    case Any:break;
    case Recent:parts<<"Last 30 days";break;
    case Since:parts<<"From "+from.toString(Qt::ISODate);break;
    case Through:parts<<"Through "+to.toString(Qt::ISODate);break;
    case Between:parts<<from.toString(Qt::ISODate)+" – "+to.toString(Qt::ISODate);break;
    }
    return parts;
}

namespace {
// Literal terms match substrings. A wildcard term matches the entire name.
// Match on Unicode scalars so one ? consumes e.g. one supplementary character.
// Only the latest star needs a retry position, with no recursion or regex engine.
class NameQuery {
    static constexpr char32_t star=0x110000,one=star+1;
    using Pattern=std::u32string;
    std::vector<Pattern> patterns;
    QStringList literals;
    std::vector<std::string> plain;
    static bool matches(const Pattern &pattern,const std::u32string &text) {
        size_t p=0,retry=0;
        size_t i=0,next=0;
        while (i<text.size()) {
            if (p<pattern.size() && (pattern[p]==one || pattern[p]==text[i])) {++i;++p;}
            else if (p<pattern.size() && pattern[p]==star) {retry=++p;next=i;}
            else if (retry) {p=retry;i=++next;}
            else return false;
        }
        while (p<pattern.size() && pattern[p]==star) ++p;
        return p==pattern.size();
    }
public:
    explicit NameQuery(const QString &query) {
        Pattern term;
        bool quoted=false,wild=false;
        auto finish=[&] {
            if (wild) patterns.push_back(std::move(term));
            else if (!term.empty()) literals<<QString::fromStdU32String(term);
            term.clear();
            wild=false;
        };
        const auto chars=query.toUcs4();
        for (qsizetype i=0;i<chars.size();++i) {
            const auto c=chars[i];
            if (c=='"') quoted=!quoted;
            else if (c=='\\' && i+1<chars.size() &&
                     std::u32string_view(U"\"\\*? ").find(chars[i+1])!=std::u32string_view::npos)
                term+=chars[++i];
            else if (!quoted && QChar::isSpace(c)) finish();
            else if (!quoted && (c=='*' || c=='?')) {wild=true;term+=c=='*'?star:one;}
            else term+=QChar::toCaseFolded(c);
        }
        finish();
        if (patterns.empty())
            for (const auto &term:std::as_const(literals)) plain.push_back(term.toStdString());
    }
    bool empty() const {return literals.isEmpty() && patterns.empty();}
    bool accepts(const char *name) const {
        // Avoid allocating a QString for each simple ASCII filename. A
        // folded non-ASCII term cannot occur in the folded ASCII bytes.
        // Keep Qt's conversion and case folding for all other inputs.
        if (!plain.empty()) {
            char folded[256];
            size_t n=0;
            while (n<sizeof(folded) && name[n] && static_cast<unsigned char>(name[n])<128) {
                const char c=name[n];
                folded[n++]=c>='A' && c<='Z'?char(c+'a'-'A'):c;
            }
            if (!name[n]) {
                const std::string_view text(folded,n);
                for (const auto &term:plain) if (text.find(term)==text.npos) return false;
                return true;
            }
        }
        return accepts(QString::fromUtf8(name));
    }
    bool accepts(const QString &name) const {
        for (const auto &term:literals) if (!name.contains(term,Qt::CaseInsensitive)) return false;
        if (patterns.empty()) return true;
        const auto folded=name.toCaseFolded().toStdU32String();
        for (const auto &pattern:patterns) if (!matches(pattern,folded)) return false;
        return true;
    }
};

struct Criteria {
    const AdvancedFilters &filter;
    std::optional<uint64_t> lower,upper;
    QStringList suffixes;
    int64_t first=INT64_MIN,last=INT64_MAX;

    explicit Criteria(const AdvancedFilters &f):
        filter(f),lower(f.lower.bytes()),upper(f.upper.bytes()),suffixes(f.suffixes()) {
        if (f.modified==AdvancedFilters::Recent) {
            const auto now=QDateTime::currentDateTime();
            first=now.addDays(-30).toSecsSinceEpoch();
            last=now.toSecsSinceEpoch();
        }
        if (f.modified==AdvancedFilters::Since || f.modified==AdvancedFilters::Between)
            first=f.from.startOfDay().toSecsSinceEpoch();
        if (f.modified==AdvancedFilters::Through || f.modified==AdvancedFilters::Between)
            // Use the start of the final second. A negative fractional second
            // truncated towards zero would include midnight of the next day.
            last=f.to.endOfDay().addMSecs(-999).toSecsSinceEpoch();
    }
    bool accepts(const Entry &e) const {
        if (lower || upper) {
            const auto size=e.size(filter.sizeMetric);
            if (size==unknownSize || (lower && size<=*lower) || (upper && size>*upper)) return false;
        }
        if (filter.hidden!=AdvancedFilters::Include && e.has(Hidden)!=(filter.hidden==AdvancedFilters::Only)) return false;
        if (filter.source!=AdvancedFilters::Both && e.has(InSnapshot)!=(filter.source==AdvancedFilters::Snapshots)) return false;
        if (filter.modified!=AdvancedFilters::Any &&
            (e.modified==unknownModified || e.modified<first || e.modified>last)) return false;
        return suffixes.isEmpty() || !e.has(Directory);
    }
    bool accepts(const QString &name) const {
        if (suffixes.isEmpty()) return true;
        for (const auto &suffix:suffixes)
            if (name.size()>suffix.size() && name.endsWith(suffix,Qt::CaseInsensitive)) return true;
        return false;
    }
};
}

void ItemTotals::add(const Entry &e,bool inside) {
    if (e.has(Directory)) ++folders;
    else ++files;
    if (e.has(Duplicate)) {++duplicates;return;}
    if (inside) {++covered;return;}
    snapshots|=e.has(InSnapshot);
    partial|=e.has(Directory) && e.has(Partial);
    if (e.missingBlocks()) ++missingBlocks;
    else allocated=addLength(allocated,e.bytes);
    if (e.apparent==unknownSize) ++missingLengths;
    else apparent=addLength(apparent,e.apparent);
}

ItemTotals ItemTotals::measure(const Report &r,std::span<const Id> ids,std::stop_token stop) {
    ItemTotals out;
    // Small selections can be far apart on a very large drive. Walk only
    // their ancestor chains, stopping at each snapshot accounting boundary.
    if (ids.size()<=32) {
        for (Id id:ids) {
            if (stop.stop_requested()) return {};
            bool inside=false;
            for (Id p=id;ids.size()>1 && r.items[p].countsInParent();p=r.items[p].parent) {
                const auto parent=r.items[p].parent;
                if (parent==none || r.items[parent].has(Root)) break;
                if (std::find(ids.begin(),ids.end(),parent)!=ids.end()) {inside=true;break;}
            }
            out.add(r.items[id],inside);
        }
        return out;
    }
    // A flat filter or range selection can include a folder and thousands
    // of its descendants. Mark selected entries, then propagate containment
    // once in parent-first order. Pure file lists need no auxiliary storage.
    Id first=none,last=0;
    bool folders=false;
    for (Id id:ids) {
        if (stop.stop_requested()) return {};
        first=std::min(first,id);
        last=std::max(last,id);
        folders|=r.items[id].has(Directory);
    }
    if (!folders) {
        for (Id id:ids) {
            if (stop.stop_requested()) return {};
            out.add(r.items[id]);
        }
        return out;
    }
    std::vector<bool> counted(last-first+1);
    for (Id id:ids) {
        if (stop.stop_requested()) return {};
        counted[id-first]=true;
    }
    for (Id id=first;id<=last;++id) {
        if ((id&511)==0 && stop.stop_requested()) return {};
        const auto &e=r.items[id];
        const bool inside=e.countsInParent() && e.parent!=none && e.parent>=first && counted[e.parent-first];
        if (counted[id-first]) out.add(e,inside);
        else if (inside) counted[id-first]=true;
    }
    return out;
}

// Pure computation on a completed report. Only apply() touches Qt model state.
ItemRows ItemModel::collect(const Report &r,const QString &name,ItemFilter filter,int volume,
                            std::stop_token stop,DriveFilter scope) {
    if (stop.stop_requested()) return {};
    const auto &[type,category,advanced]=filter;
    const NameQuery query(name);
    const Criteria criteria(advanced);
    ItemRows out;
    out.kind=type;
    out.volume=volume;
    out.driveScope=std::move(scope);
    if (volume>=0 && out.driveScope && !out.driveScope->includes(volume)) return out;
    auto included=[&](Id mount){
        return volume>=0?int(mount)==volume:!out.driveScope || out.driveScope->includes(mount);
    };
    out.flat=type==Files || advanced.active();
    auto calculate=[&] {
        if (out.flat && type!=Files) {
            out.totals=ItemTotals::measure(r,out.roots,stop);
            return;
        }
        // Top-level matches in a grouped view already form disjoint trees.
        // Nested snapshots are browsable but excluded from their parent size.
        for (Id id:out.roots) {
            if (stop.stop_requested()) return;
            out.totals.add(r.items[id]);
        }
        if (out.flat) return;
        for (Id id:r.snapshotRoots) {
            if (stop.stop_requested()) return;
            const auto &e=r.items[id];
            if (included(e.volume) && !r.items[e.parent].has(Root) &&
                (out.inResult.empty() || out.inResult[e.parent])) out.totals.add(e);
        }
    };
    if (type==Directories && !out.flat) {
        out.directories.reserve(std::min<uint64_t>(r.total.dirs,r.order.size()));
        for (Id id:r.children) {
            if (stop.stop_requested()) return {};
            if (r.items[id].has(Directory)) out.directories.push_back(id);
        }
        if (r.canCompare()) {
            out.apparentDirectories.reserve(out.directories.size());
            for (Id id:r.apparentChildren) {
                if (stop.stop_requested()) return {};
                if (r.items[id].has(Directory)) out.apparentDirectories.push_back(id);
            }
        }
    }
    if (query.empty() && !out.flat && type==All &&
        (volume>=0 || r.volumes.size()==1 || (out.driveScope && out.driveScope->mounts.size()==1))) {
        const auto mount=r.items.size()+(volume>=0?Id(volume):out.driveScope?out.driveScope->mounts.front():0);
        const auto allocated=r.siblings(mount,SizeMetric::Allocated);
        const auto apparent=r.siblings(mount,SizeMetric::Apparent);
        out.roots.assign(allocated.begin(),allocated.end());
        out.apparentRoots.assign(apparent.begin(),apparent.end());
        calculate();
        if (stop.stop_requested()) return {};
        return out;
    }
    // Walk names in storage order. In the grouped view, a matching directory
    // makes its descendants browsable but contributes just one result.
    const bool needName=!query.empty() || !criteria.suffixes.isEmpty();
    auto inCategory=[&](Id id) {
        const auto &e=r.items[id];
        if (e.has(Directory) || e.has(Duplicate) || e.has(InSnapshot)!=category.history) return false;
        return category.byAge()?fileAge(e.modified,r.ageReference)==category.age:
                                classify(r.name(id))==category.type;
    };
    // A file type drill-down also reads names. Classify sequentially and
    // use the same temporary bits for both sort orders. With a search,
    // classify just the matches instead.
    const bool filterType=!needName && type==Files && category.active() && !category.byAge();
    std::vector<bool> selected;
    auto &matches=filterType?selected:out.inResult;
    if (needName || filterType) {
        matches.resize(r.items.size());
        for (Id id=0;id<r.items.size();++id) {
            if ((id&511)==0 && stop.stop_requested()) return {};
            const auto &e=r.items[id];
            if (e.has(Root) || !included(e.volume)) continue;
            if ((type==Directories && !e.has(Directory)) || (type==Files && e.has(Directory))) continue;
            if (!criteria.accepts(e)) continue;
            if (filterType) matches[id]=inCategory(id);
            else if (!out.flat && matches[e.parent]) matches[id]=true;
            else if (criteria.suffixes.isEmpty()) matches[id]=query.accepts(r.name(id));
            else {
                const auto text=QString::fromUtf8(r.name(id));
                matches[id]=criteria.accepts(text) && query.accepts(text);
            }
        }
    }
    // Filtering the existing global order also merges top-level rows of
    // different mounts without a second (uncancellable) sort.
    for (Id id:r.order) {
        if (stop.stop_requested()) return {};
        const auto &e=r.items[id];
        if (needName || filterType) {
            if (!matches[id]) continue;
        } else {
            if (!included(e.volume)) continue;
            if ((type==Directories && !e.has(Directory)) || (type==Files && e.has(Directory))) continue;
            if (!criteria.accepts(e)) continue;
        }
        if (category.active() && !filterType && !inCategory(id)) continue;
        if (out.flat || (!needName?r.items[e.parent].has(Root):!out.inResult[e.parent]))
            out.roots.push_back(id);
    }
    calculate();
    if (stop.stop_requested()) return {};
    // Keep both header actions immediate. Never run the name or file type
    // matcher twice, and bound the non-interruptible sort for small results.
    if (r.canCompare() && !out.roots.empty()) {
        if (out.roots.size()<=512) {
            out.apparentRoots=out.roots;
            std::sort(out.apparentRoots.begin(),out.apparentRoots.end(),[&](Id a,Id b) {
                return r.largerFirst(a,b,SizeMetric::Apparent);
            });
        } else {
            // A plain flat search has already marked exactly these roots.
            const bool reuse=out.flat && needName && !category.active();
            if (!reuse && !filterType) {
                selected.resize(r.items.size());
                for (Id id:out.roots) {
                    if (stop.stop_requested()) return {};
                    selected[id]=true;
                }
            }
            const auto &keep=reuse?out.inResult:selected;
            out.apparentRoots.reserve(out.roots.size());
            for (Id id:r.apparentOrder) {
                if (stop.stop_requested()) return {};
                if (keep[id]) out.apparentRoots.push_back(id);
            }
        }
    }
    return out;
}
}
