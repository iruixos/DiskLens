// Adapted from iruixos Vocum and LinkWatch under assets/LICENSE-iruixos.txt.
#include "update_view.hpp"
#include <QDateTime>
#include "brandcredit.hpp"
#include "axi.hpp"
#include "window.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextBrowser>
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
#include <QAccessibilityHints>
#include <QStyleHints>
#endif

namespace lens {
namespace {
constexpr int compactPixels=12;
}

VersionButton::VersionButton(QWidget *owner):QAbstractButton(owner),pulse(this) {
    setObjectName("disklensVersion");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    pulse.setObjectName("updatePulse");
    pulse.setDuration(2400);
    pulse.setLoopCount(-1);
    pulse.setStartValue(0.);
    pulse.setEndValue(1.);
    pulse.setEasingCurve(QEasingCurve::SineCurve);
    connect(&pulse,&QVariantAnimation::valueChanged,this,[this]{update();});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
    connect(QApplication::styleHints()->accessibility(),&QAccessibilityHints::motionPreferenceChanged,
            this,&VersionButton::refreshMotion);
#endif
    setStatus(false);
}

QSize VersionButton::minimumSizeHint() const {
    // Short installed versions still need room for the compact percentage line.
    auto compact=font();
    compact.setPixelSize(compactPixels);
    const int normal=fontMetrics().horizontalAdvance("DiskLens "+QString(version))+17;
    const int narrow=QFontMetrics(compact).horizontalAdvance("downloading… (100%)")+4;
    return {qMax(normal,narrow),qMax(34,fontMetrics().height()+8)};
}

QSize VersionButton::sizeHint() const {
    const auto base=minimumSizeHint();
    if (target.isEmpty()) return base;
    // Leave the compact dashboard's space for scan controls. Reserve all three
    // digits so the status text beside us doesn't move as the download advances.
    const int wide=fontMetrics().horizontalAdvance(target+" downloading… (100%)")+8;
    return window()->width()-840>=wide-base.width()?QSize(wide,base.height()):base;
}

bool VersionButton::event(QEvent *event) {
    const bool handled=QAbstractButton::event(event);
    switch (event->type()) {
    case QEvent::Show: case QEvent::Hide: case QEvent::StyleChange:
        refreshMotion();
        break;
    case QEvent::Enter: case QEvent::Leave: case QEvent::FocusIn: case QEvent::FocusOut:
        update();
        break;
    default: break;
    }
    return handled;
}

void VersionButton::keyPressEvent(QKeyEvent *event) {
    if (event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter) {
        event->accept();
        if (!event->isAutoRepeat()) click();
    } else QAbstractButton::keyPressEvent(event);
}

void VersionButton::setStatus(bool value,const QString &build,int progress) {
    ready=value;
    target=build.isEmpty()?QString():"DiskLens "+build;
    if (target.isEmpty()) {
        setText("DiskLens "+QString(version));
        setToolTip(ready?"Update ready · View and restart":"Check for updates and change update settings");
        setAccessibleName(text()+" · "+toolTip());
    } else {
        percent=qBound(0,progress,100);
        transfer=percent==100?"verifying… (100%)":QString("downloading… (%1%)").arg(percent);
        setText(target+" "+transfer);
        setAccessibleName(text()+" · View update progress");
        setToolTip(accessibleName());
    }
    refreshMotion();
}

void VersionButton::setReducedMotion(bool value) {
    reducedMotion=value;
    refreshMotion();
}

void VersionButton::refreshMotion() {
    const bool run=ready && !theme::developer() && isVisible() && !window()->isMinimized() && !reducedMotion && allowsMotion(*this);
    if (run && pulse.state()!=QAbstractAnimation::Running) pulse.start();
    if (!run) pulse.stop();
    update();
}

void VersionButton::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool active=underMouse() || hasFocus();
    const double amount=pulse.state()==QAbstractAnimation::Running?pulse.currentValue().toDouble():.5;
    if (ready && theme::developer()) {
        axi::diamond(p,{width()-7.,height()/2.},5,colors.good);
    } else if (ready) {
        p.setPen(Qt::NoPen);
        p.setBrush(theme::mix(colors.link,colors.good,amount));
        const qreal r=2.6+1.5*amount;
        p.drawEllipse(QPointF(width()-7,height()/2.),r,r);
    }
    auto f=font();
    constexpr auto align=Qt::AlignVCenter|Qt::AlignLeft;
    if (!target.isEmpty()) {
        const auto area=rect().adjusted(2,0,-2,-3);
        p.setPen(active?colors.ink:colors.link);
        if (width()<fontMetrics().horizontalAdvance(target+" downloading… (100%)")+4) {
            f.setPixelSize(compactPixels);
            p.setFont(f);
            const auto row=area.adjusted(0,0,0,-area.height()/2);
            p.drawText(row,align,p.fontMetrics().elidedText(target,Qt::ElideMiddle,row.width()));
            p.drawText(row.translated(0,area.height()/2),align,transfer);
        } else {
            p.drawText(area,align,text());
        }
        const QRectF track(area.x(),height()-3,area.width(),2);
        p.fillRect(track,colors.border);
        p.fillRect(QRectF(track.x(),track.y(),track.width()*percent/100.,track.height()),
                   theme::brand(track.topLeft(),track.topRight()));
    } else {
        f.setUnderline(active || ready);
        p.setFont(f);
        p.setPen(ready && !theme::developer()?theme::mix(colors.link,colors.ink,amount):active || ready?colors.link:colors.muted);
        p.drawText(rect().adjusted(2,0,-11,0),align,text());
    }
    if (hasFocus()) {
        if (theme::developer()) {
            p.setPen(QPen(colors.link,axi::hairline));
            p.setBrush(Qt::NoBrush);
            p.drawRect(rect().adjusted(1,1,-1,-1));
            return;
        }
        p.setPen(QPen(colors.warning,1,Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),4,4);
    }
}

