#include "folders.hpp"
#include "background.hpp"
#include "desktop.hpp"
#include "theme.hpp"
#include "widgets.hpp"
#include <QTimer>
#include <algorithm>

namespace lens {
namespace {
enum { Path=Qt::UserRole, VolumeIndex, ReportNode };

QTreeWidgetItem *entry(QTreeWidgetItem *parent,const std::string &name,const QIcon &image,Id node) {
    auto item=new QTreeWidgetItem(parent,{display(name)});
    item->setIcon(0,image);
    item->setData(0,Path,QByteArray::fromStdString(name));
    item->setData(0,ReportNode,node);
    item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    return item;
}

void message(QTreeWidgetItem *parent,const QString &text) {
    auto note=new QTreeWidgetItem(parent,{text});
    note->setFlags(Qt::NoItemFlags);
    note->setToolTip(0,text);
    note->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicator);
}
}

FolderBrowser::FolderBrowser(std::shared_ptr<const Inventory> inventory,std::shared_ptr<const Report> report)
        :devices(std::move(inventory)),adminReport(std::move(report)) {
    setObjectName("targetBrowser");
    setAccessibleName("Browse mounted folders");
    setUniformRowHeights(true);
    setHeaderHidden(true);
    setTextElideMode(Qt::ElideMiddle);
    connect(this,&QTreeWidget::itemExpanded,this,&FolderBrowser::load);
}

FolderBrowser::~FolderBrowser() {
    pending.request_stop();
}

const Volume &FolderBrowser::mountOf(const QTreeWidgetItem *item) const {
    while (item->parent()) item=item->parent();
    return devices->volumes.at(item->data(0,VolumeIndex).toUInt());
}

std::string FolderBrowser::pathOf(const QTreeWidgetItem *item) const {
    QByteArray path=item->data(0,Path).toByteArray();
    while ((item=item->parent())) {
        const auto parent=item->data(0,Path).toByteArray();
        if (parent!="/") path.prepend('/');
        path.prepend(parent);
    }
    return path.toStdString();
}

void FolderBrowser::browse(bool external,const ScanTarget &focus,bool expand) {
    // Cancel queued reads and invalidate their UI callbacks before deleting rows.
    pending.request_stop();
    pending=std::stop_source{};
    clear();
    for (size_t i=0;i<devices->volumes.size();++i) {
        const auto &mount=devices->volumes[i];
        if (mount.external && !external) continue;
        if (!focus.all() && MountRef(mount)!=focus.mounts.front()) continue;
        const auto &path=focus.folder.empty()?mount.path:focus.folder;
        Id node=none;
        // An admin report can already contain folders inaccessible to this
        // user. Reuse those rows only for the same mount and scan root.
        if (adminReport) {
            for (size_t j=0;j<adminReport->volumes.size();++j)
                if (adminReport->scanRoot(j)==path && MountRef(adminReport->volumes[j])==MountRef(mount))
                    node=adminReport->items.size()+j;
        }
        auto image=focus.folder.empty()?icon(Symbol::Disk,driveTint(mount)):icon(Symbol::Folder,&Palette::folder);
        auto item=entry(invisibleRootItem(),path,image,node);
        item->setData(0,VolumeIndex,uint(i));
        item->setToolTip(0,mountInfo(mount));
        if (expand) item->setExpanded(true);
    }
    if (!topLevelItemCount()) message(invisibleRootItem(),"No supported mounts available.");
    scrollToTop();
}

void FolderBrowser::load(QTreeWidgetItem *item) {
    if (item->childCount()) return;
    message(item,"Loading folders…");
    auto stop=pending.get_token();
    const auto node=item->data(0,ReportNode).toUInt();
    struct Listing {std::shared_ptr<std::vector<Child>> children; QString error;};
    readAsync<ReadQueue::Storage>(this,[stop,node,path=pathOf(item),mount=mountOf(item),
                                        inventory=devices,previous=std::weak_ptr(adminReport)]() -> Listing {
        lowerWorkerPriority();
        if (stop.stop_requested()) return {};
        auto children=std::make_shared<std::vector<Child>>();
        QString error;
        try {
            if (node!=none) {
                const auto report=previous.lock();
                if (!report || node+1>=report->starts.size()) return {};
                const auto &r=*report;
                for (Id pos=r.starts[node];pos<r.starts[node+1];++pos) {
                    if (stop.stop_requested()) return {};
                    const auto id=r.children[pos];
                    const auto &e=r.items[id];
                    if (!e.has(Directory) || e.has(InSnapshot)) continue;
                    // A fallback home under an unreadable mount can have a
                    // multi-component name relative to the displayed root.
                    if (r.items[e.parent].has(Root) && path!=r.name(e.parent))
                        children->push_back({r.path(id).substr(path=="/"?1:path.size()+1),id});
                    else children->push_back({r.name(id),id});
                }
            } else {
                ScanTarget home;
                if (path==mount.path) {
                    try {home=ScanTarget::forFolder(*inventory,Desktop::homePath(),mount.external);}
                    catch (const TargetError &) {} // Home is optional and can be on an excluded mount.
                }
                for (auto &name:listFolders(mount,path,stop,home))
                    children->push_back({std::move(name)});
            }
            if (stop.stop_requested()) return {};
            std::sort(children->begin(),children->end(),[](const Child &a,const Child &b){return a.name<b.name;});
        } catch (const std::exception &e) {error=display(e.what());}
        return {children,error};
    },[this,item,stop](Listing reply) {
        if (stop.stop_requested() || !reply.children) return;
        delete item->takeChild(0);
        if (!reply.error.isEmpty()) message(item,reply.error);
        else if (reply.children->empty()) message(item,"No subfolders");
        else append(item,reply.children,0,stop);
    });
}

void FolderBrowser::append(QTreeWidgetItem *parent,std::shared_ptr<std::vector<Child>> children,
                           size_t first,std::stop_token stop) {
    if (stop.stop_requested()) return;
    const auto last=std::min(first+256,children->size());
    static const auto image=icon(Symbol::Folder,&Palette::folder);
    for (size_t i=first;i<last;++i) {
        const auto &child=(*children)[i];
        entry(parent,child.name,image,child.reportNode);
    }
    if (last<children->size())
        QTimer::singleShot(0,this,[=,this]{append(parent,children,last,stop);});
}
}
