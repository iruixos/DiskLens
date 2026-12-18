#include "settings.hpp"
#include "background.hpp"
#include "desktop.hpp"
#include "installation.hpp"
#include "header.hpp"
#include "profile.hpp"
#include "scandial.hpp"
#include "theme.hpp"
#include "window.hpp"
#include <QApplication>
#include <QButtonGroup>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadioButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFrame>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace lens {
namespace {
QLabel *text(const QString &value,const char *style="subtle") {
    auto label=new QLabel(value);
    label->setObjectName(style);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QPushButton *button(const char *id,const QString &caption) {
    auto action=new QPushButton(caption);
    action->setObjectName(id);
    action->setAutoDefault(false);
    action->setCursor(Qt::PointingHandCursor);
    return action;
}

QVBoxLayout *card(QVBoxLayout *page) {
    auto panel=new QFrame;
    panel->setObjectName("card");
    auto box=new QVBoxLayout(panel);
    box->setContentsMargins(17,15,17,15);
    box->setSpacing(9);
    page->addWidget(panel);
    return box;
}

QCheckBox *check(QVBoxLayout *box,const char *id,QString caption,QString explanation) {
    auto field=new QCheckBox(caption);
    field->setObjectName(id);
    field->setCursor(Qt::PointingHandCursor);
    field->setAccessibleDescription(explanation);
    box->addWidget(field);
    box->addWidget(text(explanation));
    return field;
}

QComboBox *choice(QVBoxLayout *box,const char *id,const QString &title,const QStringList &options,bool wrap=false) {
    auto field=new QComboBox;
    field->setObjectName(id);
    field->setAccessibleName(title);
    field->setCursor(Qt::PointingHandCursor);
    field->addItems(options);
    field->setMinimumWidth(194);
    auto name=text(title,"profileCaption");
    name->setBuddy(field);
    if (wrap) {
        // Keep the full selection readable beside the preview. On narrow
        // pages the field can move below its label without shrinking it.
        auto form=new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setLabelAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        name->setWordWrap(false);
        form->addRow(name,field);
        box->addLayout(form);
    } else {
        auto line=new QHBoxLayout;
        line->addWidget(name,1);
        line->addWidget(field);
        box->addLayout(line);
    }
    return field;
}

// Reuse the live dial and its visibility-aware clock. No scanner is started.
QWidget *indicatorPreview(QComboBox *style,QCheckBox *reduced,QButtonGroup *themes) {
    auto preview=new QStackedWidget;
    // Give the full indicator name priority in the narrow Settings layout.
    preview->setFixedHeight(92);
    preview->setMinimumWidth(56);
    preview->setMaximumWidth(92);
    auto classic=new QWidget;
    auto box=new QVBoxLayout(classic);
    box->setContentsMargins(4,0,4,0);
    box->setAlignment(Qt::AlignVCenter);
    box->addWidget(picture({},44),0,Qt::AlignCenter);
    auto bar=new QProgressBar;
    bar->setAccessibleName("Classic bar preview");
    bar->setRange(0,0);
    bar->setTextVisible(false);
    bar->setFixedHeight(6);
    bar->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    box->addWidget(bar);
    preview->addWidget(classic);
    auto dial=new ScanDial;
    dial->setObjectName("indicatorPreview");
    dial->setMinimumHeight(0);
    preview->addWidget(dial);
    auto refresh=[=]{
        const auto indicator=Indicator(style->currentIndex());
        const bool still=reduced->isChecked();
        bar->setVisible(!still && indicator==Indicator::Classic);
        preview->setCurrentWidget(indicator==Indicator::Classic?classic:dial);
        if (indicator==Indicator::Classic) return;
        dial->setIndicator(indicator);
        dial->beginScan(QApplication::windowIcon(),false,still);
        dial->setAccessibleName(style->currentText()+" preview");
    };
    QObject::connect(style,&QComboBox::currentIndexChanged,preview,refresh);
    QObject::connect(reduced,&QCheckBox::toggled,preview,refresh);
    QObject::connect(themes,&QButtonGroup::idToggled,preview,[refresh](int,bool checked){
        if (checked) refresh();
    });
    refresh();
    return preview;
}

// Use real radio buttons for focus traversal, accessibility and the checked
// state. The preview image is decorative. Each choice has a readable label.
class ThemeChoice final : public QRadioButton {
    Theme id;
    QPixmap sample;
    bool hitButton(const QPoint &point) const override {return rect().contains(point);}
    void keyPressEvent(QKeyEvent *event) override {
        int index=int(id);
        switch (event->key()) {
        case Qt::Key_Home: index=0;break;
        case Qt::Key_End: index=group()->buttons().size()-1;break;
        case Qt::Key_Left: --index;break;
        case Qt::Key_Right: ++index;break;
        default: QRadioButton::keyPressEvent(event);return;
        }
        if (auto next=group()->button(index)) {
            next->setFocus(Qt::TabFocusReason);
            next->click();
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto frame=QRectF(rect()).adjusted(1,1,-1,-1);
        QPainterPath path;
        path.addRoundedRect(frame,9,9);
        p.setClipPath(path);
        p.fillRect(rect(),isChecked()?colors.selection:colors.raised);
        QSize art(width(),height()-26);
        if (sample.size()!=art*devicePixelRatioF() || sample.devicePixelRatio()!=devicePixelRatioF())
            sample=themePreview(id,art,devicePixelRatioF());
        p.drawPixmap(0,0,sample);
        if (isChecked()) {
            p.setPen(QPen(colors.page,1.4));
            p.setBrush(colors.link);
            p.drawEllipse(QPointF(16,16),9,9);
            p.setPen(QPen(colors.page,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{12,16},{15,19},{20,13}});
        }
        auto face=font();
        face.setWeight(isChecked()?QFont::DemiBold:QFont::Medium);
        face.setUnderline(hasFocus());
        int px=13;
        do {face.setPixelSize(px--);} while (px>=11 && QFontMetrics(face).horizontalAdvance(text())>width()-6);
        p.setFont(face);
        p.setPen(colors.ink);
        p.drawText(0,height()-27,width(),26,Qt::AlignCenter,text());
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        const auto edge=hasFocus()?colors.warning:isChecked() || underMouse()?colors.link:colors.control;
        p.setPen(QPen(edge,hasFocus() || isChecked()?2.:1.));
        p.drawPath(path);
    }
public:
    explicit ThemeChoice(Theme id):QRadioButton(theme::palette(id).name),id(id) {
        setObjectName("theme"+QString::number(int(id)));
        setAccessibleName(text());
        setAccessibleDescription("Theme preview. Use the arrow keys to choose a theme. Cancel restores the previous theme.");
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(63);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    }
};

QButtonGroup *themePicker(QVBoxLayout *page) {
    auto group=new QButtonGroup(page);
    group->setObjectName("themePicker");
    auto grid=new QVBoxLayout;
    grid->setSpacing(8);
    page->addLayout(grid);
    QHBoxLayout *row=nullptr;
    for (int i=0;i<int(Theme::Count);++i) {
        if (i==0 || i==3) {
            row=new QHBoxLayout;
            row->setSpacing(8);
            grid->addLayout(row);
        }
        auto button=new ThemeChoice(Theme(i));
        group->addButton(button,i);
        row->addWidget(button,1);
    }
    QObject::connect(group,&QButtonGroup::idToggled,group,[](int id,bool checked){
        if (checked) theme::apply(Theme(id));
    });
    return group;
}

void licences(QWidget *owner) {
    QDialog dialog(owner);
    dialog.setObjectName("licencesDialog");
    dialog.setWindowTitle("Licences and credits");
    dialog.resize(QSize(700,510).boundedTo(owner->size()-QSize(40,40)));
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(20,18,20,18);
    layout->setSpacing(12);
    auto notices=new QComboBox;
    notices->setAccessibleName("Licence notice");
    notices->addItem("DiskLens and admin helper  ·  MIT",":/LICENSE-iruixos.txt");
    notices->addItem("Qt, bundled libraries and source code",":/licenses/Libraries.txt");
    notices->addItem("GNU Lesser General Public License  ·  v3",":/licenses/LGPL-3");
    notices->addItem("GNU General Public License  ·  v3",":/licenses/GPL-3");
    for (auto name:QDir(":/runtime").entryList(QDir::Files))
        notices->addItem("AppImage runtime  ·  "+name,":/runtime/"+name);
    layout->addWidget(notices);
    auto viewer=new QPlainTextEdit;
    viewer->setAccessibleName("Licence text");
    viewer->setReadOnly(true);
    layout->addWidget(viewer,1);
    auto display=[&]{
        QFile file(notices->currentData().toString());
        QString body=file.open(QIODevice::ReadOnly)?QString::fromUtf8(file.readAll()):"Notice unavailable.";
        if (file.fileName()==":/licenses/Libraries.txt") {
            const QString revision=packageRevision>1?QString("-r%1").arg(packageRevision):QString{};
            body+=QString("\nhttps://github.com/iruixos/DiskLens/releases/tag/release-%1%2\n"
                          "DiskLens-%1-source.zip\nDiskLens-%1-third-party-sources.tar\n").arg(version,revision);
        }
        viewer->setPlainText(body);
        viewer->moveCursor(QTextCursor::Start);
    };
    QObject::connect(notices,&QComboBox::currentIndexChanged,&dialog,display);
    display();
    auto close=button("closeLicences","Close");
    layout->addWidget(close,0,Qt::AlignRight);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.exec();
}
}

std::optional<SettingsEdit> editSettings(QWidget *parent,Settings initial,Desktop &desktop,
                                         const HelperSetup &setup,const std::function<bool()> &available,
                                         bool writable,int activeScale) {
    SettingsEdit edit{initial};
    QDialog dialog(parent);
    dialog.setObjectName("settingsDialog");
    dialog.setWindowTitle("DiskLens settings");
    dialog.resize(QSize(792,586).boundedTo(parent->size()-QSize(32,48)));
    dialog.setMinimumSize(670,395);
    auto outer=new QVBoxLayout(&dialog);
    outer->setContentsMargins(0,0,0,0);
    outer->setSpacing(0);
    auto body=new QHBoxLayout;
    body->setSpacing(0);
    outer->addLayout(body,1);
    auto rail=new QFrame;
    rail->setObjectName("settingsRail");
    rail->setFixedWidth(192);
    auto sidebar=new QVBoxLayout(rail);
    sidebar->setContentsMargins(12,20,12,14);
    sidebar->setSpacing(13);
    auto header=new QHBoxLayout;
    header->setContentsMargins(10,0,0,0);
    auto mark=picture({},28);
    header->addWidget(mark);
    header->addWidget(text("Settings","settingsTitle"),1);
    sidebar->addLayout(header);
    auto sections=new QListWidget;
    sections->setObjectName("settingsSections");
    sections->setAccessibleName("Settings sections");
    sections->setIconSize({19,19});
    sections->setFrameShape(QFrame::NoFrame);
    sections->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sections->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    sections->setCursor(Qt::PointingHandCursor);
    sidebar->addWidget(sections,1);
    sidebar->addWidget(text(QString("DiskLens  %1").arg(version)),0,Qt::AlignHCenter);
    body->addWidget(rail);
    auto pages=new QStackedWidget;
    body->addWidget(pages,1);
    auto page=[&](const QString &title,Symbol symbol,const QString &summary) {
        sections->addItem(new QListWidgetItem(icon(symbol,&Palette::link),title));
        auto area=new QScrollArea;
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        area->setFocusPolicy(Qt::NoFocus);
        area->setAccessibleName(title);
        auto content=new QWidget;
        auto layout=new QVBoxLayout(content);
        layout->setContentsMargins(24,20,24,20);
        layout->setSpacing(13);
        layout->setAlignment(Qt::AlignTop);
        layout->addWidget(text(title,"settingsTitle"));
        layout->addWidget(text(summary,"settingsIntro"));
        area->setWidget(content);
        pages->addWidget(area);
        return layout;
    };

    auto appearance=page("Appearance",Symbol::Settings,"Preview a theme and scan indicator. Cancel discards changes.");
    appearance->setSpacing(11);
    auto themes=themePicker(appearance);
    auto row=new QHBoxLayout;
    row->setSpacing(16);
    card(appearance)->addLayout(row);
    auto look=new QVBoxLayout;
    look->setSpacing(9);
    auto style=choice(look,"progressStyle","Progress indicator",{},true);
    for (const auto &indicator:indicators) style->addItem(indicator.title);
    style->setMinimumWidth(0);
    style->setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Fixed);
    auto reduced=check(look,"reducedMotion","Reduce motion",
                       "Keep the indicator and footer still. Live readings continue.");
    row->addWidget(indicatorPreview(style,reduced,themes));
    row->addLayout(look,1);
    auto sizing=card(appearance);
    auto scale=choice(sizing,"uiScale","Interface size",{});
    for (int percent:Settings::scales)
        scale->addItem(percent==100?"100%  ·  System size":QString("%1%").arg(percent),percent);
    auto scaleNote=text({});
    sizing->addWidget(scaleNote);

    auto scanning=page("Scanning",Symbol::Gauge,"Choose the pace for your next scan. Scans always start manually.");
    auto profile=new ProfileEditor;
    scanning->addWidget(profile);
    auto helperLink=button("helperSetup","Admin helper…");
    scanning->addWidget(helperLink,0,Qt::AlignLeft);

    auto dashboard=page("Dashboard",Symbol::Layers,"Choose where to start when a new report opens.");
    auto ranking=card(dashboard);
    auto limit=choice(ranking,"rankCount","Largest folders and files",{"Top 5","Top 10","Top 20"});
    ranking->addWidget(text("Applies to both Live and Snapshots. Changing the limit on Overview also updates this preference."));
    auto opening=card(dashboard);
    auto landing=choice(opening,"landingTab","First results tab",{"Overview","Drive tree","All items","Storage map","File types","Changes"});
    opening->addWidget(text("A rescan of the same target keeps your current tab, selection and filters."));
    dashboard->addWidget(text("On Overview, use the Directories menu to compare entire folders, independent folders or direct file sizes. New targets start with Largest overall."));

    auto display=page("Display",Symbol::Display,"Change the way sizes appear throughout DiskLens.");
    auto numbers=card(display);
    auto units=choice(numbers,"sizeUnits","Size units",{"Binary  ·  GiB","Decimal  ·  GB"});
    auto digits=choice(numbers,"precision","Decimal places",{"Automatic","0","1","2"});
    auto sample=text({},"settingsAccent");
    numbers->addWidget(sample);
    auto shares=check(card(display),"percentages","Show percentages in Drive tree",
                      "Display each item’s share of its parent folder, including a bar for visual comparison.");
    display->addWidget(text("Raw byte counts and sort order stay the same. Bytes always appear as whole numbers."));

    auto power=page("Power",Symbol::Power,"Request system protection while a scan is running or paused.");
    auto sleep=check(card(power),"protectSleep","Prevent sleep",
                     "Ask the system to keep the computer awake until the scan ends.");
    auto shutdown=check(card(power),"protectShutdown","Prevent shutdown and restart",
                        "Also ask the desktop to cancel logout when supported. You can still stop the scan at any time.");
    auto warning=text({},"powerWarning");
    power->addWidget(warning);
    power->addWidget(text("The scan shows which requests were granted. System policy or forced actions can override them."));

    auto privacy=page("Privacy",Symbol::Shield,"Scan results and paths stay in memory. DiskLens keeps no scan history.");
    auto hide=check(card(privacy),"hideFolders","Always hide folder names during scans",
                    "Remove the Show folder button. Mount names and completed results remain visible.");
    auto storage=card(privacy);
    auto remember=check(storage,"rememberSettings","Remember desktop preferences on this device",
                        "Turn this off to reset desktop choices when you save. Update preferences are separate.");
    auto storageInfo=text({},"settingsAccent");
    storage->addWidget(storageInfo);
    privacy->addWidget(text("External drives, snapshots and administrator access always start off."));
    privacy->addWidget(text("Select the DiskLens version in the footer to manage checks for updates on GitHub. Scan data stays on this computer."));

    auto about=page("About",Symbol::Info,"Read-only disk usage analysis for Linux.");
    auto info=card(about);
    info->addWidget(text(QString("iruixos DiskLens  ·  %1  ·  MIT").arg(version),"heading"));
    info->addWidget(text(QString("Qt %1  ·  %2  ·  Qt in the AppImage uses LGPLv3").arg(qVersion(),QSysInfo::currentCpuArchitecture())));
    info->addWidget(text("Select the version in the main window footer to check for app updates."));
    auto helper=card(about);
    auto helperLabel=text({},"profileCaption");
    helperLabel->setObjectName("helperVersion");
    helper->addWidget(helperLabel);
    helper->addWidget(text("The optional helper lets you scan protected folders. Each administrator scan requires your approval."));
    auto install=button("installHelper","Install admin helper…");
    auto recheck=button("refreshHelper","Check again");
    auto setupActions=new QHBoxLayout;
    setupActions->addWidget(install);
    setupActions->addWidget(recheck);
    setupActions->addStretch();
    helper->addLayout(setupActions);
    auto links=new QHBoxLayout;
    auto web=button("website","iruixos.com");
    auto git=button("github","iruixos on GitHub");
    auto notices=button("licences","Licences");
    for (auto action:{web,git,notices}) links->addWidget(action);
    links->addStretch();
    about->addLayout(links);
    QObject::connect(web,&QPushButton::clicked,&dialog,[&]{desktop.openWebsite(&dialog);});
    QObject::connect(git,&QPushButton::clicked,&dialog,[&]{desktop.openWebsite(&dialog,Desktop::Website::GitHub);});
    QObject::connect(notices,&QPushButton::clicked,&dialog,[&]{licences(&dialog);});
    auto updateHelper=[&]{
        if (!recheck->isEnabled()) return;
        recheck->setEnabled(false);
        install->hide();
        helperLabel->setText("Checking admin helper…");
        readAsync<ReadQueue::Package>(&dialog,setup.inspect,[&](HelperSetup::Status state){
            showHelperSetup(helperLabel,install,setup.manager,state,available());
            recheck->setEnabled(true);
        });
    };
    QObject::connect(recheck,&QPushButton::clicked,&dialog,updateHelper);
    QObject::connect(qApp,&QGuiApplication::applicationStateChanged,&dialog,[&](Qt::ApplicationState state){
        if (state==Qt::ApplicationActive && helperLabel->isVisible() && !dialog.findChild<QDialog*>("helperDialog"))
            updateHelper();
    });
    QObject::connect(helperLink,&QPushButton::clicked,&dialog,[&]{sections->setCurrentRow(pages->count()-1);});
    QObject::connect(install,&QPushButton::clicked,&dialog,[&]{
        setup.install(&dialog,install->property("upgrade").toBool());
        updateHelper();
    });
    QObject::connect(sections,&QListWidget::currentRowChanged,&dialog,[&](int index){
        pages->setCurrentIndex(index);
        if (index==pages->count()-1) updateHelper();
    });
    sections->setCurrentRow(0);
    sections->setFocus();

    auto format=[&]{return SizeFormat{units->currentIndex()==1,digits->currentIndex()-1};};
    auto example=[&]{
        sample->setText("12,345,678,900 bytes  →  "+amount(12345678900ULL,format()));
    };
    for (auto field:{units,digits}) QObject::connect(field,&QComboBox::currentIndexChanged,&dialog,example);
    auto updatePower=[&]{
        const bool both=sleep->isChecked() && shutdown->isChecked();
        warning->setVisible(!both);
        warning->setText(!sleep->isChecked() && !shutdown->isChecked()?
            "Both protections are off. Sleep or shutdown can interrupt your scan.":
            sleep->isChecked()?"Shutdown or restart can end your scan and discard unsaved results.":
                               "Sleep can interrupt your scan.");
    };
    for (auto field:{sleep,shutdown}) QObject::connect(field,&QCheckBox::toggled,&dialog,updatePower);
    auto updateStorage=[&]{
        const bool enabled=writable && remember->isChecked();
        remember->setEnabled(writable);
        scale->setEnabled(enabled);
        const auto percent=scale->currentData().toInt();
        const QSize room=parent->screen()->availableGeometry().size()*activeScale/percent;
        const bool crowded=percent>activeScale && (room.width()<870 || room.height()<740);
        scaleNote->setText(!enabled?"Interface size requires saved preferences and takes effect next launch.":
            crowded?"The window may exceed this screen. Launch with --system-scale to return to system size.":
                    "Applied on the next launch, relative to your desktop scale.");
        theme::tone(scaleNote,crowded && enabled?"warning":"");
        storageInfo->setText(!writable?"Storage unavailable. Changes apply only to this window.":
                               enabled?"Local file  ·  iruixos-disklens.conf":"Next launch will use the defaults.");
    };
    QObject::connect(remember,&QCheckBox::toggled,&dialog,updateStorage);
    QObject::connect(scale,&QComboBox::currentIndexChanged,&dialog,updateStorage);
    QObject::connect(style,&QComboBox::activated,&dialog,[&]{edit.explicitAnimation=true;});

    auto footer=new QFrame;
    footer->setObjectName("settingsFooter");
    auto actions=new QHBoxLayout(footer);
    actions->setContentsMargins(20,13,20,13);
    actions->setSpacing(10);
    auto defaults=button("restoreDefaults","Restore defaults");
    auto cancel=button("cancelSettings","Cancel");
    auto save=button("saveSettings",writable?"Save settings":"Apply for session");
    save->setDefault(true);
    actions->addWidget(defaults);
    actions->addStretch();
    auto session=text("This window only","powerWarning");
    session->setVisible(!writable);
    actions->addWidget(session);
    actions->addWidget(cancel);
    actions->addWidget(save);
    outer->addWidget(footer);
    auto populate=[&](const Settings &v) {
        themes->button(int(v.theme))->setChecked(true);
        style->setCurrentIndex(int(v.indicator));
        reduced->setChecked(v.reducedMotion);
        scale->setCurrentIndex(scale->findData(v.scale));
        profile->setProfile(v.profile);
        limit->setCurrentIndex(std::find(Settings::limits.begin(),Settings::limits.end(),v.rankCount)
                               -Settings::limits.begin());
        landing->setCurrentIndex(v.landingTab);
        units->setCurrentIndex(v.sizes.decimal);
        digits->setCurrentIndex(v.sizes.precision+1);
        shares->setChecked(v.percentages);
        sleep->setChecked(v.protectSleep);
        shutdown->setChecked(v.protectShutdown);
        hide->setChecked(v.hideFolders);
        remember->setChecked(v.remember);
        example();
        updateStorage();
        updatePower();
    };
    populate(initial);
    QObject::connect(defaults,&QPushButton::clicked,&dialog,[&]{
        Settings reset;
        // Resetting the UI must never opt back into persistence by itself.
        reset.remember=remember->isChecked();
        populate(reset);
        edit.explicitAnimation=true;
        if (writable) {
            session->setText("Defaults selected");
            session->show();
        }
    });
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(save,&QPushButton::clicked,&dialog,&QDialog::accept);
    if (dialog.exec()!=QDialog::Accepted) {
        theme::apply(initial.theme);
        return {};
    }
    auto &v=edit.values;
    v.theme=Theme(themes->checkedId());
    v.indicator=Indicator(style->currentIndex());
    v.reducedMotion=reduced->isChecked();
    v.scale=scale->isEnabled()?scale->currentData().toInt():100;
    v.profile=profile->profile();
    v.rankCount=Settings::limits.at(limit->currentIndex());
    v.landingTab=landing->currentIndex();
    v.sizes=format();
    v.percentages=shares->isChecked();
    v.protectSleep=sleep->isChecked();
    v.protectShutdown=shutdown->isChecked();
    v.hideFolders=hide->isChecked();
    v.remember=remember->isChecked();
    return edit;
}
}