namespace {
QLabel *line(const char *name,const QString &text={}) {
    auto label=new QLabel;
    label->setObjectName(name);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setText(text);
    return label;
}

QPushButton *action(const char *name,const char *text) {
    auto button=new QPushButton(text);
    button->setObjectName(name);
    // A notification appearing while someone types must never accept a restart.
    button->setAutoDefault(false);
    button->setDefault(false);
    return button;
}

QLabel *heading(QVBoxLayout *layout,QLabel *mark,const char *name) {
    auto row=new QHBoxLayout;
    row->setSpacing(14);
    auto title=line(name);
    row->addWidget(mark,0,Qt::AlignVCenter);
    row->addWidget(title,1);
    layout->addLayout(row);
    return title;
}

QSize limit(QWidget *owner) {
    return owner->size().boundedTo(owner->screen()->availableGeometry().size())-QSize(32,60);
}

class OfflineNotes final : public QTextBrowser {
    // Render only the bundled text, even for Markdown containing images or links.
    QVariant loadResource(int,const QUrl &) override {return {};}
};

// Only headings have this role. Qt::UserRole stays reserved for a verified offer.
constexpr int sectionRole=Qt::UserRole+1;
constexpr int versionRole=Qt::UserRole+2;
constexpr int dateRole=Qt::UserRole+3;
class VersionDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        auto size=QStyledItemDelegate::sizeHint(option,index);
        return {size.width()+20,qMax(32,size.height()+10)};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        const auto section=index.data(sectionRole);
        if (!section.isValid()) {
            QStyleOptionViewItem row(option);
            initStyleOption(&row,index);
            const auto date=index.data(dateRole).toString();
            const auto area=row.rect.adjusted(10,0,-10,0);
            const int space=area.width()-row.decorationSize.width()-row.fontMetrics.horizontalAdvance(date)-24;
            row.text=row.fontMetrics.elidedText(index.data(versionRole).toString(),Qt::ElideMiddle,qMax(0,space));
            const auto style=row.widget?row.widget->style():QApplication::style();
            style->drawControl(QStyle::CE_ItemViewItem,&row,p,row.widget);
            p->save();
            p->setFont(row.font);
            p->setPen(row.state & QStyle::State_Selected?colors.ink:colors.secondary);
            p->drawText(area,Qt::AlignRight|Qt::AlignVCenter,date);
            p->restore();
            return;
        }
        const QColor tint=section.toBool()?colors.warning:colors.good;
        const auto label=index.data().toString().toUpper();
        p->save();
        p->fillRect(option.rect,colors.panel);
        auto font=option.font;
        font.setWeight(QFont::DemiBold);
        font.setLetterSpacing(QFont::AbsoluteSpacing,.7);
        if (font.pixelSize()>0) font.setPixelSize(qMax(12,font.pixelSize()-2));
        p->setFont(font);
        p->setPen(tint);
        const auto text=option.rect.adjusted(10,0,-10,0);
        p->drawText(text,Qt::AlignLeft|Qt::AlignVCenter,label);
        const int start=text.left()+p->fontMetrics().horizontalAdvance(label)+12;
        if (start<text.right()) {
            if (theme::developer()) p->setPen(QPen(axi::rule,axi::hairline));
            else p->setPen(theme::mix(colors.panel,tint,.45));
            p->drawLine(start,text.center().y(),text.right(),text.center().y());
        }
        p->restore();
    }
};
}

