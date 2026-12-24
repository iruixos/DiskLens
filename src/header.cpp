#include "header.hpp"
#include "theme_art.hpp"
#include "axi.hpp"
#include "theme.hpp"
#include "widgets.hpp"
#include <QFile>
#include <QFontInfo>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>

namespace lens {
namespace {
// Keep the original paths and packaging artwork. Only recolour the embedded
// SVG stop and fill values when rasterising a non-default theme.
QByteArray artwork(const QString &path,Theme id) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    auto svg=file.readAll();
    if (id==Theme::Dark) return svg;
    const auto &c=theme::palette(id);
    auto tint=[&](const char *value,QColor ink){svg.replace(value,ink.name().toLatin1());};
    tint("#f527a5",c.accent);
    tint("#fb4a79",c.middle);
    tint("#ff923e",c.end);
    if (id==Theme::Developer) {
        auto flat=[&](const char *opacity,QColor fill) {
            svg.replace(opacity,"fill=\""+fill.name().toLatin1()+"\"");
        };
        flat("opacity=\".34\"",axi::rule);
        flat("opacity=\".22\"",axi::raised);
        flat("opacity=\".55\"",axi::faint);
        return svg;
    }
    if (id==Theme::Skyline) {
        tint("#ff3cac",theme::skyline::red);
        tint("#ff617f",c.accent);
        tint("#ff994a",c.error);
        tint("#ffcc8c",c.raised);
        tint("#ff9db2",Qt::white);
        for (auto value : {"#201520","#43182e","#291927"}) tint(value,c.ink);
        return svg;
    }
    const bool light=theme::light(id);
    const bool atlas=id==Theme::Atlas,sea=id==Theme::SeaGlass;
    tint("#ff3cac",atlas?QColor("#3d9e83"):sea?QColor("#36cdc0"):light?QColor("#f32886"):c.accent);
    tint("#ff617f",atlas?QColor("#8fc5a6"):sea?QColor("#70c6e7"):light?QColor("#f75d71"):c.middle);
    tint("#ff994a",atlas?QColor("#ffb674"):sea?QColor("#888cde"):light?QColor("#ff9650"):c.end);
    tint("#ffcc8c",atlas?QColor("#ffd198"):sea?QColor("#8ee4fa"):light?QColor("#ffcc8c"):c.folder);
    tint("#201520",light?c.ink:c.page);
    tint("#43182e",light?c.ink:c.selection);
    tint("#291927",light?c.ink:c.panel);
    tint("#ff9db2",atlas?QColor("#f8cc9f"):sea?QColor("#c2f6fc"):light?QColor("#ffc5dc"):c.link);
    return svg;
}

QColor alpha(QColor color,int opacity) {
    color.setAlpha(opacity);
    return color;
}

const QColor adminStripe("#f5b52f");

// Keep the title and the admin badge on white. Crop the skyline between
// two slanted panels so the lens stays visible at every header width.
void paintSkyline(QPainter &p,QSize size,int reserved,bool admin) {
    const auto w=size.width(),h=size.height();
    static const QImage city(QStringLiteral(":/skyline.png"));
    p.fillRect(0,0,w,h,Qt::white);
    if (city.isNull() || h<=0 || w<=reserved) return;
    p.save();
    p.setClipRect(0,0,w,h,Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal H=h,W=w;
    const qreal angle=H*.58;
    const qreal a=reserved?reserved+H*.035:-angle-H*.45;
    const qreal b=W-1.41*H;
    const qreal left=qMax(0.,a-1),right=b+angle+2.;
    const qreal span=qMax(1.,right-left);
    const qreal srcWidth=std::clamp(span/H*354.,360.,qreal(city.width()));
    const qreal sx=(city.width()-srcWidth)*.61;
    const QRectF dest(left,0,span,H);
    const auto wide=std::clamp((span/H-6.6)/4.,0.,1.);
    p.drawImage(dest,city,QRectF(sx,258.+32*wide,srcWidth,419.-58*wide));
    QLinearGradient sky(0,0,0,H*.58);
    sky.setColorAt(0,QColor(0,44,189,156));
    sky.setColorAt(1,QColor(0,73,216,0));
    p.fillRect(dest,sky);
    p.setPen(Qt::NoPen);
    auto face=[&](qreal x,qreal limit,QColor color) {
        p.setBrush(color);
        p.drawPolygon(QPolygonF{{x,H},{x+angle,0},{limit+angle,0},{limit,H}});
    };
    if (reserved) {
        face(-2*H,a+.24*H,QColor(209,239,255,104));
        face(-2*H,a+.115*H,QColor(215,239,255,205));
        face(-2*H,a+.04*H,Qt::white);
        face(a+.04*H,a+.086*H,admin?adminStripe:theme::skyline::red);
    }
    face(b-.16*H,W+1,QColor(226,243,255,116));
    face(b-.065*H,W+1,QColor(232,245,255,203));
    face(b,W+1,Qt::white);
    QSvgRenderer disk(artwork(":/disklens.svg",Theme::Skyline));
    disk.render(&p,QRectF(W-H*.86,H*.166,H*.668,H*.668));
    p.restore();
}

void spark(QPainter &p,QPointF point,QColor color,double size) {
    QRadialGradient glow(point,size);
    glow.setColorAt(0,color);
    glow.setColorAt(1,alpha(color,0));
    p.setPen(Qt::NoPen);
    p.setBrush(glow);
    p.drawEllipse(point,size,size);
    p.setBrush(color.lighter(145));
    const double half=size*.21;
    p.drawRoundedRect(QRectF(point.x()-half,point.y()-half,half*2,half*2),1,1);
}

// Draw in a 160-unit high coordinate system centred on the lens. The same
// art is cropped into the radio buttons on the Themes page.
void circuits(QPainter &p,qreal left,QColor start,QColor middle,QColor end,bool terminal) {
    for (int row=-6;row<=6;++row) {
        for (int col=int(left/16);col<16;++col) {
            const int seed=std::abs((row+13)*1327+col*437+(row+11)*col*37);
            const double x=col*16+(terminal?0:row*3);
            const double opacity=std::clamp((x-left)/190.,0.,1.)*std::clamp((std::abs(x)-46)/150.,0.,1.);
            if (opacity<.02 || seed%7==0) continue;
            const double y=row*13+(terminal?0:8*std::sin(x/115.+row*.3));
            auto tile=theme::mix(start,end,std::clamp((x+500)/740,0.,1.));
            if (terminal) {
                for (int bit=0;bit<3;++bit)
                    if ((seed>>(bit+1))&1) p.fillRect(QRectF(x+4*bit,y-4,2,8),alpha(tile,opacity*(38+seed%54)));
            } else p.fillRect(QRectF(x,y-6,13,10),alpha(tile,opacity*(16+(seed%9)*4)));
        }
    }
    for (int row=-5;row<=5;++row) {
        const double bend=-140-std::abs(row)*48;
        QPainterPath trace;
        trace.moveTo(left,15*row);
        trace.lineTo(bend-110,15*row);
        trace.lineTo(bend-60,8*row);
        trace.lineTo(105,8*row);
        trace.lineTo(166,16*row);
        trace.lineTo(240,16*row);
        QLinearGradient light(left,0,235,0);
        light.setColorAt(0,alpha(start,0));
        light.setColorAt(.35,start);
        light.setColorAt(.74,middle);
        light.setColorAt(1,end);
        p.setOpacity(row%3?.29:.72);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(light,row%3?1.:1.6));
        p.drawPath(trace);
        p.setOpacity(1.);
        for (qreal pos : {.21+.035*((row+7)*3%7),.55+.024*((row+4)*2%5),.91+.016*(row%4)}) {
            auto point=trace.pointAtPercent(pos);
            spark(p,point,point.x()<-340?start:point.x()<0?middle:end,terminal?9:13);
        }
    }
}

void peaks(QPainter &p,qreal left,const Palette &c) {
    for (int layer=0;layer<3;++layer) {
        const int span=layer==0?165:layer==1?216:142;
        for (int i=std::floor(left/span)-1;i<3;++i) {
            const double x=i*span+layer*71;
            const double y=-54+layer*40+std::cos(i*12.43+layer)*23;
            const QPointF peak(x,y),a(x-span,85),b(x+span*1.2,85),base(x+33,85);
            const auto ice=layer==0?c.end:layer==1?c.middle:c.accent;
            p.setPen(Qt::NoPen);
            p.setBrush(theme::mix(c.page,ice,.29-.05*layer));
            p.drawPolygon(QPolygonF{a,peak,base});
            p.setBrush(theme::mix(c.page,c.accent,.24-.06*layer));
            p.drawPolygon(QPolygonF{base,peak,b});
            p.setPen(QPen(alpha(ice,155),1.2));
            p.drawPolyline(QPolygonF{a,peak,b});
            p.setPen(QPen(alpha(ice,70),1));
            p.drawLine(peak,base);
            p.drawLine(peak,QPointF(x+span*.66,85));
            spark(p,peak,c.folder,6);
        }
    }
}

void corona(QPainter &p,qreal left,const Palette &c) {
    p.setPen(Qt::NoPen);
    for (int i=0;i<145;++i) {
        const double angle=i*2.4;
        const double far=146+(i*169)%int(300-left);
        QLinearGradient ray(0,0,far,0);
        ray.setColorAt(0,c.end);
        ray.setColorAt(1,alpha(c.accent,0));
        p.save();
        p.rotate(angle);
        p.setOpacity(.12+(i%7)*.018);
        p.setBrush(ray);
        p.drawPolygon(QPolygonF{{40,-3.},{far,0},{40,4.}});
        p.restore();
    }
    for (int i=0;i<17;++i) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(alpha(c.middle,132-i*6),1.4));
        p.drawEllipse(QPointF(0,0),85.+i*i*1.15,85.+i*i*.33);
    }
    for (int i=0;i<120;++i)
        spark(p,{230.-std::fmod(i*371.,230-left),std::sin(i*37.4)*76},i%3?c.end:c.accent,1.5+(i%7)*.72);
}

