#include "dashboard.hpp"
#include "column_table.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QTreeWidget>
#include <map>
#include <set>

namespace lens {
namespace {
QString percent(uint64_t used,uint64_t total) {
    if (used && double(used)/total<.001) return "<0.1%";
    if (used<total && double(used)/total>.999) return ">99.9%";
    return QString::number(100.*used/total,'f',1)+"%";
}
QString deviceName(const Volume &v) {
    // Keep long mapper names in the tooltip so the partition stays legible.
    if (!v.hardware.partitions.empty()) return display(v.hardware.partitions);
    auto source=display(v.source);
    if (source.startsWith("/dev/")) source=source.mid(5);
    if (source.isEmpty()) source=display(v.blockDevice);
    return source.isEmpty()?QString("Unknown"):source;
}
}

std::vector<DriveGroup> groupDrives(const Report &r,const DriveScope *scope) {
    // A Btrfs UUID can link subvolumes reached via different member devices.
    std::map<Id,std::set<std::string>> devices;
    for (Id i=0;i<r.volumes.size();++i) {
        const auto &m=r.volumes[i];
        const auto fs=r.perVolume[i].filesystem;
        auto &names=devices[fs==none?i:fs];
        if (m.drive.empty() || m.drive=="Unknown") continue;
        for (size_t offset=0;offset<m.drive.size();) {
            const auto end=m.drive.find(" + ",offset);
            names.insert(m.drive.substr(offset,end-offset));
            if (end==std::string::npos) break;
            offset=end+3;
        }
    }
    std::vector<DriveGroup> groups;
    std::map<std::string,size_t> index;
    std::set<Id> measured;
    for (Id i=0;i<r.volumes.size();++i) {
        const auto &mount=r.volumes[i];
        const auto &usage=r.perVolume[i];
        const auto owner=usage.filesystem==none?i:usage.filesystem;
        const auto &names=devices.at(owner);
        std::string key;
        for (const auto &name:names) {
            if (!key.empty()) key+=" + ";
            key+=name;
        }
        if (key.empty()) {
            const auto &v=r.volumes[owner];
            key=!v.blockDevice.empty()?v.blockDevice:!v.source.empty()?v.source:"Unknown mount "+std::to_string(v.id);
        }
        auto [it,created]=index.emplace(key,groups.size());
        if (created) {
            auto &g=groups.emplace_back();
            g.key=key;
            g.shared=names.size()>1;
        }
        auto &g=groups[it->second];
        // Keep the pool name and card order stable even when its first
        // mount is hidden. Count each represented filesystem exactly once.
        if (scope && !scope->includes(i)) {
            g.filtered=true;
            continue;
        }
        g.mounts.push_back(i);
        g.external|=mount.external;
        g.internal|=!mount.external;
        if (usage.filesystem==none) {g.partial=true;continue;}
        if (!measured.insert(owner).second) continue;
        const auto &fs=r.perVolume[owner];
        if (fs.capacity>UINT64_MAX-g.capacity || fs.used>fs.capacity) {g.partial=true;continue;}
        g.capacity+=fs.capacity;
        g.used+=fs.used;
    }
    std::erase_if(groups,[](const DriveGroup &g){return g.mounts.empty();});
    return groups;
}

class DriveDashboard::Card final : public QAbstractButton {
    QString title,subtitle,used,free,total,usage;
    bool external=false;
    double ratio=0;
public:
    Card() {
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setFixedHeight(58);
    }
    void clear() {
        title.clear();subtitle.clear();usage.clear();used.clear();free.clear();total.clear();
        setAccessibleName({});setToolTip({});
    }
    void setGroup(const Report &r,const DriveGroup &g,SizeFormat format) {
        const auto &v=r.volumes[g.mounts.front()];
        external=g.external;
        title=display(g.key);
        if (!g.shared && !v.hardware.model.empty())
            title=display(v.hardware.model)+"  ·  "+title;
        subtitle=g.internal && g.external?"Internal + external":g.external?"External":"Internal";
        if (g.shared) subtitle+="  ·  Shared pool";
        else subtitle+="  ·  "+(v.hardware.medium.empty()?QString("Type unknown"):display(v.hardware.medium));
        subtitle+="  ·  "+number(g.mounts.size())+(g.mounts.size()==1?" mount":" mounts");
        ratio=g.capacity?double(g.used)/g.capacity:0;
        usage=g.capacity?percent(g.used,g.capacity):QString();
        used=g.capacity?amount(g.used,format)+(g.filtered?" on disk":" used"):"Capacity unavailable";
        free=g.capacity?amount(g.capacity-g.used,format)+" free":QString();
        total=g.capacity?amount(g.capacity,format)+" total":QString();
        if (g.partial && g.capacity) used.prepend("Partial · ");
        auto info=title+"  ·  "+subtitle+"\n"+used;
        if (g.capacity)
            info+="  ·  "+free+"  ·  "+total+"  ·  "+usage;
        info+="\nWhole mounted filesystems. Each shared filesystem counts once.";
        if (g.filtered) info+="\nShared space can include hidden mounts. The summary shows live allocations on visible mounts.";
        else if (r.targeted) info+="\nThe summary above shows allocations in the selected target.";
        if (g.partial) info+="\nSome filesystem measurements are unavailable.";
        setAccessibleName(info);
        setToolTip(info+"\nSelect to show or hide mounts and partitions.");
        update();
    }
    void paintEvent(QPaintEvent *) override {
        const auto &accent=external?colors.snapshot:colors.drive;
        const bool developer=theme::developer();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (developer) {
            const auto face=axi::control(p,rect(),underMouse()?colors.raised:colors.panel,
                                         true,axi::lift(*this),isDown(),hasFocus());
            if (isChecked()) p.fillRect(face.adjusted(3,3,-3,-face.height()+6),colors.accent);
            p.translate(face.x()-2,face.y()-3);
        } else {
            p.setBrush(underMouse()?colors.raised:colors.panel);
            p.setPen(hasFocus()?colors.gold:isChecked()?accent:colors.border);
            p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),theme::radius(11),theme::radius(11));
        }
        paintSymbol(p,Symbol::Disk,accent,13,18,22);
        const int end=width()-41;
        auto text=[&](const QString &s,int left,int right,int top,QColor ink,int size,
                      bool strong=false,bool alignRight=false) {
            QFont f=font(); f.setPixelSize(size);
            f.setWeight(strong?QFont::DemiBold:QFont::Normal);
            p.setFont(f);
            p.setPen(ink);
            const int space=qMax(0,right-left);
            const auto label=p.fontMetrics().elidedText(s,Qt::ElideMiddle,space);
            const auto align=Qt::AlignVCenter|(alignRight?Qt::AlignRight:Qt::AlignLeft);
            p.drawText(left,top,space,20,align,label);
            return right-p.fontMetrics().horizontalAdvance(label);
        };
        int x=width()*46/100+6,y=34;
        if (width()<660 && !usage.isEmpty()) {
            // Keep both units and usage labels readable with two drives side
            // by side, even when two decimal places are requested.
            const int percentage=text(usage,45,end,3,accent,13,true,true);
            const int top=text(used,45,percentage-11,3,colors.ink,12,true,true);
            const int bottom=text(free,45,end,22,colors.secondary,12,false,true);
            text(title,45,top-12,3,colors.ink,14,true);
            text(subtitle,45,bottom-12,22,accent,12);
            x=45;
            y=developer?42:44;
        } else {
            text(title,45,x-16,8,colors.ink,14,true);
            text(subtitle,45,x-16,29,accent,12);
            if (usage.isEmpty()) text(used,x,end,19,colors.muted,13);
            else {
                const int field=(end-70-x)/(width()>=790?3:2);
                text(used,x,x+field,7,colors.ink,12,true);
                text(free,x+field,x+2*field,7,colors.secondary,12);
                if (width()>=790) text(total,x+2*field,end-70,7,colors.secondary,12);
                text(usage,end-70,end,7,accent,13,true);
            }
        }
        if (!usage.isEmpty()) {
            p.setPen(Qt::NoPen);
            p.setBrush(theme::track());
            p.drawRoundedRect(QRectF(x,y,end-x,6),theme::radius(3),theme::radius(3));
            if (ratio>0) {
                if (developer) p.setBrush(colors.accent);
                else if (theme::current()==Theme::Skyline && !external) p.setBrush(QColor("#004dc9"));
                else if (!external) p.setBrush(theme::brand({double(x),0},{double(end),0}));
                else p.setBrush(accent);
                p.drawRoundedRect(QRectF(x,y,(end-x)*ratio,6),theme::radius(3),theme::radius(3));
            }
        }
        p.translate(width()-21,29);
        p.rotate(isChecked()?-90:90);
        paintSymbol(p,Symbol::Chevron,colors.secondary,-8,-8,16);
    }
    void enterEvent(QEnterEvent *) override {update();}
    void leaveEvent(QEvent *) override {update();}
};

