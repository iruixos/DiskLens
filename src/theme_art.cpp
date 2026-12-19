#include "theme_art.hpp"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <vector>

namespace lens {
namespace {
QColor alpha(QColor color, int opacity) {
    color.setAlpha(std::clamp(opacity, 0, 255));
    return color;
}

void spark(QPainter &p, QPointF pt, QColor color, double radius) {
    QRadialGradient glow(pt, radius);
    glow.setColorAt(0, color);
    glow.setColorAt(1, alpha(color, 0));
    p.setBrush(glow);
    p.drawEllipse(pt, radius, radius);
}

void atlas(QPainter &p, qreal left, const Palette &c) {
    p.save();
    // Map grid beneath the ink, with a route cutting across the contours.
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(alpha(c.link, 24), .75));
    for (int x = -2200; x < 260; x += 50) p.drawLine(x, -90, x, 90);
    for (int y = -75; y <= 75; y += 50) p.drawLine(QPointF(left, y), QPointF(250, y));
    for (int x = -2200; x < 260; x += 100)
        for (int y : {-25, 75}) {
            p.setPen(QPen(alpha(c.link, 85), 1));
            p.drawLine(x, y - 3, x, y + 3);
            p.drawLine(x - 3, y, x + 3, y);
        }
    // Connected paths from a smooth height field.
    const int start = int(std::floor(left / 2)) * 2;
    auto z = [](double x, double y) {
        auto hill = [&](double a, double b, double sx, double sy) {
            return std::exp(-std::pow((x - a) / sx, 2) - std::pow((y - b) / sy, 2));
        };
        return 8 * hill(-661, -17, 146, 69) + 11 * hill(-369, 74, 173, 98) + 8 * hill(-118, -64, 101, 70) +
               6 * hill(200, 35, 97, 51) + 3 * std::sin(x * .018 + y * .019) +
               1.75 * std::cos(y * .042 - x * .015) + 1.3 * std::sin(.031 * x - .008 * y) +
               .61 * std::cos(.062 * x + .040 * y) + .2 * std::cos(x * .086 - y * .102) +
               .05 * std::sin(.18 * x + .14 * y);
    };
    std::array<QVector<QLineF>, 3> lines;
    std::vector<double> a, b;
    auto row = [&](int y, std::vector<double> &vec) {
        vec.clear();
        for (int x = start; x < 234; x += 2) vec.push_back(z(x, y));
    };
    row(-84, a);
    for (int y = -84; y < 84; y += 2) {
        row(y + 2, b);
        for (int i = 1; i < int(b.size()); ++i) {
            const double h[] = {a[i - 1], a[i], b[i], b[i - 1]};
            const int x = start + 2 * i - 2;
            static const QPointF corner[] = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
            for (int k = int(std::ceil(*std::min_element(h, h + 4))); k <= *std::max_element(h, h + 4); ++k) {
                QPointF v;
                int count = 0;
                for (int j = 0; j < 4; ++j) {
                    int l = (j + 1) % 4;
                    if ((h[j] >= k) == (h[l] >= k)) continue;
                    QPointF u = QPointF(x, y) + corner[j] + (corner[l] - corner[j]) * ((k - h[j]) / (h[l] - h[j]));
                    if (++count % 2)
                        v = u;
                    else
                        lines[k % 4 == 0 ? 0 : k % 2 ? 2 : 1].append(QLineF(v, u));
                }
            }
        }
        a.swap(b);
    }
    for (int i = 0; i < 3; ++i) {
        p.setPen(QPen(alpha(c.accent, i == 0   ? 128
                                      : i == 1 ? 91
                                               : 70),
                      i == 0 ? 1.35 : .92, Qt::SolidLine, Qt::RoundCap));
        p.drawLines(lines[i]);
    }
    QPainterPath route;
    route.moveTo(left, 8);
    route.cubicTo(-835, 6, -835, 28, -720, 34);
    route.cubicTo(-586, 49, -581, -58, -469, -31);
    route.cubicTo(-344, -5, -343, 65, -242, 27);
    route.cubicTo(-173, -1, -181, -47, -93, -24);
    p.setPen(QPen(alpha(c.page, 216), 5.2, Qt::SolidLine, Qt::RoundCap));
    p.drawPath(route);
    QPen pathPen(QColor("#c86130"), 2.35, Qt::DashLine, Qt::RoundCap);
    pathPen.setDashPattern({3, 2.5});
    p.setPen(pathPen);
    p.drawPath(route);
    for (auto pt : QPolygonF{{-720, 34}, {-469, -31}, {-242, 27}, {-93, -24}}) {
        p.setPen(QPen(c.end, 1.8));
        p.setBrush(c.page);
        p.drawEllipse(pt, 6., 6.);
        p.setBrush(c.end);
        p.setPen(Qt::NoPen);
        p.drawEllipse(pt, 2.7, 2.7);
    }
    p.restore();
}

void aurora(QPainter &p, qreal left, const Palette &c) {
    p.save();
    p.setPen(Qt::NoPen);
    auto random = [](double k) {
        double v = std::sin(k * 132.9452 + .533) * 18525.4311;
        return v - std::floor(v);
    };
    for (int i = 0; i < 310; i++) {
        QPointF pt(left + (230 - left) * random(i), -85 + random(i + 832) * 135);
        double r = .3 + .85 * random(i + 191);
        p.setBrush(alpha(c.ink, 80 + random(i + 351) * 155));
        p.drawEllipse(pt, r, r);
        if (i % 37 == 0) spark(p, pt, c.ink, 3.2);
    }
    for (int j = 1; j >= 0; --j) {
        const int edge = int(left) - 60;
        QImage sky((302 - edge) * 2, 380, QImage::Format_ARGB32_Premultiplied);
        sky.fill(Qt::transparent);
        QPainter band(&sky);
        band.scale(2, 2);
        band.translate(-edge, 95);
        for (int k = edge * 2; k < 604; ++k) {
            double x = k * .5;
            double y = (j ? -11. : 4.) + 23 * std::sin(x / 117. + j * 2.7) + 12 * std::sin(x / 53. + .9 + j) +
                       6.5 * std::cos(x / 35 + j * 1.3);
            auto col = theme::mix(c.accent, c.middle, std::clamp(.26 + .47 * std::cos(x * .008 + 1.6), 0., 1.));
            double purple = std::clamp(.21 + .92 * std::sin(.014 * x - 1.28) + j * .28, 0., 1.);
            col = theme::mix(col, c.end, purple);
            double f = .80 + .15 * random(k * .2) + .08 * std::cos(.4 * k) + .06 * std::sin(.128 * k);
            double a = std::min(1.05, f * (.81 + .25 * std::sin(x / 62. + .38 + j * .88)) * (j ? .52 : 1.));
            double length = 95 + 28 * std::cos(x / 49 + j) + 19 * random(k * .42);

            QLinearGradient g(x, y - length, x, y + 20);
            g.setColorAt(0, alpha(c.end, 0));
            g.setColorAt(.27, alpha(c.end, a * 32));
            g.setColorAt(.6, alpha(col, a * 97));
            g.setColorAt(.78, alpha(col, a * 175));
            g.setColorAt(length / (length + 20), alpha(col.lighter(118), a * 212));
            g.setColorAt(.896, alpha(col, a * 56));
            g.setColorAt(1, alpha(col, 0));
            band.fillRect(QRectF(x, -95, .5, 190), g);
        }
        band.end();
        p.save();
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.shear(j ? -.14 : -.295, 0);
        p.drawImage(QRectF(edge, -95, 302 - edge, 190), sky);
        p.restore();
    }
    for (int j = 0; j < 3; ++j) {
        auto ridge = [&](double x) {
            return 44 + j * 11 + 9 * std::sin(x / 55 + j * .87) + 4.6 * std::cos(x / 36 + j * 3.2) +
                   std::cos(x / 4) * 1.5;
        };
        QPainterPath land;
        land.moveTo(left, 86);
        for (int i = left; i < 236; ++i) land.lineTo(i, ridge(i));
        land.lineTo(235, 86);
        land.closeSubpath();
        QColor shade = j == 0 ? QColor("#20395a") : j == 1 ? QColor("#102638") : c.page;
        p.setPen(Qt::NoPen);
        p.setBrush(shade);
        p.drawPath(land);
        if (j == 0) continue;
        for (int i = left; i < 236; i += 3) {
            auto x = i + 2 * random(i * 3 + j), y = ridge(x) + 3;
            double height = (4 + random(i + j) * random(i * .84) * 24) * (j == 1 ? .55 : 1.25);
            for (int level = 0; level < 3; ++level) {
                auto w = height * (.085 + level * .032), top = y - height + height * .2 * level;
                auto bottom = top + height * (.44 + .09 * level);
                p.drawPolygon(QPolygonF{{x, top}, {x + w, bottom}, {x - w, bottom}});
            }
        }
    }
    p.restore();
}

void graphite(QPainter &p, qreal left, const Palette &c) {
    p.save();
    p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 21; ++i) {
        double y = i * 8 - 80;
        p.setPen(QPen(alpha(c.control, 24), .8));
        p.drawLine(QPointF(left, y), QPointF(246, y));
    }
    // Platter surface and sector boundaries.
    for (int disc = 0; disc < 2; disc++) {
        p.save();
        p.translate(disc ? -638. : -286., disc ? -127. : 226.);
        p.rotate(disc ? -15. : 12.);
        p.setBrush(alpha(c.page, 195));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(), 329, 329);
        p.setBrush(Qt::NoBrush);
        for (int n = 0; n < 33; ++n) {
            double r = 84 + 8 * n;
            auto ink = n % 5 ? c.drive : c.ink;
            p.setPen(QPen(alpha(ink, n % 5 ? 30 : 73), n % 5 ? .7 : 1.2));
            p.drawEllipse(QPointF(), r, r);
            if (n % 2 == 0)
                for (int j = 0; j < 44; ++j) {
                    int q = std::abs((n + 19) * (j + 7) * 83 + n * 79 + j * 317 + disc * 217);
                    if (q % 11 > 4) continue;
                    auto color = q % 31 < 4 ? c.accent : c.drive;
                    p.setPen(QPen(alpha(color, 22 + q % 45), 5.));
                    p.drawArc(QRectF(-r, -r, 2 * r, 2 * r), int(j * 360. / 44 * 16),
                              int(16 * (2.6 + q % 55 / 10.)));
                }
        }
        for (int deg = 0; deg < 360; deg += 2) {
            p.rotate(2);
            p.setPen(QPen(alpha(c.link, deg % 10 ? 93 : 199), deg % 10 ? .8 : 1.8));
            p.drawLine(QPointF(309, 0), QPointF(deg % 10 ? 314 : 323, 0));
            if (deg % 30 == 0) {
                p.setPen(QPen(alpha(c.drive, 65), 1));
                p.drawLine(84, 0, 300, 0);
            }
        }
        for (auto r : {181., 278., 328.}) {
            p.setPen(QPen(alpha(c.accent, 211), r == 278 ? 2.8 : 1.3));
            p.drawArc(QRectF(-r, -r, r * 2, r * 2), int(16 * (disc ? 242 + (r - 220) * .1 : 61 + (r - 220) * .12)),
                      int(16 * 27));
        }
        p.restore();
    }
    for (int r : {117, 149})
        for (int i = 0; i < 160; ++i) {
            p.rotate(360. / 160);
            p.setPen(QPen(alpha(c.middle, i % 5 ? 80 : 188), i % 5 ? 1 : 1.5));
            p.drawLine(r, 0, r + (i % 5 ? 3 : 8), 0);
        }
    p.restore();
}

