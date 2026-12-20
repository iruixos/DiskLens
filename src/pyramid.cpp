#include "pyramid.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QPainter>
#include <QQuaternion>
#include <QVector3D>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace lens {
namespace {
// Corners 0..3 run around the base. Each side i joins i and i+1 to the tip.
// One wave splits at the tip, crosses the base and converges at the tip again.
constexpr int tip=4,base=4;
constexpr std::array<QVector3D,5> model={{
    {-.60f,-.50f,.60f},{.60f,-.50f,.60f},{.60f,-.50f,-.60f},{-.60f,-.50f,-.60f},{0,1,0}
}};
struct Edge {int from,to,left,right,beat;};
constexpr Edge edges[]={
    {tip,0,3,0,0},{tip,2,1,2,0},
    {0,1,0,base,1},{0,3,3,base,1},{2,1,1,base,1},{2,3,2,base,1},
    {1,tip,0,1,2},{3,tip,2,3,2}
};
constexpr int arrival[]={1,2,1,2,0};

constexpr QVector3D eye(0,0,4.5f);
QPointF project(QVector3D v) {
    const double scale=92*eye.z()/(eye.z()-v.z());
    return {v.x()*scale,-v.y()*scale};
}

double smooth(double t) {
    t=std::clamp(t,0.,1.);
    return t*t*(3-2*t);
}

double cycle(double t) {return t-3*std::floor(t/3);}

QColor opacity(QColor c,double alpha) {
    c.setAlphaF(alpha);
    return c;
}

void glow(QPainter &p,QPointF center,double radius,QColor color,double strength) {
    radius=std::min(radius,110-std::max(std::abs(center.x()),std::abs(center.y())));
    QRadialGradient g(center,radius);
    g.setColorAt(0,opacity(color,strength));
    g.setColorAt(.4,opacity(color,.35*strength));
    g.setColorAt(1,opacity(color,0));
    p.fillRect(QRectF(center.x()-radius,center.y()-radius,2*radius,2*radius),g);
}
}

