#pragma once
#include "scanner.hpp"
#include <QTreeWidget>
#include <memory>

namespace lens {
// This browser belongs to one picker. It never retains an earlier scan.
class FolderBrowser final : public QTreeWidget {
    std::shared_ptr<const Inventory> devices;
    std::shared_ptr<const Report> adminReport;
    std::stop_source pending;
    struct Child { std::string name; Id reportNode=none; };
    void load(QTreeWidgetItem *);
    void append(QTreeWidgetItem *,std::shared_ptr<std::vector<Child>>,size_t,std::stop_token);
public:
    FolderBrowser(std::shared_ptr<const Inventory>,std::shared_ptr<const Report>);
    ~FolderBrowser() override;
    void browse(bool external,const ScanTarget &focus={},bool expand=false);
    std::string pathOf(const QTreeWidgetItem *) const;
    const Volume &mountOf(const QTreeWidgetItem *) const;
};
}
