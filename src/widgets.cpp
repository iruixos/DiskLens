#include "widgets.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QApplication>
#include <QIconEngine>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QLocale>
#include <algorithm>
#include <cmath>

namespace lens {
namespace {
QFont face(int size,QFont::Weight weight=QFont::Normal) {
    auto f=QApplication::font();
    f.setPixelSize(size); f.setWeight(weight);
    return f;
}
void glyph(QPainter &p,Symbol mark,QColor color) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(color,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    QPainterPath path;
    switch(mark) {
    case Symbol::Themes:
        p.drawRoundedRect(QRectF(3,3,7,18),theme::radius(1),theme::radius(1));
        path.moveTo(10,8);path.lineTo(14,4);path.lineTo(19,9);path.lineTo(10,18);
        path.moveTo(15,14);path.lineTo(21,14);path.lineTo(21,21);path.lineTo(7,21);
        p.drawPoint(6.5,17.5);break;
    case Symbol::Changes:
        path.moveTo(3,9);path.lineTo(7.5,4);path.lineTo(12,9);
        path.moveTo(7.5,4);path.lineTo(7.5,20);
        path.moveTo(12,15);path.lineTo(16.5,20);path.lineTo(21,15);
        path.moveTo(16.5,20);path.lineTo(16.5,4);break;
    case Symbol::Types:
        p.setPen(QPen(color,3.8,Qt::SolidLine,Qt::FlatCap));
        p.drawArc(QRectF(4,4,16,16),90*16,-105*16);
        p.drawArc(QRectF(4,4,16,16),-29*16,-60*16);
        p.drawArc(QRectF(4,4,16,16),-103*16,-153*16);return;
    case Symbol::Map:
        p.drawRoundedRect(QRectF(2.5,3.5,19,17),theme::radius(2),theme::radius(2));
        p.drawLine(QPointF(13,4),QPointF(13,20));
        p.drawLine(QPointF(13,12),QPointF(21,12));return;
    case Symbol::Home:
        path.moveTo(2,11);path.lineTo(12,2.5);path.lineTo(22,11);
        path.moveTo(4.5,9);path.lineTo(4.5,21);path.lineTo(9.5,21);path.lineTo(9.5,14);
        path.lineTo(14.5,14);path.lineTo(14.5,21);path.lineTo(19.5,21);path.lineTo(19.5,9);
        break;
    case Symbol::Power:
        p.drawArc(QRectF(3,3,18,18),124*16,292*16);
        p.drawLine(12,2,12,12);return;
    case Symbol::Display:
        p.drawRoundedRect(QRectF(2,4,20,13),theme::radius(2),theme::radius(2));
        p.drawLine(12,17,12,21);p.drawLine(8,21,16,21);return;
    case Symbol::Back:
        path.moveTo(10,5);path.lineTo(3,12);path.lineTo(10,19);
        path.moveTo(3,12);path.lineTo(21,12);break;
    case Symbol::Gauge:
        p.drawArc(QRectF(2,4,20,20),-24*16,228*16);
        p.drawLine(12,14,17,9);
        p.setBrush(color);
        p.drawEllipse(QPointF(12,14),1.4,1.4);return;
    case Symbol::Settings:
        for (int i=0;i<8;++i) {
            for (auto [angle,radius]:{std::pair{-15.,7.8},{-10.,10.},{10.,10.},{15.,7.8}}) {
                const double a=qDegreesToRadians(45*i+angle);
                QPointF point(12+radius*std::cos(a),12+radius*std::sin(a));
                if (!path.elementCount()) path.moveTo(point);
                else path.lineTo(point);
            }
        }
        path.closeSubpath();
        p.drawEllipse(QPointF(12,12),3.2,3.2);
        break;
    case Symbol::Disk:
        p.drawEllipse(QRectF(3,3,18,18)); p.drawEllipse(QRectF(9,9,6,6));
        p.drawLine(13,5,16,7); return;
    case Symbol::Folder:
        path.moveTo(2,8); path.lineTo(2,6); path.quadTo(2,4,4,4); path.lineTo(9,4);
        path.lineTo(12,7); path.lineTo(20,7); path.quadTo(22,7,22,9); path.lineTo(22,18);
        path.quadTo(22,20,20,20); path.lineTo(4,20);path.quadTo(2,20,2,18);path.closeSubpath();
        p.drawLine(2,10,22,10);break;
    case Symbol::File:
        path.moveTo(5,21);path.lineTo(5,3);path.lineTo(14,3);path.lineTo(19,8);
        path.lineTo(19,21);path.closeSubpath();path.moveTo(14,3);path.lineTo(14,8);path.lineTo(19,8);
        p.drawLine(9,13,15,13);p.drawLine(9,17,13,17);break;
    case Symbol::Shield:
        path.moveTo(12,2);path.lineTo(3.5,5.5);path.quadTo(3,18,12,22);
        path.quadTo(21,18,20.5,5.5);path.closeSubpath();
        path.moveTo(8.5,12);path.lineTo(11,14.5);path.lineTo(16,9);break;
    case Symbol::Admin: {
        // A solid shield with a keyhole, distinct from the read-only checkmark.
        path.moveTo(12,1);path.lineTo(2.5,4.7);path.lineTo(2.5,10);
        path.cubicTo(2.5,16,6.9,20.9,12,23);
        path.cubicTo(17.1,20.9,21.5,16,21.5,10);path.lineTo(21.5,4.7);path.closeSubpath();
        QPainterPath key;
        key.addEllipse(QPointF(12,9.5),2.75,2.75);
        key.addRect(QRectF(10.8,10,2.4,6.3));
        key.setFillRule(Qt::WindingFill);
        QLinearGradient face(0,1,0,23);
        face.setColorAt(0,color.lighter(123));
        face.setColorAt(1,color.darker(110));
        p.fillPath(path.subtracted(key),face);
        return;
    }
    case Symbol::Scan:
        p.drawArc(QRectF(3,3,18,18),-132*16,263*16);
        path.moveTo(4,4);path.lineTo(4,10);path.lineTo(10,10);
        path.moveTo(4,10);path.lineTo(5,8);break;
    case Symbol::Stop:
        p.setBrush(color);p.drawRoundedRect(QRectF(6,6,12,12),theme::radius(2),theme::radius(2));return;
    case Symbol::Chevron:
        path.moveTo(9,6);path.lineTo(15,12);path.lineTo(9,18);break;
    case Symbol::Search:
        p.drawEllipse(QRectF(3,3,13,13));p.drawLine(15,15,21,21);return;
    case Symbol::Filter:
        for (int y:{5,12,19}) {
            const int x=y==12?15:9;
            p.drawLine(3,y,x-3,y);p.drawLine(x+3,y,21,y);
            p.drawEllipse(QPointF(x,y),2.5,2.5);
        }
        return;
    case Symbol::Warning:
        path.moveTo(12,3);path.lineTo(22,21);path.lineTo(2,21);path.closeSubpath();
        p.drawLine(12,10,12,14);p.drawPoint(12,17);break;
    case Symbol::Layers:
        path.moveTo(2,7);path.lineTo(12,2);path.lineTo(22,7);path.lineTo(12,12);path.closeSubpath();
        for (int y:{12,17}) {path.moveTo(2,y);path.lineTo(12,y+5);path.lineTo(22,y);}break;
    case Symbol::Info:
        p.drawEllipse(QRectF(3,3,18,18));p.drawPoint(12,8);p.drawLine(12,12,12,16);return;
    }
    p.drawPath(path);
}

class SymbolIcon final : public QIconEngine {
    Symbol mark;
    Tint tint;
    bool navigation;
public:
    SymbolIcon(Symbol mark,Tint tint,bool nav=false):mark(mark),tint(tint),navigation(nav){}
    QIconEngine *clone() const override {return new SymbolIcon(mark,tint,navigation);}
    QPixmap pixmap(const QSize &size,QIcon::Mode mode,QIcon::State state) override {
        QPixmap pix(size);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        paint(&p,pix.rect(),mode,state);
        p.end();
        return pix;
    }
    void paint(QPainter *p,const QRect &area,QIcon::Mode mode,QIcon::State state) override {
        const int side=qMin(area.width(),area.height());
        const bool selectedTab=state==QIcon::On && mark!=Symbol::Shield;
        auto ink=colors.*tint;
        if (mode==QIcon::Disabled) ink=colors.muted;
        else if (theme::developer()) {
            // An expanded tree node is also On, but its background stays dark.
            if (navigation) ink=state==QIcon::On || mode==QIcon::Selected?axi::outline:colors.secondary;
            else if (tint==&Palette::page || (state==QIcon::On && (mark==Symbol::Shield || mark==Symbol::Filter)))
                ink=axi::outline;
        }
        else if (selectedTab && theme::current()==Theme::Skyline) ink=colors.accent;
        paintSymbol(*p,mark,ink,area.left()+(area.width()-side)/2,area.top()+(area.height()-side)/2,side);
    }
};

// A QLabel normally holds only the raster from the first theme. Render again
// on a style or scale change. An empty icon follows the application logo.
class Picture final : public QLabel {
    QIcon image;
    int side;
    void refresh() {
        const auto source=image.isNull()?QApplication::windowIcon():image;
        setPixmap(source.pixmap(QSize(side,side),devicePixelRatioF()));
    }
    bool event(QEvent *event) override {
        const bool handled=QLabel::event(event);
        if (event->type()==QEvent::StyleChange) refresh();
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        if (event->type()==QEvent::DevicePixelRatioChange) refresh();
#endif
        return handled;
    }
public:
    Picture(QIcon image,int side):image(image),side(side){refresh();}
};
}

QIcon icon(Symbol mark,Tint tint) {return QIcon(new SymbolIcon(mark,tint));}
QIcon navigationIcon(Symbol mark,Tint tint) {return QIcon(new SymbolIcon(mark,tint,true));}
QLabel *picture(QIcon image,int size) {return new Picture(image,size);}
void paintSymbol(QPainter &p,Symbol mark,QColor color,int x,int y,int size) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(x,y);
    p.scale(size/24.,size/24.);
    if (theme::developer()) axi::glyph(p,mark,color);
    else glyph(p,mark,color);
    p.restore();
}