void paintPyramid(QPainter &p,double seconds,bool admin) {
    // Compose three continuous turns. Vary the tilt speed to linger at the
    // three-quarter views. The five light cycles and the pose loop together.
    seconds=std::fmod(seconds,15.);
    const double u=seconds/15.;
    const double swing=std::sin(4*std::numbers::pi*u);
    const auto rotation=QQuaternion::fromAxisAndAngle(0,0,1,-360*u+18*swing)*
                        QQuaternion::fromAxisAndAngle(1,0,0,17+360*u-24*swing)*
                        QQuaternion::fromAxisAndAngle(0,1,0,-29+720*u);
    std::array<QVector3D,5> v;
    for (size_t i=0;i<v.size();++i) v[i]=rotation.rotatedVector(model[i]);

    const bool contrast=theme::current()==Theme::Contrast;
    const auto start=admin?colors.gold:colors.accent;
    const auto end=admin?theme::mix(colors.gold,colors.ink,.4):colors.end;
    const auto bright=theme::mix(end,colors.ink,.75);
    const double beat=cycle(seconds+.57);
    std::array<double,5> facing;
    std::array<QVector3D,5> normal;
    for (int i=0;i<=base;++i) {
        auto n=i==base?rotation.rotatedVector({0,-1,0}):QVector3D::normal(v[i],v[(i+1)%4],v[tip]);
        const auto corner=v[i==base?0:i];
        if (QVector3D::dotProduct(n,corner)<0) n=-n;
        normal[i]=n;
        facing[i]=QVector3D::dotProduct(n,(eye-corner).normalized());
    }

    if (theme::developer()) {
        // Keep the real projection and occlusion. The signal moves between
        // vertices as solid diamonds on the front edges.
        p.setPen(QPen(axi::outline,axi::panelBorder,Qt::SolidLine,Qt::FlatCap,Qt::MiterJoin));
        for (int i=0;i<=base;++i) {
            if (facing[i]<=0) continue;
            QPolygonF face;
            if (i==base) for (int j=0;j<4;++j) face<<project(v[j]);
            else face<<project(v[i])<<project(v[(i+1)%4])<<project(v[tip]);
            p.setBrush(i==base?axi::ground:i%2?axi::rule:axi::raised);
            p.drawPolygon(face);
        }
        for (const auto &edge:edges) {
            if (std::max(facing[edge.left],facing[edge.right])<=0) continue;
            const auto a=v[edge.from],b=v[edge.to];
            const double progress=cycle(beat-edge.beat);
            p.setPen(QPen(start,axi::controlBorder));
            p.drawLine(project(a),project(b));
            if (progress<1) axi::diamond(p,project(a+float(progress)*(b-a)),7,axi::text);
        }
        return;
    }

    // A convex solid needs just two passes. Draw the hidden wiring first,
    // shade the glass faces, then light the visible bars and junctions.
    auto wire=[&](bool front) {
        // Crossfade a corner and its incident bars as the facet turns edge-on.
        auto visible=[&](double side) {
            const double reveal=smooth(side/.17);
            const double alpha=front?reveal:.32*(1-reveal);
            if (!alpha) return false;
            p.setOpacity(alpha);
            return true;
        };
        for (const auto &edge:edges) {
            const double side=std::max(facing[edge.left],facing[edge.right]);
            if (!visible(side)) continue;
            const auto a=v[edge.from],b=v[edge.to];
            auto point=[&](double t){return project(a+float(t)*(b-a));};
            const auto line=QLineF(point(0),point(1));
            const double width=4+.38*(a.z()+b.z());
            p.setPen(QPen(colors.page,width+2));
            p.drawLine(line);
            const double progress=cycle(beat-edge.beat);
            // Project each segment from the model so the spacing narrows
            // towards the far corner. Light each cell as the wave passes.
            constexpr int cells=12;
            for (int i=0;i<cells;++i) {
                const double pos=(i+.5)/cells;
                const double age=cycle(progress-pos+.06);
                const double lit=smooth(age/.11)*(1-smooth((age-1.04)/.48));
                const auto hue=theme::mix(start,end,pos);
                const auto track=theme::mix(colors.panel,contrast?colors.ink:hue,contrast?.36:.47);
                const auto fill=theme::mix(track,theme::mix(hue,colors.ink,.18*(1-smooth(age))),lit);
                const auto cell=QLineF(point((i+.09)/cells),point((i+.91)/cells));
                if (lit>0 && !contrast) {
                    p.setPen(QPen(opacity(hue,.23*lit),width+6,Qt::SolidLine,Qt::FlatCap));
                    p.drawLine(cell);
                }
                p.setPen(QPen(fill,width,Qt::SolidLine,Qt::FlatCap));
                p.drawLine(cell);
            }
            if (progress<1) {
                const auto head=point(progress);
                if (!contrast) glow(p,head,17,end,.88*smooth(14*std::min(progress,1-progress)));
                p.setPen(Qt::NoPen);
                p.setBrush(bright);
                p.drawEllipse(head,2.8,2.8);
            }
        }
        for (int i=0;i<=tip;++i) {
            const double side=i==tip?*std::max_element(facing.begin(),facing.begin()+4):
                std::max({facing[i],facing[(i+3)%4],facing[base]});
            if (!visible(side)) continue;
            const double age=cycle(beat-arrival[i]+.13);
            const double pulse=smooth(age/.13)*(1-smooth((age-.13)/.78));
            const auto center=project(v[i]);
            const auto hue=theme::mix(start,end,pulse);
            if (!contrast) glow(p,center,14+7*pulse,hue,.36+.6*pulse);
            p.setPen(QPen(hue,1.8));
            p.setBrush(colors.page);
            const double radius=(i==tip?6.:5.)+.85*v[i].z()+1.8*pulse;
            p.drawEllipse(center,radius,radius);
            p.setPen(Qt::NoPen);
            p.setBrush(theme::mix(hue,bright,pulse));
            p.drawEllipse(center,radius-2,radius-2);
        }
        p.setOpacity(1);
    };
    if (!contrast) glow(p,{},108,start,.16);
    wire(false);
    for (int i=0;i<=base;++i) {
        if (facing[i]<=0) continue;
        QPolygonF face;
        if (i==base) for (int j=0;j<4;++j) face<<project(v[j]);
        else face<<project(v[i])<<project(v[(i+1)%4])<<project(v[tip]);
        const auto n=normal[i];
        const double light=.5+.5*QVector3D::dotProduct(n,{-.6f,.64f,.48f});
        const auto tint=theme::mix(start,end,.5+.5*n.x());
        // A soft reflection sweeps over each pane as its normal turns.
        const double reflection=.50+.24*n.x()-.21*n.y();
        QLinearGradient glass(-42,-90,42,90);
        const auto bevel=theme::mix(colors.panel,tint,.08+.60*light);
        const auto shade=theme::mix(colors.page,tint,.03+.17*light);
        glass.setColorAt(0,opacity(bevel,.73));
        if (!contrast) {
            glass.setColorAt(reflection,opacity(theme::mix(bevel,colors.ink,.10),.7));
            glass.setColorAt(reflection+.035,opacity(theme::mix(bevel,shade,.5),.66));
        }
        glass.setColorAt(1,opacity(shade,.62));
        p.setPen(Qt::NoPen);
        p.setBrush(glass);
        p.drawPolygon(face);
    }
    wire(true);
}
}
