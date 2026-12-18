#include "profile.hpp"
#include "theme.hpp"
#include "widgets.hpp"
#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QTabBar>
#include <QVBoxLayout>

namespace lens {
QString profileName(ScanProfile::Mode mode) {
    switch (mode) {
        case ScanProfile::Eco: return "Eco";
        case ScanProfile::Balanced: return "Balanced";
        case ScanProfile::Performance: return "Performance";
        case ScanProfile::Custom: return "Custom";
    }
    return {};
}

QString profileSummary(ScanProfile profile) {
    const auto pacing=profile.pacing();
    return QString("%1  ·  Nice +%2  ·  %3 ms breaks")
        .arg(profileName(profile.mode)).arg(pacing.niceLevel).arg(pacing.breakMs);
}

namespace {
QLabel *text(QString value,const char *style="subtle") {
    auto label=new QLabel(value);
    label->setTextFormat(Qt::PlainText);
    label->setObjectName(style);
    return label;
}
}

ProfileEditor::ProfileEditor(QLabel *hint):hint(hint) {
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(12);
    tabs=new QTabBar;
    tabs->setObjectName("profileTabs");
    tabs->setAccessibleName("Scan profile");
    tabs->setDrawBase(false);
    tabs->setCursor(Qt::PointingHandCursor);
    for (auto mode:{ScanProfile::Eco,ScanProfile::Balanced,ScanProfile::Performance,ScanProfile::Custom})
        tabs->addTab(profileName(mode));
    layout->addWidget(tabs);

    auto card=new QFrame;
    card->setObjectName("card");
    auto panel=new QVBoxLayout(card);
    panel->setContentsMargins(18,15,18,15);
    panel->setSpacing(8);
    description=text({},"profileDescription");
    description->setWordWrap(true);
    panel->addWidget(description);
    auto control=[&](const char *name,QString caption,int min,int max,QString left,QString right) {
        panel->addSpacing(6);
        auto header=new QHBoxLayout;
        auto value=text({},"profileValue");
        header->addWidget(text(caption,"profileCaption"));
        header->addStretch();
        header->addWidget(value);
        panel->addLayout(header);
        auto slider=new QSlider(Qt::Horizontal);
        slider->setObjectName(name);
        slider->setAccessibleName(caption);
        slider->setRange(min,max);
        slider->setPageStep((max-min)/4);
        slider->setCursor(Qt::PointingHandCursor);
        panel->addWidget(slider);
        auto limits=new QHBoxLayout;
        limits->addWidget(text(left));
        limits->addStretch();
        limits->addWidget(text(right));
        panel->addLayout(limits);
        return std::pair{slider,value};
    };
    std::tie(cpu,priority)=control("profileNice","Worker CPU priority",Pacing::minNice,Pacing::maxNice,"Low","Lowest");
    auto milliseconds=[](unsigned value){return QString("%1 ms").arg(value);};
    std::tie(delay,duration)=control("profileBreak","Break length",Pacing::minBreak,Pacing::maxBreak,
                                  milliseconds(Pacing::minBreak),milliseconds(Pacing::maxBreak));
    layout->addWidget(card);
    auto note=text(QString("One worker requests idle I/O priority. It takes a break after %1 directory steps or about %2 ms "
                           "of work, whichever comes first.").arg(Pacing::steps).arg(Pacing::workMs));
    note->setWordWrap(true);
    layout->addWidget(note);
    connect(cpu,&QSlider::valueChanged,this,[this](int value){
        if (current.mode==ScanProfile::Custom) {current.custom.niceLevel=value;refresh();}
    });
    connect(delay,&QSlider::valueChanged,this,[this](int value){
        if (current.mode==ScanProfile::Custom) {current.custom.breakMs=value;refresh();}
    });
    connect(tabs,&QTabBar::currentChanged,this,&ProfileEditor::select);
    select(current.mode);
}

void ProfileEditor::setProfile(ScanProfile profile) {
    current=profile;
    QSignalBlocker block(tabs);
    tabs->setCurrentIndex(current.mode);
    select(current.mode);
}

void ProfileEditor::refresh() {
    const auto pacing=current.pacing();
    priority->setText(QString("Nice +%1").arg(pacing.niceLevel));
    duration->setText(QString("%1 ms").arg(pacing.breakMs));
    cpu->setAccessibleDescription(priority->text()+". Higher nice values lower CPU priority.");
    delay->setAccessibleDescription(duration->text()+". Longer breaks reduce scan activity.");
}

void ProfileEditor::select(int index) {
    current.mode=static_cast<ScanProfile::Mode>(index);
    const bool custom=current.mode==ScanProfile::Custom;
    cpu->setEnabled(custom);
    delay->setEnabled(custom);
    if (hint) hint->setText(custom?"Applies to the next scan.":"Choose Custom to adjust the sliders.");
    const auto pacing=current.pacing();
    cpu->setValue(pacing.niceLevel);
    delay->setValue(pacing.breakMs);
    switch (current.mode) {
        case ScanProfile::Eco: description->setText("Longer breaks give other apps more time to use the disk.");break;
        case ScanProfile::Balanced: description->setText("The default pace for everyday use while you work.");break;
        case ScanProfile::Performance: description->setText("Shorter breaks can finish scans sooner and increase disk activity.");break;
        case ScanProfile::Custom: description->setText("Adjust both sliders. Move right to reduce the impact on other apps.");break;
    }
    refresh();
}

std::optional<ScanProfile> chooseProfile(QWidget *parent,ScanProfile current) {
    QDialog dialog(parent);
    dialog.setObjectName("profileDialog");
    dialog.setWindowTitle("Scan profile");
    dialog.resize(585,440);
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(22,18,22,18);
    layout->setSpacing(12);
    auto title=new QHBoxLayout;
    title->addWidget(picture(icon(Symbol::Gauge,&Palette::link),22));
    title->addWidget(text("Scan performance","heading"));
    title->addStretch();
    layout->addLayout(title);
    auto hint=text({});
    auto editor=new ProfileEditor(hint);
    editor->setProfile(current);
    layout->addWidget(editor);
    auto actions=new QHBoxLayout;
    actions->addWidget(hint);
    actions->addStretch();
    auto cancel=new QPushButton("Cancel");
    cancel->setAutoDefault(false);
    actions->addWidget(cancel);
    auto apply=new QPushButton("Use profile");
    apply->setObjectName("applyProfile");
    apply->setDefault(true);
    actions->addWidget(apply);
    layout->addLayout(actions);

    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(apply,&QPushButton::clicked,&dialog,&QDialog::accept);
    if (dialog.exec()==QDialog::Accepted) return editor->profile();
    return {};
}
}