QString display(const std::string &raw) {
    auto s=QString::fromUtf8(raw);
    return s.replace('\n',QStringLiteral("↵")).replace('\r',QStringLiteral("␍")).replace('\t',QStringLiteral("⇥"));
}
QString formatName(const Volume &v) {return display(v.format.empty()?v.fs:v.format);}
QString driveName(const Volume &m) {
    if (!m.drive.empty()) return display(m.drive);
    if (m.source.empty()) return "Unknown";
    return display(m.source).section('/',-1);
}
QString driveMount(const Volume &m) {
    return driveName(m)+"  ·  "+display(m.path);
}
QString mountInfo(const Volume &m) {
    auto title=driveName(m);
    if (!m.label.empty()) title+="  ·  "+display(m.label);
    title+=m.external?"  ·  External":"  ·  Internal";
    title+="  ·  "+formatName(m);
    title+="\nMounted at "+display(m.path)+"  ·  "+display(m.source);
    if (m.root!="/" && !m.root.empty()) title+="  ·  "+display(m.root);
    return title;
}
Tint driveTint(const Volume &m) {return m.external?&Palette::snapshot:&Palette::drive;}
QColor driveColor(const Volume &m) {return colors.*driveTint(m);}
QString number(uint64_t n) { return QLocale(QLocale::English).toString(qulonglong(n)); }
QString amount(uint64_t n,SizeFormat format) {
    static const char *binary[]={"B","KiB","MiB","GiB","TiB","PiB","EiB"};
    static const char *decimal[]={"B","kB","MB","GB","TB","PB","EB"};
    const int step=format.decimal?1000:1024;
    double value=n;
    int u=0;
    while (value>=step && u<6) {value/=step; ++u;}
    const int precision=format.precision<0?(value<10?2:1):format.precision;
    return QString::number(value,'f',u?precision:0)+" "+(format.decimal?decimal:binary)[u];
}

