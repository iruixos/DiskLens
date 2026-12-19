#pragma once
#include "widgets.hpp"

class QPushButton;

namespace lens {
class ColumnTable;
// Capacity belongs to a filesystem. A pool spanning several devices has
// one card of its own, so its space is never attributed to each member.
struct DriveGroup {
    std::string key;
    std::vector<Id> mounts;
    uint64_t used=0, capacity=0;
    bool shared=false, partial=false, external=false, internal=false, filtered=false;
};
std::vector<DriveGroup> groupDrives(const Report &,const DriveScope *scope=nullptr);

class DriveDashboard final : public QWidget {
    class Card;
    const Report *report=nullptr;
    SizeFormat format;
    std::vector<DriveGroup> groups;
    Card *cards[2];
    QPushButton *back,*more;
    ColumnTable *details;
    int first=0, expanded=-1;
    void refresh(bool updateTable=true);
    void describe();
    void updateUsage();
    void changeEvent(QEvent *) override;
    void step(int delta);
    void resizeEvent(QResizeEvent *) override;
public:
    DriveDashboard();
    void fit(int windowHeight);
    void setReport(const Report *,SizeFormat,const std::string &open={},const DriveFilter &scope={});
    void setFormat(SizeFormat);
    std::string expandedDrive() const;
};
}