DriveDashboard::DriveDashboard() {
    setObjectName("driveDashboard");
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(5);
    auto row=new QHBoxLayout;
    row->setSpacing(8);
    layout->addLayout(row);
    auto pager=[&](int step,const QString &title) {
        auto b=new QPushButton(step<0?"‹":"›");
        b->setObjectName("drivePager");
        b->setFixedSize(30,42);
        b->setAccessibleName(title);
        b->setCursor(Qt::PointingHandCursor);
        connect(b,&QPushButton::clicked,this,[this,step]{this->step(step);});
        row->addWidget(b);
        return b;
    };
    back=pager(-1,"Previous drive");
    for (int i=0;i<2;++i) {
        auto card=cards[i]=new Card;
        card->setObjectName("driveCard"+QString::number(i));
        row->addWidget(card,1);
        connect(card,&QAbstractButton::clicked,this,[this,i]{
            expanded=expanded==first+i?-1:first+i;
            refresh();
        });
    }
    more=pager(1,"Next drive");
    details=new ColumnTable(4);
    details->setObjectName("driveMounts");
    details->setAccessibleName("Mounted filesystems and partitions");
    details->setHeaderLabels({"Partition / device","Filesystem","Mounted at","Encryption","Filesystem usage"});
    details->setRootIsDecorated(false);
    details->setAlternatingRowColors(true);
    details->setUniformRowHeights(true);
    details->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    details->setTextElideMode(Qt::ElideMiddle);
    auto header=details->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(QHeaderView::Fixed);
    header->resizeSection(0,160);
    header->resizeSection(1,119);
    header->setSectionResizeMode(2,QHeaderView::Stretch);
    header->resizeSection(3,120);
    header->resizeSection(4,208);
    layout->addWidget(details);
    hide();
}

