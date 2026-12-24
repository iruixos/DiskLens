#pragma once
#include "comparison.hpp"
#include "widgets.hpp"

class QComboBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTabBar;
class QTreeView;

namespace lens {
class ChangeSummary;
struct ChangeSelection {
    bool chosen=false,history=false,files=false;
    SizeMetric metric=SizeMetric::Allocated;
    Comparison::Filter filter=Comparison::Changes;
    bool summary=false;
    ColumnOrder order;
};

class ChangeView final: public QWidget {
    class Model;
    Model *model;
    QStackedWidget *pages;
    QTabBar *scope,*kind,*filter;
    QComboBox *metric;
    QLabel *title,*explanation,*period,*net,*coverage,*path,*empty,*tip;
    QPushButton *rescan,*reveal;
    QTreeView *table;
    ChangeSummary *summary;
    const Comparison *comparison=nullptr;
    const Report *report=nullptr;
    DriveFilter driveScope;
    Comparison::Group filtered;
    bool followSelection=false;
    const Comparison::Group &selectedGroup();
    void populate(bool keepRows=false);
    void details();
    void fit();
    void resizeEvent(QResizeEvent *) override;
public:
    ChangeView();
    ~ChangeView() override;
    std::function<void()> compareAgain;
    std::function<void(Id)> showInTree;
    void setReport(const Report *,const Comparison *,ChangeSelection restore={},DriveFilter drives={});
    void setFormat(SizeFormat sizes);
    ChangeSelection selection() const;
};
}
