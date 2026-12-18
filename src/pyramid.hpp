#pragma once
class QPainter;

namespace lens {
// Paint one frame in the same centred 220 × 220 space as the circular dial.
void paintPyramid(QPainter &p,double seconds,bool admin);
}
