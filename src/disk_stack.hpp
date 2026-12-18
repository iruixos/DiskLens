#pragma once
class QPainter;

namespace lens {
// A single clock drives the scan view and the reduced-size settings preview.
void paintDiskStack(QPainter &p,double seconds,bool admin);
}