void glass(QPainter &p, qreal left, const Palette &c) {
    p.save();
    auto rnd = [](double k) {
        double v = std::cos(k * 193.148 + .301) * 7344.48;
        return v - std::floor(v);
    };
    auto pt = [&](int i, int j) {
        return QPointF(63 * i + (j % 2) * 15 + 34 * rnd(i + 39 * j), 38 * j + 24 * rnd(j - 61 * i));
    };
    const std::array<QColor, 5> hues = {"#7ac5e1", "#ac95e0", "#75dabb", "#2379b0", "#1cbbb6"};
    for (int j = -4; j <= 3; j++)
        for (int i = int(left / 63) - 2; i <= 4; i++) {
            auto a = pt(i, j), b = pt(i + 1, j), u = pt(i, j + 1), v = pt(i + 1, j + 1);
            for (int t = 0; t < 2; ++t) {
                auto poly = t ? QPolygonF{b, v, u} : QPolygonF{a, b, u};
                int seed = i * 117 + j * 31 + 42 * t;
                QColor col = hues[int(rnd(seed) * hues.size())];
                auto amt = .16 + .5 * rnd(seed + 71) + .16 * std::cos(i * .68 + j * .32);
                auto center = poly.boundingRect().center();
                QLinearGradient g(poly[0], poly[2]);
                g.setColorAt(0, alpha(col, amt * 245));
                g.setColorAt(1, alpha(col, amt * 116));
                p.setPen(QPen(alpha(c.panel, 122), 1.1));
                p.setBrush(g);
                p.drawPolygon(poly);
                if (rnd(seed - 63) > .65) {
                    p.setBrush(alpha(c.panel, 48));
                    p.setPen(Qt::NoPen);
                    p.drawPolygon(QPolygonF{poly[0], poly[1], center});
                }
                if (rnd(seed + 35) > .937) {
                    p.setPen(QPen(alpha(c.panel, 207), 1.3));
                    p.drawLine(a - QPointF(0, 6), a + QPointF(0, 6));
                    p.drawLine(a - QPointF(5, 0), a + QPointF(5, 0));
                }
            }
        }
    p.restore();
}

