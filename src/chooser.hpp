#pragma once
#include "scanner.hpp"
#include <memory>
#include <optional>
#include <QString>

class QWidget;

namespace lens {
struct Selection {
    ScanTarget target;
    bool external=false;
};
QString scopeName(const Selection &selection);
std::optional<Selection> chooseTarget(QWidget *parent,const std::function<Inventory()> &provider,
                                      const Selection &active,bool admin,std::shared_ptr<const Report> previous);
}
