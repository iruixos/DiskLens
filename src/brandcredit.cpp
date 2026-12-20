// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#include "brandcredit.hpp"
#include "theme.hpp"
#include "axi.hpp"

#include <QApplication>
#include <QAccessibleWidget>
#include <QStyle>
#include <QSettings>
#include <QStandardPaths>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleHints>
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
#include <QAccessibilityHints>
#endif

namespace lens {

bool allowsMotion(const QWidget &widget) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
    if (QApplication::styleHints()->accessibility()->motionPreference() == Qt::MotionPreference::ReducedMotion)
        return false;
#endif
    if (!widget.style()->styleHint(QStyle::SH_Widget_Animate, nullptr, &widget)) return false;
    const auto path = QStandardPaths::locate(QStandardPaths::GenericConfigLocation, "kdeglobals");
    return path.isEmpty() || QSettings(path, QSettings::IniFormat).value("KDE/AnimationDurationFactor", 1.).toDouble() > 0.;
}

namespace {
constexpr int cubeSize = 26;
constexpr int margin = 4;
constexpr int gap = 6;
const QString credit = QStringLiteral("by iruixos");

class AccessibleCredit : public QAccessibleWidget {
public:
    explicit AccessibleCredit(BrandCredit *credit) : QAccessibleWidget(credit, QAccessible::Link) {}
    QStringList actionNames() const override {
        return QAccessibleWidget::actionNames() + QStringList{pressAction()};
    }
    void doAction(const QString &action) override {
        if (action == pressAction()) static_cast<BrandCredit *>(widget())->click();
        else QAccessibleWidget::doAction(action);
    }
};

QEasingCurve bezier(QPointF first, QPointF second) {
    QEasingCurve curve(QEasingCurve::BezierSpline);
    curve.addCubicBezierSegment(first, second, {1, 1});
    return curve;
}

void transition(QVariantAnimation &animation, qreal target, int duration) {
    const qreal current = animation.currentValue().toReal();
    if (animation.endValue() == target &&
        (current == target || (duration > 0 && animation.state() == QAbstractAnimation::Running)))
        return;
    animation.stop();
    animation.setStartValue(current);
    animation.setEndValue(target);
    animation.setDuration(qRound(duration * qAbs(target - current)));
    animation.start();
}

// Coordinates and colours from the iruixos site's cube-body, cube-top and cube-lid.
void drawCube(QPainter &p, qreal lid, qreal inside) {
    static const QPolygonF top{{4,16}, {32,2}, {60,16}, {32,30}};
    static const QPainterPath rightFace = [] {
        QPainterPath face;
        face.addPolygon({{32,30}, {60,16}, {60,48}, {32,62}});
        face.closeSubpath();
        face.addPolygon({{36,34}, {42,31}, {46,35}, {50,27}, {56,24}, {49,37.5},
                         {56,44}, {50,47}, {46,43}, {42,51}, {36,54}, {43,40.5}});
        face.closeSubpath();
        return face;
    }();
    const auto ink=theme::brand({4,18},{60,41});
    const bool flat=theme::developer();
    p.setPen(Qt::NoPen);
    if (!flat) {
        p.setBrush(theme::mix(colors.page,colors.middle,.44));
        p.setOpacity(.82 * inside);
        p.drawPolygon(top);
        p.setOpacity(.22);
    }
    p.setBrush(flat?QBrush(axi::raised):ink);
    p.drawPolygon(QPolygonF{{4,25}, {32,39}, {32,62}, {4,48}});
    p.setBrush(ink);
    p.setOpacity(1);
    p.drawPolygon(QPolygonF{{4,25}, {12,29}, {12,52}, {4,48}});
    if (flat) p.setBrush(axi::faint);
    else p.setOpacity(.55);
    p.drawPolygon(QPolygonF{{12,49.5}, {32,59.5}, {32,62}, {12,52}});
    p.setBrush(ink);
    p.setOpacity(1);
    p.drawPath(rightFace);

    // Preserve the lid's back-right hinge throughout the motion.
    p.setTransform(QTransform(1 - .1 * lid, .35 * lid, .2 * lid, 1 - .7 * lid,
                              2.8 * lid, -9.8 * lid), true);
    if (flat) p.setBrush(axi::rule);
    else p.setOpacity(.34);
    p.drawPolygon(top);
    p.setBrush(ink);
    p.setOpacity(1);
    p.drawPolygon(QPolygonF{{4,16}, {32,2}, {40,6}, {12,20}, {12,23.5}, {4,19.5}});
}

}

BrandCredit::BrandCredit(QWidget *parent) : QAbstractButton(parent) {
    QAccessible::registerAccessibleInterface(new AccessibleCredit(this));
    setObjectName("brandCredit");
    setAccessibleName(credit);
    setAccessibleDescription("Open iruixos.com in your default browser");
    setToolTip("Visit iruixos.com");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    lid_.setEasingCurve(bezier({.22,.74}, {.28,1}));
    inside_.setEasingCurve(bezier({.25,.1}, {.25,1}));
    for (auto *animation : {&lid_, &inside_}) {
        animation->setStartValue(0.);
        animation->setEndValue(0.);
        connect(animation, &QVariantAnimation::valueChanged, this, [this] { update(); });
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
    connect(QApplication::styleHints()->accessibility(), &QAccessibilityHints::motionPreferenceChanged,
            this, [this] { animateLid(); });
#endif
}

void BrandCredit::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        event->accept();
        if (!event->isAutoRepeat()) click();
    } else {
        QAbstractButton::keyPressEvent(event);
    }
}

QSize BrandCredit::sizeHint() const {
    return {2 * margin + cubeSize + gap + fontMetrics().horizontalAdvance(credit),
            2 * margin + qMax(cubeSize, fontMetrics().height())};
}

bool BrandCredit::event(QEvent *event) {
    const bool handled = QAbstractButton::event(event);
    switch (event->type()) {
    case QEvent::Enter: hovered_ = true; break;
    case QEvent::Leave:
    case QEvent::Hide: hovered_ = false; break;
    case QEvent::FocusIn:
    case QEvent::FocusOut:
    case QEvent::StyleChange: break;
    default: return handled;
    }
    animateLid();
    update();
    return handled;
}

void BrandCredit::setReducedMotion(bool value) {
    reducedMotion_=value;
    animateLid();
}

void BrandCredit::animateLid() {
    const bool motion = !reducedMotion_ && allowsMotion(*this);
    const qreal target = isVisible() && (hovered_ || hasFocus()) && motion ? 1. : 0.;
    transition(lid_, target, motion ? 320 : 0);
    transition(inside_, target, motion ? 200 : 0);
}

void BrandCredit::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.save();
    painter.translate(margin, (height() - cubeSize) / 2.);
    painter.scale(cubeSize / 64., cubeSize / 64.);
    drawCube(painter, lid_.currentValue().toReal(), inside_.currentValue().toReal());
    painter.restore();
    painter.setPen(hovered_ || hasFocus() ? colors.link : colors.secondary);
    QFont linkFont = painter.font();
    linkFont.setUnderline(hovered_ || hasFocus());
    painter.setFont(linkFont);
    painter.drawText(rect().adjusted(margin + cubeSize + gap, 0, -margin, 0),
                     Qt::AlignLeft | Qt::AlignVCenter, credit);
    if (hasFocus()) {
        if (theme::developer()) {
            painter.setPen(QPen(colors.link,axi::hairline));
            painter.drawRect(rect().adjusted(1,1,-1,-1));
            return;
        }
        painter.setPen(QPen(colors.warning, 1, Qt::DotLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 4, 4);
    }
}

}