void ribbons(QPainter &p,qreal left,const Palette &c,bool light) {
    p.setBrush(Qt::NoBrush);
    for (int i=0;i<41;++i) {
        const double t=i/40.;
        const double x=std::max(left,-950.);
        QPainterPath curve;
        curve.moveTo(x,-60+t*115);
        curve.cubicTo(x*.75,-110+300*t,x*.41,152-340*t,-102,-45+110*t);
        curve.cubicTo(-32,-90+204*t,106,80-158*t,245,-72+138*t);
        auto ink=theme::mix(c.accent,c.end,t);
        QLinearGradient band(x,0,245,0);
        band.setColorAt(0,alpha(ink,0));
        band.setColorAt(.43,alpha(ink,i%10?(light?50:84):205));
        band.setColorAt(.76,alpha(c.middle,light?39:76));
        band.setColorAt(1,alpha(ink,137));
        p.setPen(QPen(band,i%10?1.1:2.));
        p.drawPath(curve);
    }
    if (!light) for (int i=0;i<86;++i)
        spark(p,{222.-std::fmod(i*291.+i*i*7.3,222-left),std::sin(i*46.3)*73},i%5?c.snapshot:c.ink,1.6+i%5);
}

QPixmap canvas(QSize size,qreal scale) {
    QPixmap pix(size*scale);
    pix.setDevicePixelRatio(scale);
    pix.fill(Qt::transparent);
    return pix;
}
}

