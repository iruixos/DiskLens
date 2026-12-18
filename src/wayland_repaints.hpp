#pragma once
#include <QApplication>
#include <QEvent>
#include <QWidget>
#include <cmath>

namespace lens {
// With two scales, Qt Wayland can clear a different rectangle from the one
// Qt Widgets paints. For example, 24 * 1.10 * 1.35 rounds to pixel 36, but
// rounding after each step starts the clear at 35. Repaint the whole surface
// in the pending frame so no transparent strip survives between siblings.
class WaylandRepaints final : public QObject {
    const qreal appScale;
public:
    explicit WaylandRepaints(qreal scale,QObject *parent=nullptr):QObject(parent),appScale(scale) {}
    static void install() {
        const auto scale=qgetenv("QT_SCALE_FACTOR").toDouble();
        if (QApplication::platformName().startsWith("wayland") && scale>0 &&
            std::isfinite(scale) && !qFuzzyCompare(scale,std::round(scale)))
            qApp->installEventFilter(new WaylandRepaints(scale,qApp));
    }
    bool eventFilter(QObject *object,QEvent *event) override {
        if (event->type()!=QEvent::UpdateRequest || !object->isWidgetType()) return false;
        auto window=static_cast<QWidget *>(object);
        if (!window->isWindow() || !window->isVisible() ||
            qFuzzyCompare(window->devicePixelRatioF(),appScale)) return false;
        window->update();
        // A flush with no remaining damage can post another request here.
        // The request being delivered already covers it, including on resize.
        QCoreApplication::removePostedEvents(window,QEvent::UpdateRequest);
        return false;
    }
};
}
