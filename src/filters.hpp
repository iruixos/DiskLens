#pragma once
#include "scanner.hpp"
#include <QDate>
#include <QStringList>
#include <optional>

namespace lens {
// Kept only with the current view. Store the input units for editing after a rescan.
struct SizeBound {
    QString text;
    int unit=3;
    static const QStringList units;
    std::optional<uint64_t> bytes() const;
};

struct AdvancedFilters {
    enum Visibility { Include, Exclude, Only } hidden=Include;
    enum Source { Both, Live, Snapshots } source=Both;
    enum Modified { Any, Recent, Since, Through, Between } modified=Any;
    SizeBound lower,upper;
    SizeMetric sizeMetric=SizeMetric::Allocated;
    QString extensions;
    QDate from,to;
    bool active() const {
        return hidden!=Include || source!=Both || modified!=Any ||
               !lower.text.isEmpty() || !upper.text.isEmpty() || !extensions.isEmpty();
    }
    QStringList suffixes() const;
    QString error() const;
    QStringList summary() const;
};
}
