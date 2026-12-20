#include "axi.hpp"
#include "brandcredit.hpp"
#include "widgets.hpp"
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionButton>
#include <cmath>

namespace lens::axi {
namespace {
bool reduceMotion=false;

// The saved RGB and the picker chip are always exact. All twelve Axi colours
// work unchanged under dark lettering. For arbitrary colours, lighten only
// until the fill can carry that lettering, or small type can sit on raised.
QColor readable(QColor sample,QColor background) {
    auto luminance=[](QColor c) {
        auto linear=[](double v){return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);};
        return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
    };
    const auto minimum=(luminance(background)+.05)*4.5-.05;
    for (int i=0;i<100;++i) {
        const auto value=theme::mix(sample,text,i/100.);
        if (luminance(value)>=minimum) return value;
    }
    return text;
}
}

Palette palette(unsigned highlight) {
    const auto rgb=QColor::fromRgb(highlight);
    const auto fill=readable(rgb,outline),link=readable(rgb,raised);
    Palette c{"The Developer",ground,surface,raised,rule,rule,raised,
        text,dim,dim,fill,fill,fill,link,link,link,meta,
        ok,warn,danger,warn,faint,{}, {raised,faint,surface,rule,dim,ground}};
    c.categories.fill(link);
    return c;
}

void setReducedMotion(bool reduced) {reduceMotion=reduced;}
bool lift(const QWidget &widget) {
    return widget.underMouse() && widget.isEnabled() && !reduceMotion && allowsMotion(widget);
}

void panel(QPainter &p,QRect rect) {
    const auto face=rect.adjusted(0,0,-panelOffset,-panelOffset);
    p.fillRect(face.translated(panelOffset,panelOffset),outline);
    p.fillRect(face,outline);
    p.fillRect(face.adjusted(panelBorder,panelBorder,-panelBorder,-panelBorder),surface);
}

// Keep the hit rectangle fixed. The face moves into its two-pixel gutter
// while the block deepens on the opposite side. No relayout on hover.
QRect control(QPainter &p,QRect rect,QColor fill,bool blocked,bool hover,bool down,bool focus) {
    const int offset=down?0:(blocked?controlOffset:0)+(hover?controlOffset:0);
    const int shift=down?1:hover?-2:0;
    const auto face=rect.adjusted(2,2,-4,-4).translated(shift,shift);
    if (offset) p.fillRect(face.translated(offset,offset),outline);
    p.fillRect(face,focus?text:outline);
    p.fillRect(face.adjusted(controlBorder,controlBorder,-controlBorder,-controlBorder),fill);
    return face;
}

void button(QPushButton &b,QStyle &style) {
    QPainter p(&b);
    QStyleOptionButton opt;
    opt.initFrom(&b);
    opt.text=b.text();
    opt.icon=b.icon();
    opt.iconSize=b.iconSize();
    // The stylesheet defines the primary actions. Checked/filtered state
    // comes from the underlying button so mouse and keyboard use one path.
    const bool primary=b.palette().color(QPalette::Button)==colors.accent;
    const bool filled=b.isEnabled() && (primary || b.isChecked() || b.property("tone")=="filtered");
    const bool admin=b.objectName()=="admin" && b.isChecked();
    const auto ink=!b.isEnabled()?faint:filled?outline:text;
    const auto fill=filled?(admin?warn:colors.accent):b.underMouse() && b.isEnabled()?raised:ground;
    opt.rect=control(p,b.rect(),fill,filled,lift(b),b.isDown(),b.hasFocus());
    opt.palette.setColor(QPalette::ButtonText,ink);
    opt.palette.setColor(QPalette::Text,ink);
    opt.state.setFlag(QStyle::State_On,filled);
    if (b.hasFocus()) {
        auto f=p.font();
        f.setUnderline(true);
        p.setFont(f);
    }
    style.drawControl(QStyle::CE_PushButtonLabel,&opt,&p,&b);
}

