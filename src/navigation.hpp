#pragma once
#include "widgets.hpp"
#include "change_view.hpp"
#include <QSet>
#include <optional>

class QTreeView;

namespace lens {
// A current index may be unselected after Ctrl-click. Row actions and
// single-path bookmarks must both refer to the actual selection.
QModelIndex singleSelection(QTreeView *view);

// A rescan bookmarks paths for the worker to resolve in the new report.
// Returning to the same standard report can reuse its row IDs directly.
struct Navigation {
    DriveFilter driveScope;
    struct Bookmark {
        Volume mount;
        std::string path;
        bool root,folder;
        Id id=none;
    };
    struct View {
        std::vector<Bookmark> expanded;
        std::optional<Bookmark> selected,top;
        int column=0,horizontal=0,sortColumn=-1;
    };
    View drives,all;
    std::optional<Bookmark> mapFolder,mapSelection;
    bool mapHistory=false,mapOverview=false;
    std::string expandedDrive;
    bool saved=false,ascending=false,treeAscending=false,history=false;
    SizeMetric itemMetric=SizeMetric::Allocated,treeMetric=SizeMetric::Allocated,rankMetric=SizeMetric::Allocated;
    DirectoryMode directoryMode=DirectoryMode::Overall;
    QString query;
    std::optional<Volume> mount;
    FileSelection fileSelection;
    ChangeSelection changes;
    ItemFilter filter=ItemModel::All;
    int volume=-1;
    ItemRows rows;
    void remember(const Report &,QTreeView *,const QSet<Id> &,QTreeView *,const QSet<Id> &,
                  bool sameReport=false,Id mapParent=none,Id mapItem=none);
    void resolve(const Report &,std::stop_token);
    void restore(QTreeView *tree,QTreeView *items) const;
    void restoreItems(QTreeView *items) const;
};
}
