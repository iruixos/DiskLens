#pragma once
#include "preference.hpp"
#include <QElapsedTimer>
#include <QIcon>
#include <QTimer>
#include <QWidget>

namespace lens {
class ScanDial final : public QWidget {
    QTimer frames;
    QElapsedTimer clock;
    qint64 elapsed=0;
    Indicator indicator=Indicator::Circular;
    bool admin=false, running=false, reducedMotion=false;
    QIcon emblem;
    QPixmap face;
    void drawFace(int diameter);
    void animate(bool active);
    void describe();
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void paintEvent(QPaintEvent *) override;
public:
    ScanDial();
    QSize sizeHint() const override {return {220,220};}
    void setIndicator(Indicator choice);
    void beginScan(const QIcon &mark,bool administrator,bool reduced=false);
    void setRunning(bool active);
};
}