// A terminal prompt and an allocation grid. The selected accent marks
// runs of occupied blocks while the surrounding surfaces stay neutral.
void developer(QPainter &p, qreal left, const Palette &c) {
    p.save();
    const QColor outline("#111317");
    p.setPen(Qt::NoPen);
    for (int row = -4; row <= 4; ++row) {
        for (int col = int(left / 20) - 1; col < 13; ++col) {
            if (col >= -4 && col <= 4) continue;
            const int k = std::abs((row + 29) * 97 + col * 7 + row * col * 13);
            if (k % 17 < 3) continue;
            const auto block = QRectF(col * 20 - 8, row * 20 - 8, 16, 16);
            p.fillRect(block.translated(2, 2), alpha(outline, 152));
            const auto ink = k % 15 < 3 ? c.accent : c.control;
            p.fillRect(block, theme::mix(c.panel, ink, .08 + .045 * (k % 7)));
        }
    }
    // Short coloured lines suggest source code without displaying a path.
    p.fillRect(QRectF(-566, -51, 353, 112), outline);
    p.fillRect(QRectF(-572, -57, 353, 112), c.panel);
    p.setPen(QPen(outline, 4));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(-572, -57, 353, 112));
    p.fillRect(QRectF(-519, -39, 2, 76), c.border);
    for (int i = 0; i < 5; i++) {
        const int y = -37 + i * 17;
        p.fillRect(QRectF(-548, y, 10, 6), c.control);
        int x = -497 + (i == 0 || i == 4 ? 0 : i == 2 ? 44 : 22);
        for (int j = 0; j < (i == 4 ? 1 : 3); ++j) {
            int w = 18 + (i * 13 + j * 38) % 75;
            p.fillRect(QRectF(x, y, w, 6), j == i % 3 ? c.accent : j == 1 ? c.link : c.control);
            x += w + 9;
        }
    }
    p.setPen(QPen(c.accent, 6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.drawPolyline(QPolygonF{{-180, -18}, {-160, 2}, {-180, 22}});
    p.drawLine(-149, 22, -120, 22);
    p.fillRect(QRectF(-66, -66, 142, 142), outline);
    p.fillRect(QRectF(-71, -71, 142, 142), c.panel);
    p.setPen(QPen(c.accent, 3));
    p.drawRect(QRectF(-71, -71, 142, 142));
    p.restore();
}
}

void paintThemeArt(QPainter &p, qreal left, Theme id, const Palette &c) {
    switch (id) {
    case Theme::Atlas:
        atlas(p, left, c);
        break;
    case Theme::Aurora:
        aurora(p, left, c);
        break;
    case Theme::Graphite:
        graphite(p, left, c);
        break;
    case Theme::SeaGlass:
        glass(p, left, c);
        break;
    case Theme::Developer:
        developer(p, left, c);
        break;
    default:
        break;
    }
}
}
