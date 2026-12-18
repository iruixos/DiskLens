#pragma once
#include "workload.hpp"
#include <QWidget>
#include <optional>

class QLabel;
class QSlider;
class QTabBar;

namespace lens {
QString profileName(ScanProfile::Mode mode);
QString profileSummary(ScanProfile profile);
// Shared by the quick picker and Settings. The parent commits on acceptance.
class ProfileEditor final : public QWidget {
    ScanProfile current;
    QTabBar *tabs;
    QSlider *cpu,*delay;
    QLabel *priority,*duration,*description,*hint;
    void refresh();
    void select(int index);
public:
    explicit ProfileEditor(QLabel *hint=nullptr);
    void setProfile(ScanProfile profile);
    ScanProfile profile() const {return current;}
};

std::optional<ScanProfile> chooseProfile(QWidget *parent,ScanProfile current);
}
