#include "sorting.hpp"
#include <unordered_map>

namespace lens {
QVariant sortHeading(int role,const QString &title,bool active,bool ascending,bool pending,
                     const QString &help,bool text) {
    if (role==Qt::DisplayRole)
        return !active?title:title+(pending?" …":ascending?" ↑":" ↓");
    if (role==Qt::AccessibleTextRole)
        return !active?title:title+(pending?", sorting":ascending?", ascending":", descending");
    if (role!=Qt::ToolTipRole) return {};
    const auto action=active?"Click to reverse the order.":text?"Click to sort A to Z.":"Click to sort largest first.";
    return help.isEmpty()?QString(action):help+"\n"+action;
}

// Compare digit runs without a fixed-width integer conversion. UTF-8 text
// stays in the scan's name buffer even for a million-row file list.
int compareNames(std::string_view a,std::string_view b) {
    auto digit=[](char c){return c>='0' && c<='9';};
    while (!a.empty() && !b.empty()) {
        const bool numeric=digit(a.front());
        if (numeric!=digit(b.front())) return numeric?-1:1;
        auto run=[&](std::string_view &s) {
            size_t length=1;
            while (length<s.size() && digit(s[length])==numeric) ++length;
            const auto part=s.substr(0,length);
            s.remove_prefix(length);
            return part;
        };
        auto left=run(a),right=run(b);
        if (numeric) {
            while (left.size()>1 && left.front()=='0') left.remove_prefix(1);
            while (right.size()>1 && right.front()=='0') right.remove_prefix(1);
            if (left.size()!=right.size()) return left.size()<right.size()?-1:1;
            if (auto cmp=left.compare(right)) return cmp;
        } else if (left!=right) {
            if (auto cmp=QUtf8StringView(left).compare(QUtf8StringView(right),Qt::CaseInsensitive)) return cmp;
        }
    }
    return int(!a.empty())-int(!b.empty());
}

// Resolve repeated labels once. Different keys can still compare equal
// (for example, the same folder in two scans). Bound retained path text
// so deeply nested names never require a copy of every absolute path.
RowOrder orderLabels(Id count,ColumnOrder order,std::stop_token stop,
                     const std::function<uint64_t(Id)> &key,const std::function<std::string(Id)> &label) {
    std::vector<Id> group(count),representatives;
    std::vector<std::string> names;
    size_t retained=0;
    {
        std::unordered_map<uint64_t,Id> known;
        for (Id pos=0;pos<count;++pos) {
            if (!(pos&2047)) RowOrder::checkpoint(stop);
            auto [it,inserted]=known.try_emplace(key(pos),Id(known.size()));
            group[pos]=it->second;
            if (!inserted) continue;
            representatives.push_back(pos);
            if (retained<32*1024*1024) {
                names.push_back(label(pos));
                retained+=names.back().size();
            }
        }
    }
    if (representatives.size()<2) return {};
    auto compare=[&](Id a,Id b) {
        if (a<names.size() && b<names.size()) return compareNames(names[a],names[b]);
        return compareNames(label(representatives[a]),label(representatives[b]));
    };
    auto sorted=RowOrder::build(representatives.size(),stop,compare);
    std::vector<Id> rank(representatives.size());
    for (Id i=1;i<rank.size();++i) {
        if (!(i&2047)) RowOrder::checkpoint(stop);
        const auto prev=sorted.source(i-1),next=sorted.source(i);
        rank[next]=rank[prev]+(compare(prev,next)!=0);
    }
    // Each distinct label now has a small integer rank. Count its rows,
    // then place them in source order so ties stay stable in both directions.
    auto &offsets=representatives;
    std::fill(offsets.begin(),offsets.end(),0);
    bool ordered=true;
    for (Id i=0;i<count;++i) {
        if (!(i&2047)) RowOrder::checkpoint(stop);
        const Id value=rank[group[i]];
        group[i]=order.ascending?value:Id(rank.size()-1-value);
        ++offsets[group[i]];
        if (i && group[i]<group[i-1]) ordered=false;
    }
    if (ordered) return {};
    Id start=0;
    for (Id i=0;i<offsets.size();++i) {
        if (!(i&2047)) RowOrder::checkpoint(stop);
        const Id length=offsets[i];
        offsets[i]=start;
        start+=length;
    }
    RowOrder out;
    out.rows.resize(count);
    for (Id i=0;i<count;++i) {
        if (!(i&2047)) RowOrder::checkpoint(stop);
        const Id pos=offsets[group[i]]++;
        out.rows[pos]=i;
        group[i]=pos;
    }
    out.positions=std::move(group);
    return out;
}
}