QString entryType(const Entry &e) {
    const bool dir=e.has(Directory);
    if (e.has(Duplicate)) return dir?"Alias":"Hard link";
    if (e.missingBlocks()) return e.has(InSnapshot)?"Snapshot file · Partial":"File · Partial";
    if (e.has(SnapshotRoot)) return e.has(Partial)?"Partial snapshot":"Snapshot";
    if (e.has(InSnapshot)) return dir?"Snapshot dir":"Snapshot file";
    if (e.has(ContainsSnapshots)) return e.has(Partial)?"Live only · Partial":"Live only";
    if (e.has(Partial)) return "Partial directory";
    if (e.has(Condensed)) return "Condensed";
    return dir?"Directory":"File";
}

QString entrySizeNote(const Entry &e) {
    QString note="Allocated  ·  ";
    note+=e.missingBlocks()?QStringLiteral("Unavailable"):number(e.bytes)+" bytes including shared blocks";
    note+="\nApparent  ·  ";
    if (e.apparent==unknownSize) note+="Unavailable";
    else note+=number(e.apparent)+(e.has(Directory)?" bytes in files":" bytes of file length");
    if (e.has(InSnapshot))
        note+="\nSnapshot references can share storage with live files and other snapshots.\nExclusive storage is unknown.";
    if (e.has(ContainsSnapshots))
        note+="\nThis size excludes nested snapshots. Expand to browse retained entries.";
    if (e.has(Partial) && e.has(Directory)) note+="\nSome measurements were skipped.";
    if (e.has(Condensed)) note+="\nSize includes entries counted without individual rows.";
    if (e.has(Duplicate)) note+="\nAlready counted under another path.";
    return note;
}