UpdateDialog::UpdateDialog(QWidget *owner):QDialog(owner) {
    setObjectName("disklensUpdates");
    setWindowTitle("DiskLens updates");
    setModal(true);
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(24,20,24,22);
    layout->setSpacing(16);
    mark=new QLabel;
    title=heading(layout,mark,"updateTitle");
    scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto content=new QWidget;
    auto body=new QVBoxLayout(content);
    body->setContentsMargins(0,0,0,0);
    body->setSpacing(14);
    body->setAlignment(Qt::AlignTop);
    description=line("updateDescription");
    body->addWidget(description);
    versions=new QComboBox;
    versions->setObjectName("updateVersions");
    versions->setAccessibleName("Verified DiskLens versions");
    versionModel=new QStandardItemModel(versions);
    versions->setModel(versionModel);
    versions->setItemDelegate(new VersionDelegate(versions));
    versions->view()->setIconSize(versions->iconSize());
    versions->view()->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    versions->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    versions->setMaxVisibleItems(10);
    body->addWidget(versions);
    progress=new QProgressBar;
    progress->setObjectName("updateProgress");
    progress->setAccessibleName("Downloading DiskLens");
    progress->setRange(0,100);
    progress->setTextVisible(false);
    body->addWidget(progress);
    auto card=new QFrame;
    card->setObjectName("card");
    preferences=card;
    auto options=new QVBoxLayout(card);
    options->setContentsMargins(17,15,17,15);
    options->setSpacing(13);
    automatic=new QCheckBox("Check and download updates on startup");
    automatic->setObjectName("automaticUpdates");
    options->addWidget(automatic);
    auto schedule=new QHBoxLayout;
    auto caption=line("updateSchedule","Check again");
    interval=new QComboBox;
    interval->setObjectName("updateInterval");
    interval->setAccessibleName("Check again while DiskLens is open");
    interval->addItem("Only on startup",0);
    interval->addItem("Every hour",1);
    for (int hours:{6,12,24}) interval->addItem(QString("Every %1 hours").arg(hours),hours);
    caption->setBuddy(interval);
    schedule->addWidget(caption);
    schedule->addStretch();
    schedule->addWidget(interval);
    options->addLayout(schedule);
    previews=new QCheckBox("Include pre-releases");
    previews->setObjectName("includePrereleases");
    previews->setToolTip("Receive signed early builds. Returning from a pre-release to stable turns this off.");
    options->addWidget(previews);
    hold = new QCheckBox("Keep this version");
    hold->setObjectName("keepVersion");
    hold->setToolTip("Pause routine updates for this copy in both applications. Choose version remains available.");
    hold->hide();
    options->addWidget(hold);
    pause = new QComboBox;
    pause->setObjectName("pauseChecks");
    pause->setAccessibleName("Pause scheduled checks in Verity");
    pause->setToolTip("Pauses scheduled checks and reminders. A manual check does not end the pause.");
    pause->hide();
    options->addWidget(pause);
    body->addWidget(card);
    warning=line("updateWarning");
    body->addWidget(warning);
    releases=action("openReleases","Open releases");
    body->addWidget(releases,0,Qt::AlignLeft);
    privacy=line("updatePrivacy");
    body->addWidget(privacy);
    scroll->setWidget(content);
    layout->addWidget(scroll,1);
    auto buttons=new QHBoxLayout;
    dismiss=action("dismissUpdates","Close");
    manual=action("manualUpdates","Manual only");
    enable=action("enableUpdates","Enable automatic checks");
    choose=action("chooseVersion","Choose version…");
    refresh=action("refreshVersions","Refresh");
    prepare=action("prepareVersion","Prepare update");
    check=action("checkUpdates","Check for updates");
    install=action("installUpdate","Restart && install");
    install->setAccessibleName("Restart and install");
    buttons->addWidget(choose);
    buttons->addWidget(refresh);
    buttons->addStretch();
    for (auto button:{dismiss,manual,check,enable,install,prepare}) buttons->addWidget(button);
    layout->addLayout(buttons);
}

