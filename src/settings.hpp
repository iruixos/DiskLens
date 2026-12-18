#pragma once
#include "preference.hpp"
#include <functional>
#include <optional>

class QWidget;

namespace lens {
class Desktop;
struct HelperSetup;
struct SettingsEdit {
    Settings values;
    bool explicitAnimation=false;
};
std::optional<SettingsEdit> editSettings(QWidget *parent,Settings initial,Desktop &desktop,
                                         const HelperSetup &setup,const std::function<bool()> &available,
                                         bool writable,int activeScale);
}
