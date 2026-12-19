#pragma once
#include "preference.hpp"
#include "file_types.hpp"
#include <QColor>
#include <QLinearGradient>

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
const Palette &palette(Theme id);
Theme current();
void apply(Theme id=Theme::Dark,unsigned highlight=defaultHighlight);
inline bool light(Theme id) {return id==Theme::Light || id==Theme::Atlas || id==Theme::SeaGlass || id==Theme::Skyline;}
inline bool developer() {return current()==Theme::Developer;}
inline qreal radius(qreal value) {return developer()?0:current()==Theme::Skyline?qMin(2.,value):value;}
inline QColor track() {return current()==Theme::Contrast?colors.raised:colors.border;}
void tone(QWidget *widget,const QString &name);
QColor mix(QColor a,QColor b,double fraction);
inline QLinearGradient brand(QPointF from,QPointF to) {
    QLinearGradient g(from,to);
    g.setColorAt(0,colors.accent);
    g.setColorAt(.5,colors.middle);
    g.setColorAt(1,colors.end);
    return g;
}
}
}
