#pragma once
#include "theme.hpp"

class QPainter;
namespace lens {
void paintDeveloperMark(QPainter &p,QRectF box,QColor ink,QColor background);
void paintThemeArt(QPainter &p,qreal left,Theme id,const Palette &c);
}