void UpdateDialog::setVersions(const QList<VersionChoice> &choices) {
    const auto previous=versions->currentData().toJsonObject();
    const QSignalBlocker block(versions);
    versions->clear();
    // Keep the supervisor's ordering within each channel, including Latest stable.
    // Numeric versions can be previews too, so always use its verified classification.
    QList<VersionChoice> stable,early;
    for (const auto &choice:choices)
        (choice.offer["prerelease"].toBool()?early:stable).append(choice);
    int selected=-1;
    for (bool preview:{false,true}) {
        const auto &group=preview?early:stable;
        if (group.isEmpty()) continue;
        if (!stable.isEmpty() && !early.isEmpty()) {
            auto item=new QStandardItem(preview?"Pre-releases":"Stable releases");
            item->setFlags(Qt::NoItemFlags);
            item->setData(preview,sectionRole);
            versionModel->appendRow(item);
        }
        const auto mark=preview?icon(Symbol::Layers,&Palette::warning):icon(Symbol::Shield,&Palette::good);
        for (const auto &[name,offer,publishedAt]:group) {
            const auto channel=preview?"Pre-release":offer["latest"].toBool()?"Latest stable":"Stable";
            const auto caption=name+"  ·  "+channel;
            const auto local=QDateTime::fromString(publishedAt,Qt::ISODate).toLocalTime();
            const auto date=local.isValid()?QLocale::c().toString(local.date(),"d MMM yyyy"):QString("Date unavailable");
            const auto when=local.isValid()?"Published "+date+" at "+local.toString("HH:mm")+" (local time)":date;
            const int row=versions->count();
            versions->addItem(mark,caption+"  ·  "+date,offer);
            versions->setItemData(row,caption,versionRole);
            versions->setItemData(row,date,dateRole);
            versions->setItemData(row,caption+"  ·  "+when,Qt::ToolTipRole);
            versions->setItemData(row,caption+"  ·  "+when,Qt::AccessibleTextRole);
            if (selected<0 || offer==previous) selected=row;
        }
    }
    versions->setCurrentIndex(selected);
}

void UpdateDialog::reject() {
    if (!installing) QDialog::reject();
}

void UpdateDialog::fit() {
    ensurePolished();
    mark->setPixmap(logo().pixmap(QSize(44,44),devicePixelRatioF()));
    const auto maximum=limit(parentWidget());
    const int width=qMin(532,maximum.width());
    const int room=width-48-style()->pixelMetric(QStyle::PM_ScrollBarExtent)-2;
    auto body=scroll->widget()->layout();
    const int content=qMax(body->totalHeightForWidth(room),scroll->widget()->minimumSizeHint().height());
    const int height=content+qMax(44,title->heightForWidth(width-108))+qMax(46,install->sizeHint().height())+78;
    setFixedSize(width,qMin(maximum.height(),qMax(210,height)));
}

