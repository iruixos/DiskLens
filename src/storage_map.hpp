#pragma once
#include "widgets.hpp"
#include <optional>

class QLabel;
class QListView;
class QPushButton;
class QTabBar;

namespace lens {
// One level of the allocation tree. Mount IDs match TreeModel. The virtual
// root is none, and a row with ID none represents bytes without an entry.
struct MapLevel {
    DriveFilter driveScope;
    const Report *report=nullptr;
    Id parent=none;
    bool history=false,measured=false;
    uint64_t total=0, remainder=0;
    std::vector<Id> rows;
    void load(const Report *,bool snapshots,Id folder);
    Id up(Id node) const;
    uint64_t size(Id node) const;
    bool hasSize(Id node) const;
    bool branch(Id node) const;
    QString name(Id node) const;
    QString path(Id node) const;
};

class StorageMap final : public QWidget {
    class Canvas;
    class Model;
    class Delegate;
    MapLevel level;
    SizeFormat format;
    Model *model;
    QListView *list;
    Canvas *canvas;
    QTabBar *scope;
    QPushButton *back,*showTree,*openLocation;
    QLabel *trail,*summary,*info,*pathLabel,*hint,*count;
    int hovered=-1;
    const Report *deferred=nullptr;
    Id deferredFolder=none,deferredSelection=none;
    // The other scope needs only two IDs while this report stays open.
    struct Position { Id folder,selection; };
    std::optional<Position> otherScope;
    void load(bool history,Id parent,Id select=none);
    void breadcrumbs();
    void updateDetails();
    void select(int row);
    void activate(int row);
    void context(int row,QPoint global);
    void goBack();
    int currentRow() const;
    void showEvent(QShowEvent *) override;
    void changeEvent(QEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    bool eventFilter(QObject *,QEvent *) override;
public:
    std::function<void(Id)> showInTree,open;
    std::function<void(Id,QPoint)> menu;
    StorageMap();
    void setReport(const Report *,SizeFormat,bool restore=false,bool history=false,Id root=none,Id selected=none,
                   DriveFilter drives={});
    void setFormat(SizeFormat);
    Id parentId() const {return deferred?deferredFolder:level.parent;}
    Id currentId() const;
    bool history() const {return level.history;}
};
}
