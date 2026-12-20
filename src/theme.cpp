#include "theme.hpp"
#include "widgets.hpp"
#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QRegularExpression>
#include <QStyleOption>
#include <QWidget>
#include <cmath>

namespace lens {
namespace {
const Palette palettes[]={
    {"iruixos Dark",
        "#141116","#211c23","#322a33","#39313c","#4b404e","#532840",
        "#f9f6fa","#cdc5cf","#bdb2c2",
        "#f527a5","#fb4a79","#ff923e",
        "#ff99cb","#ff9bad","#ffb382","#dda4dc",
        "#94dbac","#ffae79","#ff9095","#ffd66e",
        "#917d94",
        {"#ff5596","#ff9066","#ac91ff","#ffcb6e","#68d7c5","#87baff","#e990e8","#8bd99e","#ff7b83","#68d3f7","#cedf7a","#aca2b7"},
        {"#84325b","#443269","#804825","#633465","#505283","#572532"}},
    {"Midnight Terminal",
        "#030b09","#091511","#10241d","#203a31","#2b4b3e","#124432",
        "#edfff3","#bddecf","#9ec5b2",
        "#25ee78","#5cffa9","#50ebcb",
        "#6aff99","#63f4c9","#bbe972","#88ddff",
        "#9affbe","#ffc36e","#ff9797","#ffd66e",
        "#58977a",
        {"#3cf186","#73ffe7","#98b0ff","#d6fa74","#65c3ae","#59cff9","#dca5fa","#9afbb0","#ff957b","#24d5cf","#edd974","#8eb5a8"},
        {"#14643a","#14445b","#4b6320","#124424","#16635b","#364413"}},
    {"Glacier",
        "#091527","#101f35","#1c314a","#273d59","#304964","#143f5a",
        "#f2faff","#c7deed","#a5bfd6",
        "#499eff","#52e0ff","#b3fff7",
        "#84e7ff","#9ac6ff","#a9f5e7","#c9b6ff",
        "#89edc3","#ffca85","#ff9da8","#ffdb7d",
        "#668aaa",
        {"#43cbfd","#83a5fc","#b590ff","#ffd08b","#58e2cf","#3699ff","#ee9dd4","#96eeaa","#ff878e","#a4f2ff","#d9e089","#98abc6"},
        {"#12628b","#443571","#14675c","#19376b","#4d548c","#0d4253"}},
    {"Solar Flare",
        "#171512","#24201d","#352e27","#413931","#52453a","#51331f",
        "#fff9ef","#e4d5c4","#cab9a6",
        "#ff6233","#ff9929","#ffd34e",
        "#ffc561","#ff9970","#ffda88","#e7b0ff",
        "#adeda5","#ffa574","#ff9893","#ffd66e",
        "#988267",
        {"#ff753e","#ffc64d","#e69afa","#ffe991","#79ddc7","#7ebeff","#f993b4","#bde081","#ff5961","#77ddec","#e5b17d","#b9ab9e"},
        {"#824516","#622538","#705322","#553519","#803832","#512e50"}},
    {"Ultraviolet",
        "#130e24","#201733","#32244d","#42345d","#55436e","#482c68",
        "#fbf5ff","#dfd2f7","#c3b5dc",
        "#ae71ff","#e568ff","#ff89c7",
        "#dfacff","#fba3eb","#b2ccff","#85e6ff",
        "#83edca","#ffb78c","#ff989e","#ffda7a",
        "#8d78b1",
        {"#b881ff","#fc80ce","#7aafff","#ffca87","#5edfd0","#82e0ff","#de96ff","#97ef99","#ff818e","#9585ff","#e2e891","#b9abc9"},
        {"#683c96","#2c3a72","#823763","#402861","#255b79","#5a204b"}},
    {"High Contrast",
        "#000000","#090909","#191919","#969696","#b0b0b0","#00334a",
        "#ffffff","#ffffff","#e9e9e9",
        "#00edff","#60ffff","#b3ffff",
        "#67faff","#87e8ff","#fffe98","#f8c7ff",
        "#97ffa1","#ffff56","#ffadad","#ffda52",
        "#eeeeee",
        {"#00f4ff","#ffff00","#ff8fff","#ffa658","#85ff9e","#80adff","#ffe2ff","#bdfb68","#ff798b","#b5f8ff","#ffc46c","#dcdcdc"},
        {"#07464f","#49294d","#444213","#1b3256","#15462e","#4d2325"}},
    {"iruixos Light",
        "#fff9fc","#ffffff","#f6edf3","#e5d8e1","#d9c8d3","#f6d6e6",
        "#291724","#503a4b","#674f60",
        "#b30961","#bb1745","#b13d0e",
        "#9e0957","#a72042","#923b0b","#713391",
        "#12603d","#923804","#a3192a","#775000",
        "#937789",
        {"#be185b","#bc4a0d","#6746be","#9c6200","#087465","#255daf","#9b359c","#24753a","#b43237","#007896","#596a0c","#6e6070"},
        {"#fabedb","#c8b5ed","#ffdaad","#a9cefa","#eea9a6","#a5e1d8"}},
    {"Atlas",
        "#f6f2e6","#fffdf6","#ede7d7","#d8d0b9","#c7bfa7","#d8e6d5",
        "#192e29","#344b42","#465b52",
        "#0c5149","#176353","#a0411b",
        "#004f4b","#92401e","#215736","#65437e",
        "#12603c","#824205","#9f2737","#734010",
        "#897c68",
        {"#006c5e","#ac4828","#5853a0","#905f00","#28734c","#285e94","#993364","#546823","#a42e35","#006685","#76620a","#62675f"},
        {"#abd6bd","#f6bd9d","#b1cada","#ead793","#c6bcda","#cddba3"}},
    {"Aurora",
        "#07111f","#101e31","#1a2e44","#273e55","#36516b","#144c53",
        "#f2fffd","#c9e4ec","#abcbd5",
        "#42f1a6","#55e2e9","#c195ff",
        "#91f6ce","#a5dffd","#b7ecd7","#e4c8ff",
        "#98f1b1","#ffc283","#ffa1a7","#ffdb84",
        "#698e9f",
        {"#48edb7","#8ecafa","#b08df5","#ffcb81","#9ae4e1","#63d4ff","#eb90d0","#a3e479","#fc929d","#78dae4","#d6df91","#a3bdd8"},
        {"#0e6757","#333368","#615089","#114262","#265f84","#4f2c59"}},
    {"Graphite",
        "#101113","#1a1c1f","#27292d","#393b3f","#55585e","#393e29",
        "#fafbf9","#d4d8d9","#bbc0c7",
        "#d4f84c","#e7fa6e","#ffee95",
        "#e4f693","#ccd6e7","#faf3b5","#d5c6ff",
        "#99e7b9","#ffc787","#ff9598","#ffea76",
        "#93999e",
        {"#e2f958","#a2c2f7","#efb592","#99d9c4","#d4b3f0","#f7d993","#ccbef9","#98e8b7","#f99baf","#70d6f8","#e3d490","#a8b4c0"},
        {"#565f32","#293b65","#6b5041","#55325a","#24605a","#3d4144"}},
    {"Sea Glass",
        "#f1fafc","#fcffff","#e3f2f6","#c1dce5","#accfd7","#c8e9ef",
        "#102b3d","#20465b","#375568",
        "#006474","#006092","#3545a0",
        "#005878","#214b98","#006051","#533782",
        "#06603c","#853d06","#a01b3c","#754108",
        "#658691",
        {"#007983","#32579d","#7841b4","#99520c","#0a7146","#40669a","#9a3073","#447523","#a32944","#006895","#72641b","#5e7079"},
        {"#96e0d0","#b4c8f5","#d2e8a5","#9cdbf0","#e2c0f1","#bceee9"}},
    {"The Developer",
        "#1c1e22","#262b35","#2f3440","#414957","#505a69","#3a414f",
        "#f2f4f8","#d0d7e1","#b1bfce",
        "#ffc440","#ffc440","#ffc440",
        "#ffc440","#ffc440","#ffc440","#cac6ff",
        "#57e8ae","#ffb481","#ff979e","#ffde84",
        "#8394a9",
        {"#ffc440","#69bcff","#ab94ff","#57e8ae","#ff966e","#35d4ee","#ff8ba1","#aada85","#ffab7b","#57d5c4","#bac4ef","#a3b4cb"},
        {"#654c22","#283868","#285c48","#503264","#195669","#662e3c"}},
    {"Skyline",
        "#f7fbff","#ffffff","#eaf5ff","#c3d8e8","#b2cce4","#cceaff",
        "#060c1c","#173259","#354d68",
        "#e41003","#dc0c02","#d90802",
        "#0048cb","#003db5","#005294",theme::skyline::navy,
        "#006334","#854000","#940306","#7b3b00",
        "#486887",
        {"#0046cf","#bf1400","#183687","#994600","#005b8f","#00529f","#1a1f7b","#00712d","#cc1300","#007078","#806200","#384457"},
        {theme::skyline::blue,theme::skyline::yellow,theme::skyline::red,
         theme::skyline::navy,theme::skyline::green,theme::skyline::cyan}},
};
static_assert(std::size(palettes)==size_t(Theme::Count));
Palette active=palettes[0];
Theme selected=Theme::Count;
unsigned currentHighlight=defaultHighlight;

// Keep the chosen RGB for the swatch. Raise its lightness only as much
// as needed for text on the different dark surfaces, including map tiles.
QColor readableTint(QColor sample,double minimumLuminance) {
    auto linear=[](double v){return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);};
    for (int i=0;i<=100;++i) {
        const auto tint=theme::mix(sample,Qt::white,i/100.);
        if (.2126*linear(tint.redF())+.7152*linear(tint.greenF())+.0722*linear(tint.blueF())>=minimumLuminance)
            return tint;
    }
    return Qt::white;
}

Palette developerPalette(unsigned highlight) {
    auto result=palettes[int(Theme::Developer)];
    const auto sample=QColor::fromRgb(highlight);
    result.accent=result.middle=result.end=readableTint(sample,.24);
    result.link=result.drive=result.folder=readableTint(sample,.46);
    result.selection=theme::mix(result.panel,result.accent,.10);
    // Keep the six map fills distinct even when the custom accent matches
    // another tile. Selection, text and border colours carry the highlight.
    return result;
}
Palette developerColors=developerPalette(defaultHighlight);

// Keep native checkbox semantics and let Qt lay out the indicator. The tick
// and partial state must be legible on light backgrounds too.
class ThemeStyle final : public QProxyStyle {
public:
    ThemeStyle():QProxyStyle("Fusion") {}
    void drawPrimitive(PrimitiveElement element,const QStyleOption *opt,QPainter *p,
                       const QWidget *widget=nullptr) const override {
        if (element!=PE_IndicatorCheckBox && element!=PE_IndicatorItemViewItemCheck)
            return QProxyStyle::drawPrimitive(element,opt,p,widget);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const auto box=opt->rect;
        const auto side=std::min(box.width(),box.height());
        p->translate(box.x()+(box.width()-side)*.5,box.y()+(box.height()-side)*.5);
        p->scale(side/16.,side/16.);
        const bool enabled=opt->state & State_Enabled;
        const bool checked=opt->state & (State_On|State_NoChange);
        auto ink=enabled?colors.link:colors.muted;
        p->setPen(QPen(checked?ink:enabled?colors.muted:colors.control,1.4));
        p->setBrush(checked?ink:colors.page);
        p->drawRoundedRect(QRectF(1,1,14,14),theme::radius(3),theme::radius(3));
        p->setPen(QPen(colors.page,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        if (opt->state & State_NoChange) p->drawLine(4,8,12,8);
        else if (checked) p->drawPolyline(QPolygonF{{4,8},{7,11},{12,5}});
        p->restore();
    }
};
}

const Palette &colors=active;

namespace theme {
const Palette &palette(Theme id) {
    if (id==Theme::Developer) return developerColors;
    return palettes[id>=Theme::Dark && id<Theme::Count?int(id):0];
}
Theme current() {return selected;}

QColor mix(QColor a,QColor b,double fraction) {
    auto blend=[&](int x,int y){return qRound(x+(y-x)*fraction);};
    return QColor(blend(a.red(),b.red()),blend(a.green(),b.green()),blend(a.blue(),b.blue()));
}

void tone(QWidget *widget,const QString &name) {
    if (widget->property("tone").toString()==name) return;
    widget->setProperty("tone",name);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void apply(Theme id,unsigned highlight) {
    if (id<Theme::Dark || id>=Theme::Count || highlight>0xffffff) return;
    const bool newTint=highlight!=currentHighlight;
    if (newTint) {
        currentHighlight=highlight;
        developerColors=developerPalette(highlight);
    }
    if (selected==id && !(newTint && id==Theme::Developer)) return;
    if (selected==Theme::Count) QApplication::setStyle(new ThemeStyle);
    selected=id;
    active=palette(id);
    QApplication::setWindowIcon(logo());
    auto palette=QApplication::style()->standardPalette();
    palette.setColor(QPalette::Window,colors.page);
    palette.setColor(QPalette::Base,colors.page);
    palette.setColor(QPalette::AlternateBase,colors.panel);
    palette.setColor(QPalette::Button,colors.raised);
    palette.setColor(QPalette::Mid,colors.border);
    palette.setColor(QPalette::Dark,colors.control);
    palette.setColor(QPalette::Light,colors.secondary);
    palette.setColor(QPalette::ToolTipBase,colors.raised);
    palette.setColor(QPalette::ToolTipText,colors.ink);
    palette.setColor(QPalette::Highlight,colors.selection);
    palette.setColor(QPalette::HighlightedText,colors.ink);
    palette.setColor(QPalette::PlaceholderText,colors.muted);
    palette.setColor(QPalette::Link,colors.link);
    palette.setColor(QPalette::LinkVisited,colors.snapshot);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent,colors.link);
#endif
    for (auto role:{QPalette::WindowText,QPalette::Text,QPalette::ButtonText}) {
        palette.setColor(role,colors.ink);
        palette.setColor(QPalette::Disabled,role,colors.muted);
    }
    QApplication::setPalette(palette);

    auto css=QStringLiteral(R"(
    QWidget { color:palette(text); font-size:14px; selection-background-color:palette(highlight);
        selection-color:palette(highlighted-text); }
    QWidget#window, QDialog { background:palette(window); }
    QLabel#subtle, QLabel#rankNote, QLabel#status, QAbstractButton#brandCredit, QAbstractButton#disklensVersion { color:@muted; font-size:13px; }
    QLabel#updateTitle, QLabel#updateResultTitle { font-size:20px; font-weight:600; }
    QLabel#updateDescription, QLabel#updateResultDetail { color:@secondary; }
    QLabel#updatePrivacy { color:@muted; font-size:13px; }
    QLabel#updateWarning { color:@focus; }
    QTextEdit#releaseNotes { border:1px solid palette(mid); border-radius:10px; padding:12px; background:palette(alternate-base); }
    QTextEdit#releaseNotes:focus { border-color:palette(link); }
    QLabel#safe { color:@good; font-size:13px; font-weight:600; }
    QLabel#heading { font-size:17px; font-weight:600; }
    QLabel#scanMount { font-size:17px; font-weight:600; }
    QLabel#scanVolumes, QLabel#scanFolder { font-size:13px; color:@secondary; }
    QLabel#helperPeak { font-size:12px; color:@gold; }
    QLabel[reading="true"] { font-size:21px; font-weight:600; }
    QLabel#profileCaption { font-weight:600; }
    QLabel#profileValue { color:palette(link); font-weight:600; }
    QDialog QSlider { min-height:20px; }
    QDialog QSlider::groove:horizontal { height:6px; background:@track; border-radius:3px; }
    QDialog QSlider::sub-page:horizontal { background:@brand; border-radius:3px; }
    QDialog QSlider::sub-page:horizontal:disabled { background:@muted; }
    QDialog QSlider::handle:horizontal { background:palette(text); width:14px; border-radius:8px;
        margin:-5px 0; border:1px solid palette(button); }
    QDialog QSlider::handle:horizontal:disabled { background:@secondary; }
    QDialog QSlider::handle:horizontal:focus { background:@focus; }
    QTabBar#profileTabs::tab:focus { color:palette(text); }
    QFrame#settingsRail { background:palette(alternate-base); border-right:1px solid palette(mid); }
    QFrame#settingsFooter { border-top:1px solid palette(mid); }
    QListWidget#settingsSections { background:transparent; outline:none; }
    QListWidget#settingsSections::item { padding:10px 8px; margin:2px; border:1px solid transparent; border-radius:8px; }
    QListWidget#settingsSections::item:hover { background:palette(button); }
    QListWidget#settingsSections::item:selected { background:palette(highlight); color:palette(text); }
    QListWidget#settingsSections:focus::item:selected { border-color:palette(link); }
    QLabel#settingsTitle { font-size:22px; font-weight:600; }
    QLabel#settingsIntro { color:@secondary; }
    QLabel#settingsAccent { color:palette(link); font-size:13px; font-weight:600; }
    QLabel#powerWarning { color:@focus; font-size:13px; font-weight:600; }
    QDialog#settingsDialog QCheckBox { font-weight:600; }
    QPushButton#restoreDefaults { background:transparent; color:@secondary; }
    QLabel#readyTitle { font-size:23px; font-weight:600; }
    QFrame#helperNotice { background:@notice; border:1px solid @noticeBorder; border-radius:12px; }
    QLabel#helperUpdateTitle { color:@focus; font-size:14px; font-weight:600; }
    QLabel#helperVersions { color:@secondary; font-size:13px; }
    QPushButton#reviewHelperUpdate { color:@focus; background:@noticeRaised; border-color:@noticeBorder; font-size:13px; padding:6px 12px; }
    QPushButton#reviewHelperUpdate:hover { background:palette(highlight); border-color:@focus; }
    QPushButton#reviewHelperUpdate:focus { border-color:palette(text); }
    QLabel#scanNotice { color:palette(text); background:palette(button); border:1px solid palette(link);
        border-radius:9px; padding:7px 14px; font-size:13px; font-weight:600; }
    QLabel#tag { color:@secondary; background:palette(button); border-radius:5px; padding:4px 8px; font-size:12px; }
    QFrame#card { background:palette(alternate-base); border:1px solid palette(mid); border-radius:14px; }
    QPushButton, QComboBox, QLineEdit {
        border:1px solid @control; border-radius:8px; background:palette(button);
        padding:8px 13px; min-height:19px;
    }
    QPushButton { font-weight:600; }
    QLineEdit { placeholder-text-color:@muted; }
    QPushButton:hover, QComboBox:hover, QLineEdit:hover { border-color:palette(link); }
    QPushButton:pressed { background:palette(highlight); }
    QPushButton#settings { padding:0px; }
    QPushButton#target, QPushButton#profile, QPushButton#home, QPushButton#driveFilter { padding:10px 10px; }
    QPushButton#driveFilter[tone="filtered"] { color:palette(link); background:palette(highlight); border-color:palette(link); }
    QPushButton#driveFilter[tone="filtered"]:hover, QPushButton#driveFilter[tone="filtered"]:focus { border-color:palette(text); }
    QLabel#visibleDriveCount { color:palette(link); font-weight:600; }
    QTreeWidget#visibleDrives::item { height:44px; padding:0 10px; }
    QTreeWidget#visibleDrives:focus { border-color:@focus; }
    QTreeWidget#visibleDrives::indicator { width:18px; height:18px; }
    QPushButton#driveFilterDone { background:@brand; color:palette(window); border:1px solid transparent; padding:10px 20px; }
    QPushButton#driveFilterDone:hover { background:@bright; }
    QPushButton#driveFilterDone:focus { border-color:palette(text); text-decoration:underline; }
    QPushButton#showScanFolder { font-size:13px; padding:5px 10px; }
    QPushButton#showScanFolder:checked { color:palette(link); }
    QPushButton#backToResults { background:transparent; border-color:transparent; color:palette(link); padding:5px 10px; margin-top:12px; }
    QPushButton#backToResults:hover { background:palette(button); }
    QPushButton#backToResults:focus { border-color:@focus; }
    QPushButton#settings::menu-indicator { image:none; width:0; }
    QPushButton#installUpdate, QPushButton#enableUpdates, QPushButton#prepareVersion,
    QPushButton#scan, QPushButton#startTarget, QPushButton#applyProfile, QPushButton#saveSettings, QPushButton#applyFilters { background:@brand; color:palette(window); border:1px solid transparent; padding:10px 17px; }
    QPushButton#installUpdate:hover, QPushButton#enableUpdates:hover, QPushButton#prepareVersion:hover,
    QPushButton#scan:hover, QPushButton#startTarget:hover, QPushButton#applyProfile:hover, QPushButton#saveSettings:hover, QPushButton#applyFilters:hover { background:@bright; }
    QPushButton#installUpdate:disabled, QPushButton#enableUpdates:disabled, QPushButton#prepareVersion:disabled, QPushButton#applyFilters:disabled { background:palette(button); color:@muted; }
    QPushButton#applyFilters:focus { border-color:palette(text); }
    QPushButton#filters, QLabel#filterSummary { color:palette(link); }
    QPushButton#clearFilters { font-size:13px; padding:3px 10px; }
    QLabel#matches { color:@secondary; font-size:13px; font-weight:600; padding-right:10px; border-right:1px solid palette(mid); }
    QLabel#indexedOnly { color:@focus; font-size:13px; font-weight:600; }
    QFrame#itemTotals { background:palette(alternate-base); border:1px solid @line; border-radius:8px; }
    QFrame#totalsDivider { background:@control; }
    QLabel#resultTotal, QLabel#selectionTotal { font-size:13px; font-weight:600; }
    QLabel#selectionTotal { color:@muted; font-weight:400; }
    QLabel#selectionTotal[tone="active"] { color:palette(link); font-weight:600; }
    QPushButton#clearSelection { padding:3px 10px; font-size:13px; }
    QLabel#filterLabel { color:@secondary; font-size:13px; font-weight:600; padding-top:3px; }
    QLabel#filterNote { color:@muted; font-size:13px; }
    QPushButton#overOne, QPushButton#overTen, QPushButton#lastMonth { color:palette(link); padding:6px 10px; }
    QDialog#filterDialog QLineEdit:disabled, QDialog#filterDialog QComboBox:disabled { color:@muted; background:palette(window); }
    QDateEdit { border:1px solid @control; border-radius:8px; background:palette(button);
        padding:8px 26px 8px 10px; min-height:19px; min-width:104px; }
    QDateEdit:focus { border-color:@focus; }
    QDateEdit::drop-down { border:none; width:25px; }
    QPushButton#scan:pressed { background:palette(link); }
    QPushButton#details, QPushButton#admin, QPushButton#collapse, QPushButton#openTree, QPushButton#openItem, QPushButton#showTree { font-weight:500; font-size:13px; padding:5px 10px; }
    QPushButton#admin:checked { color:@gold; background:@badge; border-color:@gold; }
    QLineEdit:focus, QPushButton:focus, QComboBox:focus, QPlainTextEdit:focus { border-color:@focus; }
    QPushButton#installUpdate:focus, QPushButton#enableUpdates:focus, QPushButton#prepareVersion:focus,
    QPushButton#scan:focus, QPushButton#startTarget:focus, QPushButton#saveSettings:focus,
    QPushButton#applyProfile:focus, QPushButton#admin:checked:focus { border-color:palette(text); text-decoration:underline; }
    QPushButton:disabled, QPushButton#scan:disabled, QComboBox:disabled { color:@muted; background:palette(alternate-base); }
    QCheckBox { spacing:8px; font-size:14px; }
    QDialog QCheckBox::indicator, QTreeWidget#targetMounts::indicator {
        width:17px; height:17px; }
    QTreeWidget#targetMounts::item:disabled { color:@muted; }
    QDialog QCheckBox:focus { color:@focus; text-decoration:underline; }
    QComboBox { padding-right:20px; }
    QComboBox#updateVersions { combobox-popup:0; }
    QComboBox#updateVersions QAbstractItemView::item { padding-left:6px; }
    QComboBox#directoryMode, QComboBox#rankMetric { font-size:13px; font-weight:500; color:@folder;
        padding:2px 26px 2px 10px; min-height:19px; border-radius:7px; }
    QComboBox#rankMetric { color:@link; }
    QComboBox#rankMetric:disabled { color:@muted; }
    QComboBox::drop-down { border:none; width:25px; }
    QComboBox::down-arrow, QDateEdit::down-arrow { image:url(:/@arrow.svg); width:14px; height:14px; }
    QComboBox QAbstractItemView, QMenu { background:palette(button); border:1px solid palette(mid); padding:5px; }
    QMenu::item { padding:8px 15px; }
    QMenu::item:disabled { color:@muted; font-size:12px; }
    QMenu::item:selected:enabled { background:palette(highlight); border-radius:4px; }
    QTabBar::tab { color:@muted; font-weight:600; padding:12px 15px; border-bottom:3px solid transparent; }
    QTabBar#tabs::tab { padding:12px 5px; }
    QTabBar#tabs[tone="compact"] { font-size:13px; }
    QTabBar#tabs[tone="compact"]::tab { padding:12px 4px; }
    QPushButton#scan[tone="compact"] { padding:10px 9px; }
    QLabel#changeTitle { font-size:21px; font-weight:600; }
    QLabel#changeExplanation, QLabel#changeEmpty { color:@secondary; font-size:15px; }
    QLabel#changeTime, QLabel#changeHint { color:@muted; font-size:13px; }
    QLabel#changeCoverage { color:@focus; font-size:13px; font-weight:600; }
    QLabel#changeTotal { color:@secondary; font-weight:600; }
    QLabel#changeCaption, QLabel#summaryNet { font-weight:600; }
    QPushButton#summaryAdded, QPushButton#summaryGone { font-size:13px; font-weight:600; padding:7px 6px; }
    QTreeWidget#summaryFolders:focus { border-color:@focus; }
    QComboBox#changeMetric { font-size:13px; font-weight:600; color:@link;
        padding:3px 25px 3px 9px; min-height:21px; border-radius:7px; }
    QComboBox#changeMetric:disabled { color:@muted; }
    QPushButton#compareAgain { background:@brand; color:palette(window); padding:9px 16px; }
    QPushButton#compareAgain:hover { background:@bright; }
    QPushButton#compareAgain:focus { border-color:palette(text); }
    QPushButton#changeTree { font-size:13px; padding:5px 9px; }
    QTreeView#changeTable QHeaderView::section { padding:8px 7px; }
    QTreeView#changeTable::item { font-size:13px; }
    QPushButton#drivePager { padding:2px; font-size:21px; color:@secondary; }
    QFrame#mapSide { background:palette(alternate-base); border:1px solid palette(mid); border-radius:10px; }
    QListView#mapList { background:palette(alternate-base); outline:none; }
    QLabel#typeTotal, QLabel#mapCount, QLabel#mapTotal { font-weight:600; font-size:13px; color:@secondary; }
    QLabel#typeExamples, QLabel#typeNote, QLabel#mapDetails, QLabel#mapNote { font-size:13px; color:@secondary; }
    QLabel#mapNote { color:@muted; }
    QPushButton#showTypeFiles, QPushButton#mapBack, QPushButton#mapTree, QPushButton#mapOpen { font-size:13px; padding:5px 9px; }
    QTreeWidget#driveMounts, QTreeWidget#driveMounts QHeaderView::section { font-size:13px; }
    QTabBar::tab:hover { color:palette(text); }
    QTabBar::tab:selected { border-bottom-color:@brand; color:palette(link); }
    QTabBar::tab:disabled { color:@muted; border-bottom-color:transparent; }
    QTabBar#rankLimit::tab, QTabBar#rankScope::tab, QTabBar#mapScope::tab, QTabBar#typeScope::tab, QTabBar[changes="true"]::tab { padding:5px 14px; font-size:13px; border:1px solid palette(mid);
        background:palette(alternate-base); color:@secondary; }
    QTabBar#rankLimit::tab:first, QTabBar#rankScope::tab:first, QTabBar#mapScope::tab:first, QTabBar#typeScope::tab:first, QTabBar[changes="true"]::tab:first { border-top-left-radius:7px; border-bottom-left-radius:7px; }
    QTabBar#rankLimit::tab:last, QTabBar#rankScope::tab:last, QTabBar#mapScope::tab:last, QTabBar#typeScope::tab:last, QTabBar[changes="true"]::tab:last { border-top-right-radius:7px; border-bottom-right-radius:7px; }
    QTabBar#rankLimit::tab:hover, QTabBar#rankScope::tab:hover, QTabBar#mapScope::tab:hover, QTabBar#typeScope::tab:hover, QTabBar[changes="true"]::tab:hover { border-color:palette(link); }
    QTabBar#rankLimit::tab:selected, QTabBar#rankScope::tab:selected, QTabBar#mapScope::tab:selected, QTabBar#typeScope::tab:selected, QTabBar[changes="true"]::tab:selected { background:palette(highlight); color:palette(link); border-color:palette(link); }
    QTabBar#rankLimit::tab:focus, QTabBar#rankScope::tab:focus, QTabBar#mapScope::tab:focus, QTabBar#typeScope::tab:focus, QTabBar[changes="true"]::tab:focus { border-color:palette(text); }
    QTreeView, QPlainTextEdit { border:1px solid palette(mid); border-radius:9px; background:palette(base);
        alternate-background-color:palette(alternate-base); gridline-color:palette(mid); outline:none; }
    QPlainTextEdit { padding:10px; }
    QPushButton#startHelperInstall, QPushButton#confirmHelperInstall {
        background:@brand; color:palette(window); border-color:transparent; }
    QPushButton#startHelperInstall:hover, QPushButton#confirmHelperInstall:hover { background:@bright; }
    QPushButton#startHelperInstall:disabled { background:palette(button); color:@muted; }
    QPushButton#startHelperInstall:focus, QPushButton#confirmHelperInstall:focus { border-color:palette(text); }
    QPlainTextEdit#helperTerminal { font-size:13px; background:palette(base); }
    QTreeView::item { padding:0px 7px; height:35px; border:none; }
    QTreeWidget#typeTable::item { height:31px; }
    QTreeWidget#typeTable:focus, QTreeWidget#ageChart:focus { border:1px solid @focus; }
    QTreeWidget#typeTable QHeaderView::section, QTreeWidget#ageChart QHeaderView::section { padding:8px 9px; }
    QTreeView::item:hover { background:palette(button); }
    QTreeView::item:selected, QTreeView#tree::branch:selected, QTreeView#items::branch:selected,
    QTreeWidget#targetMounts::branch:selected {
        background:palette(highlight); color:palette(highlighted-text); }
    QHeaderView::section { background:palette(button); color:@secondary; padding:10px 12px; border:none;
        border-bottom:1px solid palette(mid); font-size:13px; font-weight:600; }
    QTreeView#tree QHeaderView::section, QTreeView#items QHeaderView::section { padding:10px 7px; }
    QHeaderView::section:hover { background:palette(highlight); color:palette(highlighted-text); }
    QScrollBar { background:palette(base); border:none; }
    QScrollBar:vertical { width:12px; }
    QScrollBar:horizontal { height:12px; }
    QScrollBar::handle { background:@control; min-height:28px; min-width:28px; border-radius:5px; }
    QScrollBar::handle:hover { background:palette(link); }
    QScrollBar::add-line,QScrollBar::sub-line { height:0; width:0; }
    QToolTip { color:palette(tooltip-text); background:palette(tooltip-base); border:1px solid palette(mid); padding:5px; }
    QProgressBar { background:@track; border:none; border-radius:3px; max-height:6px; }
    QProgressBar::chunk { background:@brand; border-radius:3px; }
    QTreeView:focus, QPlainTextEdit:focus, QListView#mapList:focus { border-color:@focus; }
    QTabBar::tab:focus { text-decoration:underline; color:@focus; }
    QFrame#divider, QLabel#divider { background:@line; }
    QLabel#subtle[tone="good"], QLabel#changeTotal[tone="good"] { color:@good; }
    QLabel#status[tone="error"] { color:@error; }
    QLabel#status[tone="warning"], QLabel#rankNote[tone="warning"], QLabel#subtle[tone="warning"],
    QLabel#mapNote[tone="warning"], QLabel#typeNote[tone="warning"], QLabel#filterNote[tone="warning"] { color:@focus; }
    QLabel#changeTotal[tone="folder"] { color:@folder; }
    )");
    if (developer()) {
        // Keep the same box dimensions and hit targets when previewing.
        css.replace(QRegularExpression(R"(border(?:-(?:top|bottom)-(?:left|right))?-radius:\s*\d+px)"),
                    "border-radius:0px");
        css+=QStringLiteral(R"(
        QFrame#card, QFrame#mapSide, QFrame#helperNotice {
            border:3px solid #141619; border-right-width:5px; border-bottom-width:5px;
        }
        QFrame#settingsRail { background:#141619; border-right:3px solid #101215; }
        QFrame#settingsFooter { background:palette(alternate-base); border-top:3px solid #141619; }
        QListWidget#settingsSections::item { color:@secondary; font-weight:600; }
        QListWidget#settingsSections::item:selected { background:palette(button); color:palette(link); border-color:palette(link); }
        QLabel#heading, QLabel#settingsTitle, QLabel#readyTitle, QLabel#profileCaption { font-weight:700; }
        QTabBar#tabs { background:palette(alternate-base); }
        QTabBar#tabs::tab { background:palette(alternate-base); border:2px solid transparent; padding:10px 3px; }
        QTabBar#tabs[tone="compact"]::tab { padding:10px 2px; }
        QTabBar#tabs::tab:hover { background:palette(button); }
        QTabBar#tabs::tab:selected { color:#121416; background:@brand; border:2px solid #101215; }
        QTabBar#tabs::tab:focus { text-decoration:underline; }
        QTreeView, QHeaderView::section, QPlainTextEdit { border-color:#131519; }
        QTreeView, QPlainTextEdit { border-width:3px; }
        QTreeView:focus, QPlainTextEdit:focus { border-color:palette(link); }
        QPushButton { background:palette(alternate-base); border-color:@control; font-weight:600; }
        QPushButton:hover { border-color:palette(link); }
        QPushButton:pressed { background:palette(highlight); }
        QPushButton:focus, QLineEdit:focus, QComboBox:focus { border-color:palette(link); }
        QPushButton#highlightApply { background:@brand; color:palette(window); border-color:#141619; }
        QPushButton#highlightApply:focus { border-color:palette(text); }
        QPushButton#highlightApply:disabled { background:palette(button); color:@muted; }
        QLineEdit, QComboBox { background:#191c21; }
        )");
    }
    if (id==Theme::Skyline) {
        css.replace(QRegularExpression(R"(border(?:-(?:top|bottom)-(?:left|right))?-radius:\s*\d+px)"),
                    "border-radius:2px");
        css+=QStringLiteral(R"(
        QTabBar#tabs::tab:selected {color:#bd1001; border-bottom:3px solid #ff1701;}
        QTabBar#rankLimit::tab:selected, QTabBar#rankScope::tab:selected, QTabBar#mapScope::tab:selected,
        QTabBar#typeScope::tab:selected, QTabBar[changes="true"]::tab:selected {
            background:@link; color:#ffffff;
        }
        QPushButton { background:#ffffff; font-weight:500; border-color:@control; }
        QPushButton:hover { border-color:@link; background:#e3f4ff; }
        QComboBox, QLineEdit, QDateEdit { background:#ffffff; }
        QPushButton#scan, QPushButton#startTarget, QPushButton#saveSettings {font-weight:600; color:#ffffff;}
        QHeaderView::section { background:#ffffff; color:palette(text); border-bottom:2px solid @link; }
        QHeaderView::section:hover { background:@link; color:#ffffff; }
        QListWidget#settingsSections::item:selected { background:#ffffff; color:@link; border-left:3px solid #ff1701; }
        )");
    }

    const auto gradient=QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %1,stop:0.5 %2,stop:1 %3)");
    auto tint=[&](QColor c,double fraction){return mix(colors.panel,c,fraction).name();};
    css.replace("@brand",gradient.arg(colors.accent.name(),colors.middle.name(),colors.end.name()))
       .replace("@bright",gradient.arg(colors.link.name(),colors.drive.name(),colors.folder.name()))
       .replace("@arrow",light(id)?"chevron-light":"chevron")
       .replace("@focus",colors.warning.name()).replace("@good",colors.good.name())
       .replace("@error",colors.error.name()).replace("@gold",colors.gold.name())
       .replace("@muted",colors.muted.name()).replace("@secondary",colors.secondary.name())
       .replace("@folder",colors.folder.name()).replace("@link",colors.link.name())
       .replace("@control",colors.control.name()).replace("@line",colors.line.name())
       .replace("@track",track().name()).replace("@badge",tint(colors.gold,.09))
       .replace("@noticeRaised",tint(colors.warning,.11))
       .replace("@noticeBorder",id==Theme::Contrast?colors.warning.name():tint(colors.warning,.55))
       .replace("@notice",tint(colors.warning,.045));
    qApp->setStyleSheet(css);
}
}
}