void paintHeaderArtwork(QPainter &p,QSize size,Theme id,int reserved,bool admin) {
    const auto &c=theme::palette(id);
    const auto w=size.width(),h=size.height();
    if (id==Theme::Skyline) return paintSkyline(p,size,reserved,admin);
    const bool contrast=id==Theme::Contrast;
    const auto start=admin?c.gold:c.accent, middle=admin?c.gold:c.middle, end=admin?c.gold:c.end;
    if (id==Theme::Developer) {
        p.fillRect(0,0,w,h,c.page);
        if (!h || w<=reserved) return;
        p.save();
        p.setClipRect(reserved,0,w-reserved,h,Qt::IntersectClip);
        const auto unit=h/160.;
        const auto center=w-std::min(210.*unit,(w-reserved)*.5);
        p.translate(center,h*.5);
        p.scale(unit,unit);
        paintThemeArt(p,(reserved-center)/unit,id,c);
        p.restore();
        return;
    }
    const auto ground=theme::mix(c.page,middle,contrast?0:id==Theme::Terminal || id==Theme::Graphite?.055:.16);
    QLinearGradient bg(0,h,w,0);
    bg.setColorAt(0,c.page);
    bg.setColorAt(.28,theme::mix(c.page,ground,.17));
    bg.setColorAt(1,ground);
    // Both the banner and the theme thumbnails start on a transparent canvas.
    // Fade the artwork itself so the diagonal background stays continuous.
    p.save();
    p.setClipRect(reserved,0,w-reserved,h,Qt::IntersectClip);
    const qreal unit=h/160.;
    p.translate(w-h*1.39,h*.5);
    p.scale(unit,unit);
    const auto left=std::min(-95.,(reserved-w)/unit+222);
    if (!contrast) {
        QRadialGradient halo(0,0,215);
        halo.setColorAt(0,alpha(end,id==Theme::Light?35:theme::light(id) || id==Theme::Graphite?30:94));
        halo.setColorAt(1,alpha(middle,0));
        p.fillRect(QRectF(-220,-85,440,170),halo);
    }
    switch (id) {
    case Theme::Glacier: peaks(p,left,c);break;
    case Theme::Solar: corona(p,left,c);break;
    case Theme::Light:
    case Theme::Ultraviolet: ribbons(p,left,c,id==Theme::Light);break;
    case Theme::Terminal:
    case Theme::Dark: circuits(p,left,start,middle,end,id==Theme::Terminal);break;
    default:paintThemeArt(p,left,id,c);break;
    }
    {
        p.setBrush(Qt::NoBrush);
        for (int radius : {77,85,116,164}) {
            if (contrast && (radius==85 || radius==164)) continue;
            p.setPen(QPen(alpha(end,contrast?255:105),contrast?2.:1.));
            p.drawEllipse(QPointF(),radius,radius);
        }
        p.setPen(QPen(end,2));
        p.drawArc(QRectF(-77,-77,154,154),-20*16,60*16);
        p.drawArc(QRectF(-77,-77,154,154),144*16,73*16);
    }
    QSvgRenderer disk(artwork(":/disklens.svg",id));
    disk.render(&p,QRectF(-63,-63,126,126));
    p.restore();
    p.save();
    if (reserved && w>reserved) {
        const auto width=std::min((w-reserved)*.48,290.);
        QLinearGradient fade(reserved,0,reserved+width,0);
        for (int i=0;i<=12;++i) {
            const qreal t=i/12.;
            fade.setColorAt(t,QColor::fromRgbF(0,0,0,t*t*(3-2*t)));
        }
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillRect(0,0,w,h,fade);
    }
    p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
    p.fillRect(0,0,w,h,bg);
    p.restore();
}

