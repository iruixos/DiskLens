#pragma once
#include "preference.hpp"
#include <QWidget>
#include <functional>

class QButtonGroup;
class QPushButton;

namespace lens {
class ThemePicker final : public QWidget {
    unsigned highlight=defaultHighlight;
    QPushButton *customize;
    QButtonGroup *const group;
    void preview();
public:
    std::function<void()> onPreview;
    ThemePicker();
    void select(const Settings &);
    void copyTo(Settings &) const;
};
}