void DriveDashboard::step(int delta) {
    first+=delta;
    expanded=-1;
    refresh();
}
void DriveDashboard::setReport(const Report *next,SizeFormat sizes,const std::string &open,const DriveFilter &scope) {
    report=next;
    format=sizes;
    groups=report?groupDrives(*report,scope.get()):std::vector<DriveGroup>{};
    first=0;
    expanded=-1;
    for (int i=0;i<int(groups.size());++i)
        if (groups[i].key==open) first=expanded=i;
    refresh();
}
void DriveDashboard::setFormat(SizeFormat sizes) {
    if (format==sizes) return;
    format=sizes;
    // Changing units must not discard the selection or reposition the table.
    refresh(false);
    if (expanded>=0) updateUsage();
}
std::string DriveDashboard::expandedDrive() const {
    return expanded<0?std::string():groups[expanded].key;
}

void DriveDashboard::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    // Keep the selected mount and its scroll position when switching layouts.
    if ((e->oldSize().width()>=980)!=(width()>=980)) refresh(false);
}

void DriveDashboard::refresh(bool updateTable) {
    int count=int(groups.size());
    const int shown=qMin(count,width()>=980?2:1);
    first=qBound(0,first,count-shown);
    if (expanded>=0 && (expanded<first || expanded>=first+shown)) first=expanded;
    for (int i=0;i<2;++i) {
        auto card=cards[i];
        card->setVisible(i<shown);
        card->setChecked(i<shown && first+i==expanded);
        if (i<shown) card->setGroup(*report,groups[first+i],format);
        else card->clear();
    }
    back->setVisible(count>shown);
    more->setVisible(count>shown);
    back->setEnabled(first>0);
    more->setEnabled(first+shown<count);
    if (count>shown) {
        back->setToolTip("Previous drive");
        more->setToolTip(QString("Next drive · %1 of %2 shown").arg(shown).arg(count));
    }
    if (updateTable) describe();
    setVisible(count>0);
}

void DriveDashboard::describe() {
    details->clear();
    if (expanded<0) {
        details->hide();
        setFixedHeight(58);
        return;
    }
    for (Id i:groups[expanded].mounts) {
        const auto &v=report->volumes[i];
        const QString encryption=v.hardware.encrypted?"dm-crypt":"Unknown";
        auto row=new ColumnItem(details,{deviceName(v),formatName(v),display(v.path),encryption});
        row->setData(0,Qt::UserRole,i);
    }
    updateUsage();
    details->show();
    fit(window()->height());
}

void DriveDashboard::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type()==QEvent::StyleChange && expanded>=0) updateUsage();
}

void DriveDashboard::updateUsage() {
    // A shared filesystem keeps the same representative after sorting.
    std::map<Id,Id> firstVisible;
    for (Id i:groups[expanded].mounts) {
        const auto fs=report->perVolume[i].filesystem;
        if (fs!=none) firstVisible.emplace(fs,i);
    }
    for (int index=0;index<details->topLevelItemCount();++index) {
        auto row=static_cast<ColumnItem*>(details->topLevelItem(index));
        const Id i=row->data(0,Qt::UserRole).toUInt();
        const auto &m=report->perVolume[i];
        const auto &v=report->volumes[i];
        row->setForeground(0,driveColor(v));
        if (v.hardware.encrypted) row->setForeground(3,colors.good);
        QString usage="Unavailable";
        uint64_t used=unknownSize;
        if (m.filesystem!=none) {
            const Id first=firstVisible.at(m.filesystem);
            const auto &fs=report->perVolume[m.filesystem];
            if (first==i) used=fs.used;
            usage=first==i?amount(fs.used,format)+" / "+amount(fs.capacity,format):
                           "Shared with "+display(report->volumes[first].path);
        }
        row->measurement(4,used);
        row->setText(4,usage);
        const auto note=mountInfo(report->volumes[i])+"\n"+row->text(0)+"  ·  "+row->text(3)+"\n"+usage;
        for (int c=0;c<5;++c) row->setToolTip(c,note);
    }
    details->applyOrder();
}

void DriveDashboard::fit(int windowHeight) {
    if (expanded<0) return;
    // Keep the ranking controls and at least one ranked item fully visible.
    const int rows=qMin(windowHeight<740?2:3,details->topLevelItemCount());
    const int height=details->header()->sizeHint().height()+35*rows+4;
    details->setFixedHeight(height);
    setFixedHeight(58+5+height);
}
}
