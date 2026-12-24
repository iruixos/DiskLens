#pragma once
#include "change_view.hpp"

class QTreeWidget;

namespace lens {
class ChangeSummary final : public QWidget {
    QLabel *net;
    QPushButton *added,*gone;
    QTreeWidget *folders,*types,*drives;
public:
    ChangeSummary();
    std::function<void(Comparison::Filter)> showFiles;
    std::function<void(Id)> showFolder;
    void clear();
    void populate(const Report &,const Comparison &,const DriveFilter &,ChangeSelection,SizeFormat);
};
}
