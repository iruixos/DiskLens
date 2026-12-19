#pragma once
#include "scanner.hpp"
#include <QObject>
#include <QVariant>
#include <numeric>
#include <optional>
#include <thread>

namespace lens {
struct ColumnOrder {
    int column=-1;
    bool ascending=false;
    bool operator==(const ColumnOrder &) const=default;
    bool active() const {return column>=0;}
    ColumnOrder click(int next,bool text) const {return {next,next==column?!ascending:text};}
    int compare(auto a,auto b) const {
        return a==b?0:(a<b)==ascending?-1:1;
    }
    int size(uint64_t a,uint64_t b) const {
        if (a==unknownSize || b==unknownSize) return (a==unknownSize)-(b==unknownSize);
        return compare(a,b);
    }
};
QVariant sortHeading(int role,const QString &title,bool active,bool ascending,bool pending,
                     const QString &help={},bool text=false);
int compareNames(std::string_view a,std::string_view b);

// The scan and comparison indexes are shared with other views. Only permute
// the positions within a single sibling list, keeping the reverse lookup for
// persistent selections, expansion and navigation back to the original ID.
struct RowOrder {
    std::vector<Id> rows,positions;
    Id source(Id row) const {return rows.empty()?row:rows[row];}
    Id view(Id pos) const {return positions.empty()?pos:positions[pos];}
    struct Stopped {};
    static void checkpoint(std::stop_token stop) {
        if (stop.stop_requested()) throw Stopped{};
    }
    template<class Compare>
    static RowOrder build(Id count,std::stop_token stop,Compare compare,std::vector<Id> *scratch=nullptr) {
        if (count<2) return {};
        RowOrder out;
        out.rows.resize(count);
        std::iota(out.rows.begin(),out.rows.end(),0u);
        unsigned steps=0;
        auto less=[&](Id a,Id b){
            if (!(++steps&2047)) checkpoint(stop);
            const int result=compare(a,b);
            return result?result<0:a<b;
        };
        if (std::is_sorted(out.rows.begin(),out.rows.end(),less)) return {};
        std::sort(out.rows.begin(),out.rows.end(),less);
        // The comparator has finished reading its temporary keys. Reuse
        // their allocation for the inverse lookup instead of holding both.
        if (scratch) out.positions=std::move(*scratch);
        out.positions.resize(count);
        for (Id i=0;i<count;++i) {
            if (!(i&8191)) checkpoint(stop);
            out.positions[out.rows[i]]=i;
        }
        return out;
    }
};

RowOrder orderLabels(Id count,ColumnOrder order,std::stop_token stop,
                     const std::function<uint64_t(Id)> &key,const std::function<std::string(Id)> &label);

// A model owns one cancellable sort. Stop it before releasing the immutable
// report or results it reads. A queued completion may already be in flight.
class SortTask final: public QObject {
    std::jthread worker;
    uint64_t generation=0;
public:
    static constexpr Id threshold=4096;
    ~SortTask() override {cancel();}
    void cancel() {
        ++generation;
        if (worker.joinable()) {
            worker.request_stop();
            worker.join();
        }
    }
    template<class Work,class Apply>
    void start(bool background,Work work,Apply apply) {
        cancel();
        using Result=std::optional<std::invoke_result_t<Work,std::stop_token>>;
        auto compute=[work=std::move(work)](std::stop_token stop) -> Result {
            try {return work(stop);}
            catch (const RowOrder::Stopped &) {return {};}
            catch (const std::bad_alloc &) {return {};}
        };
        if (!background) return apply(compute({}));
        worker=std::jthread([this,ticket=generation,compute=std::move(compute),apply=std::move(apply)](std::stop_token stop) {
            lowerWorkerPriority();
            auto result=compute(stop);
            if (!stop.stop_requested())
                QMetaObject::invokeMethod(this,[this,ticket,apply,result=std::move(result)]() mutable {
                    if (ticket==generation) apply(std::move(result));
                },Qt::QueuedConnection);
        });
    }
};
}