QPixmap themePreview(Theme id,QSize size,qreal scale) {
    auto preview=canvas(size,scale);
    QPainter p(&preview);
    p.setRenderHint(QPainter::Antialiasing);
    paintHeaderArtwork(p,size,id,0,false);
    p.end();
    return preview;
}

QIcon logo() {
    QSvgRenderer logo(artwork(":/disklens.svg",theme::current()));
    QIcon icon;
    for (int size : {16,24,32,48,64,96,128,256}) {
        QPixmap pix(size,size);
        pix.fill(Qt::transparent);
        QPainter p(&pix);
        if (theme::developer()) {
            p.setRenderHint(QPainter::Antialiasing);
            paintDeveloperMark(p,QRectF(pix.rect()),colors.accent,axi::outline);
        } else logo.render(&p);
        p.end();
        icon.addPixmap(pix);
    }
    return icon;
}

BrandHeader::BrandHeader() {
    setObjectName("brandHeader");
    setAccessibleName("iruixos DiskLens");
    fit(800);
}
void BrandHeader::setAdminBadge(const QString &text) {
    if (adminBadge==text) return;
    adminBadge=text;
    banner={};
    setAccessibleName(text.isEmpty() ? "iruixos DiskLens" : "iruixos DiskLens  ·  "+text);
    update();
}
void BrandHeader::fit(int height) {
    setFixedHeight(std::clamp(qRound(88+(height-660)*.28),88,162));
}

