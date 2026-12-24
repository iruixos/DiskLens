#pragma once
#include "sorting.hpp"
#include <QHeaderView>
#include <QTreeWidget>

namespace lens {
// Small, eagerly populated tables use native widget sorting. Keep numeric
// sort keys separate from rounded amounts, translated units and the values
// used to open a selected mount, category or age range.
class ColumnItem : public QTreeWidgetItem {
    static constexpr int ValueRole=Qt::UserRole+10;
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    void measurement(int column,uint64_t value) {
        setData(column,ValueRole,qulonglong(value));
    }
    bool operator<(const QTreeWidgetItem &other) const override {
        const int column=treeWidget()->sortColumn();
        const auto value=data(column,ValueRole);
        if (!value.isValid())
            return compareNames(text(column).toStdString(),other.text(column).toStdString())<0;
        const auto a=value.toULongLong(),b=other.data(column,ValueRole).toULongLong();
        if (a==unknownSize || b==unknownSize) {
            const bool ascending=treeWidget()->header()->sortIndicatorOrder()==Qt::AscendingOrder;
            return a!=b && (ascending?b:a)==unknownSize;
        }
        return a<b;
    }
};

class ColumnTable : public QTreeWidget {
    ColumnOrder order;
public:
    explicit ColumnTable(int firstNumber=-1) {
        header()->setSectionsClickable(true);
        header()->setSectionsMovable(false);
        connect(header(),&QHeaderView::sectionClicked,this,[this,firstNumber](int col) {
            order=order.click(col,firstNumber<0 || col<firstNumber);
            applyOrder();
            scrollToTop();
        });
    }
    void applyOrder() {
        if (!order.active()) return;
        QSignalBlocker guard(this);
        sortItems(order.column,order.ascending?Qt::AscendingOrder:Qt::DescendingOrder);
        header()->setSortIndicatorShown(false);
        for (int col=0;col<columnCount();++col) {
            auto title=headerItem()->text(col);
            if (title.endsWith(" ↑") || title.endsWith(" ↓")) title.chop(2);
            for (int role:{Qt::DisplayRole,Qt::AccessibleTextRole})
                headerItem()->setData(col,role,sortHeading(role,title,col==order.column,order.ascending,false));
        }
    }
};
}