void diamond(QPainter &p,QPointF center,qreal radius,QColor fill) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);
    p.setPen(QPen(outline,hairline,Qt::SolidLine,Qt::FlatCap,Qt::MiterJoin));
    p.setBrush(fill);
    p.drawPolygon(QPolygonF{{0,-radius},{radius,0},{0,radius},{-radius,0}});
    p.restore();
}

// The upstream glyphs and the DiskLens-specific additions share a 24-unit
// canvas, a single inherited ink and square, mitered strokes.
void glyph(QPainter &p,Symbol mark,QColor ink) {
    p.setPen(QPen(ink,controlBorder,Qt::SolidLine,Qt::FlatCap,Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    auto path=[&](QPolygonF points){p.drawPolyline(points);};
    auto box=[&](double x,double y,double w,double h){p.drawRect(QRectF(x,y,w,h));};
    switch (mark) {
    case Symbol::Folder:
        p.drawPolygon(QPolygonF{{2.5,20.5},{2.5,4.5},{8.5,4.5},{11.5,7.5},{21.5,7.5},{21.5,20.5}});
        break;
    case Symbol::File:
        p.drawPolygon(QPolygonF{{5.5,2.5},{14.5,2.5},{19.5,7.5},{19.5,21.5},{5.5,21.5}});
        path({{14.5,2.5},{14.5,7.5},{19.5,7.5}});
        path({{8.5,12.5},{15.5,12.5}});
        path({{8.5,16.5},{15.5,16.5}});
        break;
    case Symbol::Disk:
        box(2.5,3.5,19,17);
        path({{2.5,14.5},{21.5,14.5}});
        path({{5.5,9.5},{9.5,9.5}});
        break;
    case Symbol::Warning:
        p.drawPolygon(QPolygonF{{12,1.5},{22.5,12},{12,22.5},{1.5,12}});
        path({{12,6.5},{12,13}});
        path({{12,15},{12,17.5}});
        break;
    case Symbol::Shield: case Symbol::Admin:
        p.drawPolygon(QPolygonF{{4.5,3.5},{19.5,3.5},{19.5,14.5},{12,22},{4.5,14.5}});
        if (mark==Symbol::Admin) path({{12,7.5},{12,15.5}});
        else path({{8,11},{11,14},{16,9}});
        break;
    case Symbol::Scan:
        path({{8.5,4.5},{19.5,4.5},{19.5,15.5}});
        path({{16.5,12.5},{19.5,15.5},{22.5,12.5}});
        path({{15.5,19.5},{4.5,19.5},{4.5,8.5}});
        path({{1.5,11.5},{4.5,8.5},{7.5,11.5}});
        break;
    case Symbol::Stop: p.fillRect(QRectF(5,5,14,14),ink); break;
    case Symbol::Search:
        p.drawPolygon(QPolygonF{{9.5,3.5},{15.5,9.5},{9.5,15.5},{3.5,9.5}});
        path({{13,13},{20.5,20.5}});
        break;
    case Symbol::Filter:
        p.drawPolygon(QPolygonF{{4.5,4.5},{19.5,4.5},{13.5,10.5},{13.5,19.5},{10.5,19.5},{10.5,10.5}});
        break;
    case Symbol::Chevron: path({{9,5.5},{15.5,12},{9,18.5}});break;
    case Symbol::Info:
        box(3.5,3.5,17,17);
        path({{12,7},{12,9}});
        path({{12,11.5},{12,17}});
        break;
    case Symbol::Layers:
        box(3.5,3.5,17,7);
        path({{2,15.5},{22,15.5}});
        path({{2,20.5},{22,20.5}});
        break;
    case Symbol::Settings:
        p.drawPolygon(QPolygonF{{5.5,5.5},{10.5,5.5},{10.5,2.5},{13.5,2.5},{13.5,5.5},{18.5,5.5},
            {18.5,10.5},{21.5,10.5},{21.5,13.5},{18.5,13.5},{18.5,18.5},{13.5,18.5},{13.5,21.5},
            {10.5,21.5},{10.5,18.5},{5.5,18.5},{5.5,13.5},{2.5,13.5},{2.5,10.5},{5.5,10.5}});
        p.setPen(Qt::NoPen);p.setBrush(ink);
        p.drawPolygon(QPolygonF{{12,10},{14,12},{12,14},{10,12}});
        break;
    case Symbol::Gauge:
        path({{3.5,19.5},{3.5,4.5},{20.5,4.5},{20.5,19.5}});
        path({{9,17},{16,10}});
        break;
    case Symbol::Home:
        p.drawPolygon(QPolygonF{{3.5,11},{12,2.5},{20.5,11},{20.5,20.5},{14.5,20.5},
            {14.5,13.5},{9.5,13.5},{9.5,20.5},{3.5,20.5}});
        break;
    case Symbol::Back:
        path({{20.5,12},{4.5,12}});
        path({{10.5,6},{4.5,12},{10.5,18}});
        break;
    case Symbol::Power:
        path({{8,5.5},{3.5,5.5},{3.5,20.5},{20.5,20.5},{20.5,5.5},{16,5.5}});
        path({{12,2},{12,13}});
        break;
    case Symbol::Display:
        box(2.5,3.5,19,13);
        path({{12,16.5},{12,20.5}});
        path({{6.5,20.5},{17.5,20.5}});
        break;
    case Symbol::Map:
        box(2.5,3.5,19,17);
        path({{12,3.5},{12,20.5}});
        path({{12,12},{21.5,12}});
        break;
    case Symbol::Types:
        path({{4.5,20.5},{4.5,12}});
        path({{12,20.5},{12,3.5}});
        path({{19.5,20.5},{19.5,8.5}});
        break;
    case Symbol::Changes:
        path({{2.5,9},{7.5,4},{12.5,9}});
        path({{7.5,4},{7.5,20}});
        path({{11.5,15},{16.5,20},{21.5,15}});
        path({{16.5,20},{16.5,4}});
        break;
    case Symbol::Themes:
        box(3.5,2.5,7,18);
        path({{10.5,14},{17.5,7},{21,10.5},{11,20.5}});
        path({{10.5,20.5},{21,20.5}});
        break;
    }
}

QString styleSheet() {
    // Qt handles layout, focus, interaction and accessibility. Reserve room
    // for the painted panel block inside the existing layout constraints.
    return QStringLiteral(R"(
    QFrame#card, QFrame#mapSide, QFrame#helperNotice {
        background:transparent; border:4px solid transparent;
        border-right-width:10px; border-bottom-width:10px;
    }
    QFrame#settingsRail { background:palette(alternate-base); border-right:4px solid @outline; }
    QFrame#settingsFooter { background:palette(alternate-base); border-top:4px solid @outline; }
    QListWidget#settingsSections::item { color:@secondary; font-weight:700; padding:8px 6px; border:3px solid transparent; }
    QListWidget#settingsSections::item:selected { background:@brand; color:@outline; border-color:@outline; }
    QListWidget#settingsSections:focus::item:selected { border-color:palette(text); }
    QLabel#heading, QLabel#settingsTitle, QLabel#readyTitle, QLabel#changeTitle,
    QLabel#updateTitle, QLabel#updateResultTitle, QLabel#profileCaption { font-weight:900; }
    QLabel#heading { font-size:19px; }
    QLabel#settingsTitle, QLabel#readyTitle { font-size:24px; }
    QTabBar#tabs { background:palette(alternate-base); }
    QTabBar#tabs::tab { background:palette(alternate-base); border:3px solid transparent;
        font-weight:700; color:@secondary; padding:9px 3px; }
    QTabBar#tabs[tone="compact"]::tab { padding:9px 3px; }
    QTabBar#tabs::tab:hover { background:palette(button); color:palette(text); }
    QTabBar#tabs::tab:selected { color:@outline; background:@brand; border-color:@outline; }
    QTabBar#tabs::tab:focus { border-color:palette(text); text-decoration:underline; }
    QTabBar#rankLimit::tab, QTabBar#rankScope::tab, QTabBar#mapScope::tab,
    QTabBar#typeScope::tab, QTabBar[changes="true"]::tab, QTabBar#profileTabs::tab {
        padding:3px 10px; font-size:13px; font-weight:700;
        border:3px solid @outline; background:palette(window); color:@secondary;
    }
    QTabBar#rankLimit::tab:hover, QTabBar#rankScope::tab:hover, QTabBar#mapScope::tab:hover,
    QTabBar#typeScope::tab:hover, QTabBar[changes="true"]::tab:hover, QTabBar#profileTabs::tab:hover {
        background:palette(button); color:palette(text); border-color:@outline;
    }
    QTabBar#rankLimit::tab:selected, QTabBar#rankScope::tab:selected, QTabBar#mapScope::tab:selected,
    QTabBar#typeScope::tab:selected, QTabBar[changes="true"]::tab:selected, QTabBar#profileTabs::tab:selected {
        background:@brand; color:@outline; border-color:@outline;
    }
    QTabBar#rankLimit::tab:focus, QTabBar#rankScope::tab:focus, QTabBar#mapScope::tab:focus,
    QTabBar#typeScope::tab:focus, QTabBar[changes="true"]::tab:focus, QTabBar#profileTabs::tab:focus {
        border-color:palette(text); text-decoration:underline;
    }
    QTreeView, QPlainTextEdit, QTextEdit#releaseNotes {
        border:4px solid @outline; background:palette(alternate-base);
        alternate-background-color:palette(alternate-base);
    }
    QTreeView::item { border-bottom:2px solid @line; }
    QTreeView::item:selected { background:palette(button); border-bottom-color:@brand; color:palette(text); }
    QHeaderView::section { background:palette(button); color:palette(text); border-bottom:2px solid @line; font-weight:800; }
    QTreeView:focus, QTreeWidget#typeTable:focus, QTreeWidget#ageChart:focus,
    QTreeWidget#summaryFolders:focus, QTreeWidget#visibleDrives:focus, QPlainTextEdit:focus {
        border:4px solid @outline; border-bottom-color:@link;
    }
    QFrame#itemTotals { border:2px solid @line; }
    QLineEdit, QComboBox, QDateEdit {
        background:palette(window); border:3px solid @outline; padding-top:6px; padding-bottom:6px;
    }
    QComboBox#directoryMode, QComboBox#rankMetric, QComboBox#changeMetric {
        padding:0px 24px 0px 8px; font-weight:700;
    }
    QComboBox QAbstractItemView, QMenu { background:palette(alternate-base); border:4px solid @outline; }
    QLineEdit:focus, QComboBox:focus, QDateEdit:focus { border-color:palette(link); }
    QMenu::item:selected:enabled { background:palette(button); color:palette(text); }
    QToolTip { background:@outline; border:2px solid @line; }
    QDialog QCheckBox::indicator, QTreeWidget#targetMounts::indicator, QTreeWidget#visibleDrives::indicator {
        width:20px; height:20px;
    }
    QDialog QCheckBox:focus { color:@link; }
    QPushButton { font-size:13px; font-weight:800; }
    QPushButton#highlightApply, QPushButton#scan:pressed { background:@brand; color:@outline; }
    QLabel#tag { background:palette(alternate-base); color:@meta; border:2px solid @meta; }
    QLabel#scanNotice { background:@brand; color:@outline; border:3px solid @outline; }
    )").replace("@outline",outline.name()).replace("@meta",meta.name());
}
}
