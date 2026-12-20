#pragma once

#include "theme.hpp"

class QPainter;
class QPushButton;
class QStyle;

namespace lens {
enum class Symbol;

// Native adaptation of darkharasho/axi-design. See assets/licenses/Axi.txt.
namespace axi {
inline constexpr QColor outline{0x0c,0x0e,0x12}, ground{0x15,0x18,0x1d}, surface{0x22,0x27,0x31},
    raised{0x2b,0x31,0x3d}, rule{0x3a,0x42,0x50}, text{0xf4,0xf6,0xf9}, dim{0xa7,0xb0,0xbe},
    faint{0x7c,0x86,0x95}, meta{0x4e,0xc3,0xff}, ok{0x2f,0xd3,0x8a}, warn{0xff,0x7a,0x2f},
    danger{0xff,0x52,0x52};
inline constexpr int panelBorder=4, panelOffset=6, controlBorder=3, controlOffset=3, hairline=2;

Palette palette(unsigned highlight);
QString styleSheet();
void setReducedMotion(bool reduced);
bool lift(const QWidget &widget);
void panel(QPainter &p,QRect rect);
QRect control(QPainter &p,QRect rect,QColor fill,bool blocked,bool hover,bool down,bool focus);
void button(QPushButton &button,QStyle &style);
void diamond(QPainter &p,QPointF center,qreal radius,QColor fill);
void glyph(QPainter &p,Symbol mark,QColor ink);
inline QColor tileText(QColor fill) {return fill==faint || fill==dim ? outline : text;}
// A custom grey can coincide with the neutral series, including after
// contrast correction. Use the lightest neutral in that range instead.
inline QColor comparison() {
    const auto a=colors.accent;
    return qAbs(a.red()-faint.red())<64 && qAbs(a.green()-faint.green())<64 &&
           qAbs(a.blue()-faint.blue())<64 ? text : faint;
}
}
}