QString elapsedText(qint64 milliseconds) {
    const auto seconds=milliseconds/1000;
    if (seconds<60) return QString::number((milliseconds/100)/10.,'f',1)+" s";
    const auto hours=seconds/3600;
    return (hours?QString::number(hours)+"h ":QString())+
        QString::number(seconds/60%60)+"m "+QString::number(seconds%60)+"s";
}

QString durationText(uint64_t ns) {
    if (ns<1000) return "<1 µs";
    if (ns<1'000'000) return QString::number(ns/1000)+" µs";
    if (ns<1'000'000'000) return QString::number(ns/1e6,'f',ns<10'000'000?2:0)+" ms";
    return elapsedText(ns/1'000'000);
}

Summary::Summary(QWidget *p):QWidget(p) {
    setObjectName("summary");
    setFixedHeight(96);
    setTargeted(false);
}
void Summary::setTargeted(bool value) {
    targeted=value;
    const QString usage=targeted?
        "Space used counts allocated blocks for live files and folders in this selection.\n"
        "Identified snapshots are excluded. Shared blocks can appear more than once.\n"
        "Partial means some entries could not be counted or classified, or the scan stopped.\n"
        "See Scan details for whole-filesystem usage.\n":
        "Space used counts each measured filesystem once, including snapshots and protected data.\n"
        "Partial means some mounts could not be measured. See Scan details for the list.\n"
        "Query time adds up the fstatvfs() calls across mounts.\n";
    setToolTip(usage+"Each counter shows when it last changed, measured from the start of the folder scan.\n"
               "Paused time is excluded. A dash means the measurement is unavailable.");
}
void Summary::set(const ScanSummary &value) {
    values=value;
    ready=true;
    const auto &t=value.times;
    auto last=[](uint64_t ns) {
        return ns==noTime?QStringLiteral("—"):"Last at "+durationText(ns);
    };
    if (targeted) {
        if (value.hasUsage()) notes[0]="Live files and folders";
        else if (value.counts.files || value.counts.dirs) notes[0]="Available after scan";
        else notes[0]=value.partialUsage?"No entries counted":"";
    } else {
        notes[0]=value.hasUsage()?QStringLiteral("Queried via fstatvfs()"):QString();
        if (t.query!=noTime) notes[0]="Queried via fstatvfs() · "+durationText(t.query);
    }
    notes[1]=last(t.dirs);
    notes[2]=last(t.files);
    notes[3]=last(t.skipped);
    auto usage=value.hasUsage()?amount(value.used,format):QStringLiteral("unavailable");
    if (value.capacity) usage+=" of "+amount(value.capacity,format);
    setAccessibleName((value.partialUsage?"Space used (partial) ":"Space used ")+usage+" "+notes[0]+", "+number(value.counts.dirs)+" directories "+notes[1]+
        ", "+number(value.counts.files)+" files "+notes[2]+", "+number(value.counts.skipped)+" skipped "+notes[3]);
    update();
}
void Summary::paintEvent(QPaintEvent *) {
    QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
    const bool skyline=theme::current()==Theme::Skyline;
    const bool developer=theme::developer();
    if (developer) {
        axi::panel(p,rect());
    } else if (skyline) {
        p.setBrush(colors.panel);p.setPen(colors.border);
        p.drawRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5));
        const qreal h=height(),w=width();
        p.setPen(Qt::NoPen);
        p.setBrush(colors.raised);
        p.drawPolygon(QPolygonF{{w-124,h-1},{w-70,1},{w-1,1},{w-1,h-1}});
        // Keep the slanted edge clear of the last counter on narrow windows.
        if (w>=1150) {
            p.setBrush(theme::skyline::blue);
            p.drawPolygon(QPolygonF{{w-68,h-1},{w-14,1},{w-1,1},{w-1,h-1}});
            p.setBrush(colors.link);
            p.drawPolygon(QPolygonF{{w-54,h-1},{w-1,3},{w-1,h-1}});
        }
    } else {
        p.setBrush(colors.panel);p.setPen(colors.border);
        p.drawRoundedRect(rect().adjusted(0,0,-1,-1),14,14);
    }
    const auto &totals=values.counts;
    const struct {QString label,value;Symbol icon;QColor color;} cells[]={
        {values.partialUsage?"Space used · Partial":"Space used",values.hasUsage()?amount(values.used,format):QStringLiteral("—"),Symbol::Disk,values.partialUsage?colors.warning:colors.drive},
        {"Directories",number(totals.dirs),Symbol::Folder,colors.folder},
        {"Files",number(totals.files),Symbol::File,colors.link},
        {"Skipped",number(totals.skipped),Symbol::Warning,ready && totals.skipped ? colors.warning : colors.muted}};
    // Give the capacity and query note room while preserving aligned baselines.
    const bool compact=width()<930;
    const int first=width()/4+48;
    const int offset=compact?12:22;
    const int side=compact?34:41;
    for (int i=0;i<4;++i) {
        const int x=i?first+(i-1)*(width()-first)/3:0;
        const int end=first+i*(width()-first)/3;
        if(i) {p.setPen(QPen(colors.line,developer?axi::hairline:1));p.drawLine(x,21,x,height()-21);}
        auto &c=cells[i];
        auto base=c.color,icon=c.color;
        if (skyline) {
            if (c.color==colors.warning) base=theme::skyline::yellow;
            else if (i==0) base=theme::skyline::navy;
            else if (i==1) base=theme::skyline::blue;
            else if (i==2) base=theme::skyline::cyan;
            else base=QColor("#ededeb");
            icon=theme::skyline::tileText(colors,base);
        } else if (developer) {
            base=colors.page;
            if (i==3 && totals.skipped) {base=axi::warn;icon=axi::outline;}
        } else base.setAlpha(24);
        p.setPen(Qt::NoPen);p.setBrush(base);p.drawRoundedRect(QRect(x+offset,(height()-side)/2,side,side),theme::radius(11),theme::radius(11));
        paintSymbol(p,c.icon,icon,x+offset+(side-23)/2,36,23);
        const int start=x+offset+side+(compact?10:14);
        const int available=end-start-10;
        auto caption=face(developer?12:13,developer?QFont::Black:QFont::Medium);
        if (developer) caption.setLetterSpacing(QFont::AbsoluteSpacing,1.1);
        p.setFont(caption);
        p.setPen(!i && values.partialUsage?colors.warning:colors.muted);
        p.drawText(start,25,developer?c.label.toUpper():c.label);
        const auto suffix=i==0 && values.capacity?"of "+amount(values.capacity,format):QString();
        const auto small=face(12);
        const int reserved=suffix.isEmpty()?0:QFontMetrics(small).horizontalAdvance(suffix)+7;
        auto str=ready ? c.value : QStringLiteral("—");
        auto f=face(25,developer?QFont::Black:QFont::DemiBold);
        while (QFontMetrics(f).horizontalAdvance(str)>available-reserved && f.pixelSize()>14)
            f.setPixelSize(f.pixelSize()-1);
        p.setFont(f);p.setPen(colors.ink);p.drawText(start,56,str);
        const int after=start+p.fontMetrics().horizontalAdvance(str)+7;
        p.setFont(small);p.setPen(colors.muted);
        if (!suffix.isEmpty()) p.drawText(after,56,suffix);
        if (ready) {
            auto note=notes[i];
            if (!i && p.fontMetrics().horizontalAdvance(note)>available) note.remove("Queried via ");
            p.drawText(start,78,p.fontMetrics().elidedText(note,Qt::ElideRight,available));
        }
    }
}