void fitResult(QDialog *dialog) {
    const auto maximum=limit(dialog->parentWidget());
    dialog->setMaximumSize(maximum);
    dialog->resize(QSize(562,dialog->findChild<QTextBrowser*>()?462:228).boundedTo(maximum));
}

QDialog *updateResult(QWidget *owner,const QString &result) {
    auto dialog=new QDialog(owner);
    dialog->setObjectName("updateResult");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModal(true);
    dialog->setWindowTitle("DiskLens update");
    auto layout=new QVBoxLayout(dialog);
    layout->setContentsMargins(24,22,24,22);
    layout->setSpacing(14);
    auto mark=new QLabel;
    mark->setPixmap(logo().pixmap(QSize(44,44),owner->devicePixelRatioF()));
    auto title=heading(layout,mark,"updateResultTitle");
    bool updated=result=="updated";
    const auto build=QString(version)+(packageRevision>1?QString(" r%1").arg(packageRevision):QString());
    title->setText(updated?"DiskLens "+build+" installed":"DiskLens "+build+" reopened");
    const QString message=updated?"Update complete. DiskLens is ready to scan in standard mode.":
        result=="restored"?"The new version could not start. DiskLens restored your previous AppImage.":
        "The update could not be installed. Your previous AppImage is unchanged.";
    layout->addWidget(line("updateResultDetail",message));
    if (updated) {
        layout->addWidget(line("heading","What’s new"));
        auto notes=new OfflineNotes;
        notes->setObjectName("releaseNotes");
        notes->setAccessibleName("Release notes");
        notes->setOpenExternalLinks(false);
        notes->setOpenLinks(false);
        notes->setTextInteractionFlags(Qt::TextSelectableByKeyboard|Qt::TextSelectableByMouse);
        notes->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        QFile file(QCoreApplication::applicationDirPath()+"/../updates/changes.md");
        if (file.open(QIODevice::ReadOnly) && file.size()>0 && file.size()<=65536)
            notes->document()->setMarkdown(QString::fromUtf8(file.readAll()),QTextDocument::MarkdownNoHTML);
        else notes->setPlainText("This build has no release notes.");
        notes->moveCursor(QTextCursor::Start);
        layout->addWidget(notes,1);
    }
    auto close=action("closeUpdateResult","Close");
    layout->addWidget(close,0,Qt::AlignRight);
    close->setFocus();
    QObject::connect(close,&QPushButton::clicked,dialog,&QDialog::accept);
    fitResult(dialog);
    return dialog;
}
}

namespace lens {

void UpdateDialog::updatePause(const QJsonObject &policy) {
    pause->clear();
    pause->setVisible(policy.contains("generation"));
    if (!policy.contains("generation")) return;
    const auto now = QDateTime::currentSecsSinceEpoch();
    auto label = [now](qint64 value) -> QString {
        if (value == 1) return "Paused until resumed";
        if (value <= now) return {};
        return "Paused until " + QDateTime::fromSecsSinceEpoch(value).toString("dd MMM yyyy hh:mm");
    };
    const auto current = label(policy["pause_until"].toInteger());
    const auto global = label(policy["pause_all"].toInteger());
    pause->addItem(current.isEmpty() ? "Pause checks…" : current, "keep");
    if (!current.isEmpty()) pause->addItem("Resume checks", "resume");
    pause->addItem("6 hours", "6h");
    pause->addItem("12 hours", "12h");
    pause->addItem("1 day", "day");
    pause->addItem("1 week", "week");
    pause->addItem("2 weeks", "fortnight");
    pause->addItem("1 month", "month");
    pause->addItem("Indefinitely", "indefinite");
    if (!global.isEmpty()) {
        pause->setItemText(0, "All apps · " + global);
        pause->setToolTip("Verity paused all apps. The individual pause is preserved. Resume all in Verity.");
    } else pause->setToolTip("A manual check does not end the pause.");
    pause->setMinimumContentsLength(16);
    pause->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
}
}
