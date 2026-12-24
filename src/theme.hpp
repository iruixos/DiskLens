#pragma once
#include "preference.hpp"
#include "file_types.hpp"
#include <QColor>
#include <QBrush>

class QWidget;

namespace lens {
// UI roles are independent of the hue used by an individual theme.
struct Palette {
    const char *name;
    QColor page,panel,raised,line,border,selection;
    QColor ink,secondary,muted;
    QColor accent,middle,end;                       // logo, activity and actions
    QColor link,drive,folder,snapshot;              // text and small glyphs
    QColor good,warning,error,gold;
    QColor control;                                 // input outlines and scroll thumbs
    std::array<QColor,typeCount> categories;        // FileType order
    static constexpr size_t mapToneCount=6;
    std::array<QColor,mapToneCount> mapTiles;       // alternating Storage map fills
};
using Tint = QColor Palette::*;
// All painting happens on the GUI thread. Icons keep a role, never a snapshot
// of the colour that was active at the time the model was constructed.
extern const Palette &colors;

namespace theme {
// Skyline uses the same solid colours for map tiles, charts and wayfinding.
namespace skyline {
inline constexpr QColor red{0xff,0x17,0x01}, blue{0x2e,0xae,0xf7}, navy{0x1a,0x1f,0x7b};
inline constexpr QColor cyan{0x1d,0xdc,0xf6}, green{0x68,0xd4,0x0d}, yellow{0xff,0xd8,0x00};
inline QColor tileText(const Palette &c,QColor fill) {return fill==navy?c.panel:c.ink;}
}
const Palette &palette(Theme id);
Theme current();
void apply(Theme id=Theme::Dark,unsigned highlight=defaultHighlight);
inline bool light(Theme id) {return id==Theme::Light || id==Theme::Atlas || id==Theme::SeaGlass || id==Theme::Skyline;}
inline bool developer() {return current()==Theme::Developer;}
inline qreal radius(qreal value) {return developer()?0:current()==Theme::Skyline?qMin(2.,value):value;}
inline QColor track() {return developer()?colors.page:current()==Theme::Contrast?colors.raised:colors.border;}
void tone(QWidget *widget,const QString &name);
QColor mix(QColor a,QColor b,double fraction);
inline QBrush brand(QPointF from,QPointF to) {
    if (developer()) return colors.accent;
    QLinearGradient g(from,to);
    g.setColorAt(0,colors.accent);
    g.setColorAt(.5,colors.middle);
    g.setColorAt(1,colors.end);
    return g;
}
}
}