Rank::Rank(bool folder,int rank):folder(folder),rank(rank) {
    setMinimumHeight(56);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
}
void Rank::fill(const Report *report,Id row,uint64_t peak,int ancestor,SizeFormat format,
                std::optional<uint64_t> directBytes,SizeMetric metric) {
    id=row;setEnabled(id!=none);
    inside=ancestor;
    if (report && row!=none) {
        const auto &entry=report->items[id];
        const auto &mount=report->volumes[entry.volume];
        drive=driveName(mount);
        driveTintRole=driveTint(mount);
        partial=entry.has(Partial);
        title=display(report->name(row));
        location=display(report->path(entry.parent));
        const auto size=directBytes.value_or(entry.size(metric));
        const QString measure=metric==SizeMetric::Apparent?"apparent":"allocated";
        bytes=amount(size,format);
        ratio=peak?double(size)/double(peak):0;
        QString note=entrySizeNote(entry);
        if (directBytes) {
            const QString label=report->indexedRanking(DirectoryMode::Direct)?"Indexed direct files":"Direct files";
            note=label+"  ·  "+number(size)+" bytes "+measure+"\nEntire folder  ·  "+note;
        }
        setToolTip(display(report->path(id))+"\n"+mountInfo(mount)+"\n"+note+
            "\nClick to show in Drive tree. Right-click to open the location.");
        setAccessibleName(QString::number(rank)+". "+title+"  "+entryType(entry)+"  "+
                          (directBytes?"Direct contents  ":"")+bytes+" "+measure+"  "+driveMount(mount));
        setAccessibleDescription(note);
    } else {
        title.clear(); location.clear(); bytes.clear(); drive.clear();
        setToolTip({});setAccessibleName({});setAccessibleDescription({});
    }
    update();
}
void Rank::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    const QColor accent=folder?colors.folder:colors.link;
    const bool developer=theme::developer();
    if (rank>1) {p.setPen(QPen(colors.line,developer?axi::hairline:1));p.drawLine(1,0,width()-1,0);}
    const int mid=height()/2;
    if (id==none) {
        if (rank==1) {
            p.setFont(face(14));p.setPen(colors.muted);
            p.drawText(rect(),Qt::AlignCenter,folder?"No directories to show":"No files to show");
        }
        return;
    }
    bool hover=underMouse()||hasFocus();
    if (hover) {
        QColor bg=developer?colors.raised:accent;
        if (!developer) bg.setAlpha(16);
        p.setBrush(bg);p.setPen(hasFocus()?accent:QColor(Qt::transparent));
        p.drawRoundedRect(rect().adjusted(0,2,-1,-2),theme::radius(8),theme::radius(8));
    }
    p.setPen(colors.muted);p.setFont(face(13,QFont::Medium));p.drawText(2,mid-18,23,28,Qt::AlignCenter,QString::number(rank));
    p.setFont(face(14,QFont::DemiBold));p.setPen(colors.ink);
    int w=width()-42;
    int sizeWidth=p.fontMetrics().horizontalAdvance(bytes)+16;
    int indent=0;
    if (inside) {
        p.setPen(colors.folder);p.setFont(face(12,QFont::Medium));
        auto hint=QString("↳ In #%1").arg(inside);
        indent=p.fontMetrics().horizontalAdvance(hint)+9;
        p.drawText(34,mid-25,indent,21,Qt::AlignVCenter,hint);
        p.setFont(face(14,QFont::DemiBold));p.setPen(colors.ink);
    }
    p.drawText(34+indent,mid-25,w-sizeWidth-indent,21,Qt::AlignVCenter,
        p.fontMetrics().elidedText(title,Qt::ElideMiddle,w-sizeWidth-indent));
    p.setPen(accent);p.drawText(34,mid-25,w,21,Qt::AlignVCenter|Qt::AlignRight,bytes);
    p.setFont(face(12,QFont::Medium));
    auto disk=p.fontMetrics().elidedText(drive,Qt::ElideMiddle,w/3);
    int tag=p.fontMetrics().horizontalAdvance(disk)+12;
    const auto driveInk=developer?axi::meta:colors.*driveTintRole;
    if (developer) {
        p.setPen(QPen(driveInk,axi::hairline));
        p.setBrush(colors.page);
    } else {
        QColor tint=driveInk;tint.setAlpha(26);
        p.setPen(Qt::NoPen);p.setBrush(tint);
    }
    p.drawRoundedRect(QRect(34,mid-3,tag,18),theme::radius(5),theme::radius(5));
    p.setPen(driveInk);
    p.drawText(34,mid-3,tag,18,Qt::AlignCenter,disk);
    p.setFont(face(12));p.setPen(colors.muted);
    p.drawText(42+tag,mid-3,w-tag-23,18,Qt::AlignVCenter,
        p.fontMetrics().elidedText((partial?"Partial  ·  ":"")+location,Qt::ElideMiddle,w-tag-23));
    if (hover || developer) paintSymbol(p,Symbol::Chevron,colors.muted,width()-21,mid-1,14);
    const int barY=std::min(mid+20,height()-7);
    p.setPen(Qt::NoPen);p.setBrush(theme::track());p.drawRoundedRect(QRectF(34,barY,w,4),theme::radius(2),theme::radius(2));
    if (ratio>0) {
        const auto length=std::max(4.,w*ratio);
        if (developer) {
            p.fillRect(QRectF(34,barY,length,4),colors.accent);
            return;
        }
        QLinearGradient g(34,0,34+length,0);
        const bool skyline=theme::current()==Theme::Skyline;
        g.setColorAt(0,skyline?colors.link:folder?colors.end:colors.accent);
        g.setColorAt(1,skyline?theme::skyline::blue:accent);
        p.setBrush(g);p.drawRoundedRect(QRectF(34,barY,length,4),theme::radius(2),theme::radius(2));
    }
}

}
