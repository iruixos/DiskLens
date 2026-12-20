#include "scandial.hpp"
#include "pyramid.hpp"
#include "disk_stack.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QPainter>
#include <cmath>

namespace lens {
namespace {
QColor fade(QColor c,int alpha) {
    c.setAlpha(alpha);
    return c;
}
QRectF ring(qreal r) {return {-r,-r,2*r,2*r};}
}

ScanDial::ScanDial() {
    setObjectName("scanDial");
    setMinimumHeight(104);
    describe();
    frames.setInterval(33);
    connect(&frames,&QTimer::timeout,this,[this]{update();});
}

void ScanDial::describe() {
    const auto name=indicators[size_t(indicator)].title;
    setAccessibleDescription(QString("%1 %2 scan indicator. The total number of files is unknown.")
        .arg(reducedMotion?"Static":"Animated",name));
}

void ScanDial::setIndicator(Indicator choice) {
    if (indicator==choice) return;
    indicator=choice;
    describe();
    update();
}

void ScanDial::beginScan(const QIcon &mark,bool administrator,bool reduced) {
    animate(false);
    elapsed=0;
    admin=administrator;
    reducedMotion=reduced;
    describe();
    emblem=mark;
    face={};
    setRunning(true);
    update();
}

void ScanDial::setRunning(bool active) {
    running=active;
    setAccessibleName(active?"Scan in progress":"Scan paused");
    animate(active && isVisible() && !window()->isMinimized());
}

void ScanDial::showEvent(QShowEvent *) {animate(running && !window()->isMinimized());}
void ScanDial::hideEvent(QHideEvent *) {animate(false);}

void ScanDial::animate(bool active) {
    if (reducedMotion) active=false;
    if (active==frames.isActive()) return;
    if (active) {
        clock.start();
        frames.start();
    } else {
        elapsed+=clock.elapsed();
        frames.stop();
    }
}

// Cache the dial markings and centre artwork at the display's native scale.
void ScanDial::drawFace(int diameter) {
    const qreal dpr=devicePixelRatioF();
    const int pixels=qRound(diameter*dpr);
    face=QPixmap(pixels,pixels);
    face.setDevicePixelRatio(dpr);
    face.fill(Qt::transparent);
    QPainter p(&face);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(diameter*.5,diameter*.5);
    p.scale(diameter/220.,diameter/220.);
    const QColor primary=admin?colors.gold:colors.accent;
    const QColor edge=admin?colors.gold:colors.link;
    const auto style=theme::current();
    if (theme::developer()) {
        p.setPen(QPen(axi::outline,axi::panelBorder));
        p.setBrush(axi::ground);
        p.drawEllipse(ring(92));
        p.setBrush(axi::surface);
        p.drawEllipse(ring(68));
        for (int i=0;i<12;++i) {
            axi::diamond(p,{80,0},6,axi::faint);
            p.rotate(30);
        }
        emblem.paint(&p,QRect(-35,-35,70,70));
        return;
    }
    QRadialGradient halo(0,0,109);
    halo.setColorAt(0,colors.page);
    halo.setColorAt(.48,colors.page);
    halo.setColorAt(.51,fade(primary,38));
    halo.setColorAt(.76,fade(primary,13));
    halo.setColorAt(1,fade(primary,0));
    if (style!=Theme::Contrast) p.fillRect(ring(109),halo);
    p.setPen(QPen(fade(edge,65),1));
    for (int radius:{52,73,90}) p.drawEllipse(ring(radius));
    p.setPen(QPen(fade(edge,31),5));
    p.drawEllipse(ring(81));
    for (int i=0;i<120;++i) {
        const bool major=i%10==0;
        if (style==Theme::Glacier && major) {
            p.setBrush(edge);
            p.setPen(Qt::NoPen);
            p.drawPolygon(QPolygonF{{93,0},{98,-3},{104,0},{98,3}});
            p.setBrush(Qt::NoBrush);
        } else if (style==Theme::Solar) {
            p.setPen(QPen(fade(edge,major?255:138),major?2:1));
            p.drawLine(93,0,major?107:96+(i*7)%8,0);
        } else if (major || style!=Theme::Contrast) {
            p.setPen(QPen(fade(edge,major?230:91),major?2:1));
            p.drawLine(95,0,major?103:98,0);
        }
        p.rotate(3);
    }
    for (int i=0;i<4;++i) {
        p.setPen(QPen(fade(edge,155),1.5));
        p.drawArc(ring(48),-14*16,28*16);
        p.setPen(QPen(fade(edge,80),1));
        p.drawLine(0,45,0,49);
        p.rotate(90);
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    emblem.paint(&p,QRect(-31,-31,62,62));
}

void ScanDial::paintEvent(QPaintEvent *) {
    const int d=qMin(width(),height());
    if (!d) return;
    const double t=(elapsed+(frames.isActive()?clock.elapsed():0))*.001;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(width()*.5,height()*.5);
    if (indicator==Indicator::Pyramid || indicator==Indicator::DiskStack) {
        p.scale(d/220.,d/220.);
        if (indicator==Indicator::DiskStack) paintDiskStack(p,t,admin);
        else paintPyramid(p,t,admin);
        return;
    }
    if (face.width()!=qRound(d*devicePixelRatioF()) || face.devicePixelRatio()!=devicePixelRatioF())
        drawFace(d);
    p.drawPixmap(QPointF(-d*.5,-d*.5),face);
    p.scale(d/220.,d/220.);

    // The scan discovers files as it goes, so the sweeps indicate activity.
    const QColor accent=admin?colors.gold:colors.accent;
    if (theme::developer()) {
        p.rotate(-60+120*t);
        p.setPen(QPen(accent,8,Qt::SolidLine,Qt::FlatCap));
        p.drawArc(ring(80),0,90*16);
        axi::diamond(p,{80,0},11,accent);
        return;
    }
    const QColor lead=admin?theme::mix(colors.gold,colors.ink,.45):colors.end;
    const QColor light=admin?colors.gold:colors.link;
    p.save();
    p.rotate(-54+120*t);
    QConicalGradient trail(0,0,0);
    trail.setColorAt(0,lead);
    trail.setColorAt(.13,admin?colors.gold:colors.middle);
    trail.setColorAt(.32,accent);
    trail.setColorAt(.62,fade(accent,0));
    trail.setColorAt(1,fade(accent,0));
    // Keep the same pacing and pause behaviour across themes. Use the
    // header motifs in the sweep and a solid leading arc in High Contrast.
    const auto style=theme::current();
    if (style==Theme::Contrast) {
        p.setPen(QPen(lead,7,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(ring(81),0,140*16);
    } else if (style==Theme::Terminal) {
        p.setPen(QPen(trail,7,Qt::SolidLine,Qt::FlatCap));
        for (int a=0;a<224;a+=8) p.drawArc(ring(81),a*16,6*16);
    } else {
        p.setPen(QPen(trail,5,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(ring(81),0,224*16);
        if (style==Theme::Ultraviolet || style==Theme::Light) {
            p.setPen(QPen(trail,1.6));
            p.drawArc(ring(75),18*16,168*16);
            p.drawArc(ring(87),56*16,166*16);
        }
    }
    p.setPen(QPen(lead,1.4));
    p.drawArc(ring(87),3*16,34*16);
    QRadialGradient pulse(81,0,12+2*std::sin(qDegreesToRadians(120*t)));
    pulse.setColorAt(0,lead);
    pulse.setColorAt(1,fade(lead,0));
    p.setPen(Qt::NoPen);
    p.setBrush(pulse);
    if (style!=Theme::Contrast) p.drawEllipse(QPointF(81,0),14,14);
    p.setBrush(colors.ink);
    p.drawEllipse(QPointF(81,0),3,3);
    p.restore();

    p.rotate(-40*t);
    for (int i=0;i<3;++i) {
        p.setPen(QPen(fade(light,212),2));
        p.drawArc(ring(64),12*16,66*16);
        p.setPen(QPen(accent,4));
        p.drawArc(ring(64),12*16,14*16);
        p.setPen(QPen(fade(light,137),2));
        for (int a=85;a<=105;a+=5) p.drawArc(ring(64),a*16,2*16);
        p.rotate(120);
    }
}
}