void BrandHeader::renderBanner() {
    variant=theme::current();
    highlight=colors.accent;
    banner=canvas(size(),devicePixelRatioF());
    QPainter p(&banner);
    p.setRenderHint(QPainter::Antialiasing);
    const int w=width(),h=height()-3;
    const bool admin=!adminBadge.isEmpty();
    // Leave room for the actual desktop font, including wide fallback fonts.
    const qreal scale=std::min(1.,h/128.);
    QFont title(QFontInfo(font()).family());
    title.setWeight(theme::developer()?QFont::Black:QFont::Light);
    if (theme::developer()) title.setLetterSpacing(QFont::PercentageSpacing,96.5);
    title.setPixelSize(qRound(40*scale));
    p.setFont(title);
    const qreal top=(h-38*scale-p.fontMetrics().height())/2;
    const int titleEnd=25+p.fontMetrics().horizontalAdvance("DiskLens");
    const auto text=adminBadge.toUpper();
    QFont badgeFont=font();
    QRect badge;
    if (admin) {
        badgeFont.setPixelSize(13);
        badgeFont.setWeight(QFont::Bold);
        badgeFont.setLetterSpacing(QFont::AbsoluteSpacing,.8);
        const int center=qRound(top+38*scale+p.fontMetrics().height()*.5);
        const int width=QFontMetrics(badgeFont,p.device()).horizontalAdvance(text)+50;
        badge=QRect(titleEnd+18,center-16,width,32);
    }
    const int reserved=admin?std::max(374,badge.right()+9):std::max(200,titleEnd+8);
    paintHeaderArtwork(p,{w,h},variant,reserved,admin);

    // Shared iruixos lockup, optical offsets and gradient rule.
    QSvgRenderer cube(artwork(":/brand-cube.svg",variant));
    QSvgRenderer wordmark(artwork(":/brand-wordmark.svg",variant));
    cube.render(&p,QRectF(25,top,38*scale,38*scale));
    wordmark.render(&p,QRectF(25+44*scale,top+3*scale,100*scale,29*scale));
    p.setPen(colors.ink);
    p.drawText(QRectF(25,top+38*scale,w-25,p.fontMetrics().height()),Qt::AlignLeft|Qt::AlignVCenter,"DiskLens");
    if (admin) {
        p.setFont(badgeFont);
        const bool light=theme::light(variant);
        const auto label=theme::developer()?axi::outline:light?colors.ink:colors.page;
        p.setPen(QPen(colors.gold,1));
        p.setBrush(variant==Theme::Skyline?theme::skyline::yellow:light?QColor("#ffda69"):colors.gold);
        p.drawRoundedRect(badge,theme::radius(8),theme::radius(8));
        paintSymbol(p,Symbol::Admin,label,badge.x()+11,badge.y()+7,18);
        p.setPen(label);
        p.drawText(badge.adjusted(36,0,-8,0),Qt::AlignLeft|Qt::AlignVCenter,text);
        p.fillRect(QRectF(0,h,w,3),variant==Theme::Skyline?adminStripe:colors.gold);
    } else if (theme::developer()) {
        p.fillRect(QRectF(0,h,w,3),colors.accent);
    } else if (variant==Theme::Skyline) {
        p.fillRect(QRectF(0,h,w,3),theme::skyline::red);
    } else {
        p.fillRect(QRectF(0,h,w,3),theme::brand({0,0},{qreal(w),0}));
    }
}

void BrandHeader::paintEvent(QPaintEvent *) {
    if (variant!=theme::current() || highlight!=colors.accent || banner.size()!=size()*devicePixelRatioF() ||
        banner.devicePixelRatio()!=devicePixelRatioF()) renderBanner();
    QPainter(this).drawPixmap(0,0,banner);
}
}
