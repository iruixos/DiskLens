#include "disk_stack.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace lens {
namespace {
constexpr double pi=std::numbers::pi;
constexpr double radius=86;

QRectF circle(double r) {return {-r,-r,2*r,2*r};}
QPointF polar(double r,double degrees) {
    const auto angle=degrees*pi/180;
    return {r*std::cos(angle),-r*std::sin(angle)};
}
QColor fade(QColor c,double alpha) {
    c.setAlphaF(alpha);
    return c;
}

double smooth(double t) {
    t=std::clamp(t,0.,1.);
    return t*t*(3-2*t);
}

// Orthographic projection of a cylinder. The front half of the rim is
// visible below the platter. Its index marks stay attached as it turns.
void rim(QPainter &p,double tilt,double speedAngle,QColor hue,double energy) {
    const auto h=radius*tilt;
    const auto depth=11*std::sqrt(1-tilt*tilt);
    QRectF lip(-radius,-h,2*radius,2*h);
    QPainterPath wall;
    wall.moveTo(-radius,0);
    wall.arcTo(lip,180,180);
    wall.lineTo(radius,depth);
    wall.arcTo(lip.translated(0,depth),0,-180);
    wall.closeSubpath();
    if (theme::developer()) {
        p.setBrush(energy>.5?hue:axi::rule);
        p.setPen(QPen(axi::outline,axi::panelBorder));
        p.drawPath(wall);
        return;
    }
    QLinearGradient metal(-radius,0,radius,0);
    const auto steel=theme::mix(colors.raised,hue,.3+.3*energy);
    metal.setColorAt(0,steel);
    metal.setColorAt(.13,colors.page);
    metal.setColorAt(.45,steel);
    metal.setColorAt(.78,colors.page);
    metal.setColorAt(1,steel);
    p.setBrush(metal);
    p.setPen(QPen(theme::mix(colors.page,hue,.52+.42*energy),1.3));
    p.drawPath(wall);

    p.setPen(QPen(fade(colors.ink,.22+.32*energy),1.5));
    for (int i=0;i<36;++i) {
        auto mark=polar(radius,speedAngle+10*i);
        if (mark.y()<=0) continue;
        const auto y=mark.y()*tilt+depth/2;
        p.drawLine(QPointF(mark.x(),y-1.8),QPointF(mark.x(),y+1.8));
    }
}

// The top surface is a horizontal plane viewed at the same elevation as
// the rim. The spindle and sector marks spin beneath an independent sweep.
void surface(QPainter &p,double spin,double head,QColor hue,double energy) {
    if (theme::developer()) {
        p.setPen(QPen(axi::outline,axi::panelBorder));
        p.setBrush(axi::raised);
        p.drawEllipse(circle(radius));
        p.setBrush(Qt::NoBrush);
        for (int i=0;i<3;++i) {
            p.setPen(QPen(i==1?hue:axi::faint,6,Qt::SolidLine,Qt::FlatCap));
            for (int j=0;j<4;++j)
                p.drawArc(circle(37+i*18),qRound((spin+i*25+j*90)*16),58*16);
        }
        axi::diamond(p,{},18,hue);
        if (energy>.5) {
            p.setPen(QPen(axi::text,5,Qt::SolidLine,Qt::FlatCap));
            p.drawLine(polar(21,head),polar(radius-3,head));
        }
        return;
    }
    const bool contrast=theme::current()==Theme::Contrast;
    const auto bright=theme::mix(hue,colors.ink,.80);
    const auto alloy=theme::mix(colors.panel,hue,.32+.25*energy);
    QConicalGradient sheen(0,0,22);
    for (int i=0;i<=8;++i) {
        const auto tone=i%2?alloy:colors.page;
        sheen.setColorAt(i/8.,tone);
    }
    p.setPen(QPen(hue,2));
    p.setBrush(contrast?QBrush(colors.page):QBrush(sheen));
    p.drawEllipse(circle(radius));

    if (energy>0) {
        QConicalGradient sweep(0,0,head);
        sweep.setColorAt(0,fade(hue,0));
        sweep.setColorAt(.71,fade(hue,0));
        sweep.setColorAt(.97,fade(hue,.84*energy));
        sweep.setColorAt(1,fade(bright,energy));
        p.setPen(Qt::NoPen);
        p.setBrush(sweep);
        p.drawEllipse(circle(radius-1));
    }

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(fade(hue,contrast?.85:.42),1.4));
    for (int r:{32,46,60,74,81}) p.drawEllipse(circle(r));
    for (int track=0;track<3;++track) {
        const auto lane=circle(39+14*track);
        for (int j=0;j<6;++j) {
            const bool heavy=(j+track)%3==0;
            p.setPen(QPen(fade(heavy?bright:hue,heavy?.85:.46),heavy?4:2));
            p.drawArc(lane,qRound((spin+track*32+j*60)*16),(heavy?32:18)*16);
        }
    }
    p.setPen(QPen(bright,3));
    p.drawArc(circle(radius-3),qRound(spin*16),37*16);
    if (energy>0) {
        p.setPen(QPen(fade(bright,energy),4,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(polar(21,head),polar(radius-3,head));
    }

    p.setBrush(colors.page);
    p.setPen(QPen(hue,2.5));
    p.drawEllipse(circle(23));
    p.setPen(Qt::NoPen);
    p.setBrush(theme::mix(hue,bright,energy));
    p.drawEllipse(circle(10));
    for (int i=0;i<4;++i) p.drawEllipse(polar(16,spin+90*i),2.3,2.3);
}

void highlight(QPainter &p,QPointF where,QColor hue,double energy) {
    if (theme::current()!=Theme::Contrast) {
        QRadialGradient glow(where,14);
        glow.setColorAt(0,fade(hue,energy));
        glow.setColorAt(.45,fade(hue,.45*energy));
        glow.setColorAt(1,fade(hue,0));
        p.fillRect(circle(14).translated(where),glow);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(fade(colors.ink,energy));
    p.drawEllipse(where,3.1,3.1);
}
}

void paintDiskStack(QPainter &p,double seconds,bool admin) {
    // Three passes in twelve seconds. The outgoing and incoming sweeps
    // meet at the front of the stack, briefly lighting both rims.
    const double u=std::fmod(seconds,12.)/12.;
    const double tilt=std::sin(.39+.048*std::sin(2*pi*u));
    const double phase=9*u+.14;
    constexpr int turns[]={3,-4,5};
    const QColor hues[]={colors.accent,colors.middle,colors.end};
    for (int i=2;i>=0;--i) {
        const auto hue=admin?colors.gold:hues[i];
        const double spin=360*turns[i]*u+31*i;
        const double local=std::fmod(phase-i+3.12,3.)-.12;
        const double energy=smooth((local+.12)/.24)*smooth((1.12-local)/.24);
        const double head=-90+360*local;
        const double lift=2*std::sin(4*pi*u+i*1.2);
        p.save();
        p.translate(0,50*(i-1)-5+lift-2*energy);
        rim(p,tilt,spin,hue,energy);
        p.save();
        p.scale(1,tilt);
        surface(p,spin,head,hue,energy);
        p.restore();
        if (energy>0 && !theme::developer()) {
            auto point=polar(radius-3,head);
            highlight(p,{point.x(),point.y()*tilt},hue,energy);
        }
        p.restore();
    }
}
}
