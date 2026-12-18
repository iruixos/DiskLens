#pragma once
#include "widgets.hpp"

class QLabel;
class QPushButton;
class QTabBar;
class QTreeWidget;

namespace lens {
QString typeName(FileType type);

class TypeView final : public QWidget {
    class Ring;
    Ring *ring;
    QTreeWidget *table;
    QTabBar *scope;
    QLabel *total,*details,*examples,*note;
    QPushButton *showButton;
    const Report *report=nullptr;
    SizeFormat format;
    std::array<FileType,2> selected;
    std::vector<FileType> order;
    TypeTotal sum;
    void populate();
    void updateDetails();
    void changeEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
public:
    TypeView();
    std::function<void(FileSelection)> showFiles;
    void setReport(const Report *r,SizeFormat sizes,FileSelection restore={});
    void setFormat(SizeFormat sizes);
    FileSelection selection() const;
};
}
