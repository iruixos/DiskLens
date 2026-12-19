#pragma once
#include "theme.hpp"

class QPainter;
namespace lens {
void paintThemeArt(QPainter &p,qreal left,Theme id,const Palette &c);
}
