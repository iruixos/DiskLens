#include "activity.hpp"
#include "theme.hpp"
#include "widgets.hpp"
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <fstream>
#include <unistd.h>

namespace lens {

void ScanMetrics::sample(qint64 elapsedMs,const ScanActivity &sample,bool walking,bool paused) {
    if (paused && pausedAt<0) pausedAt=elapsedMs;
    if (!paused && pausedAt>=0) {
        pausedMs+=elapsedMs-pausedAt;
        pausedAt=-1;
    }
    activeMs=(paused?pausedAt:elapsedMs)-pausedMs;
    perSecond.reset();
    quietMs=0;
    if (!walking || paused) {
        recent.clear();
        return;
    }
    const auto &counts=sample.summary.counts;
    const auto entries=counts.dirs+counts.files;
    if (volume!=sample.position || (!recent.empty() &&
        (entries<recent.back().entries || activeMs<recent.back().ms))) recent.clear();
    // The rate window expires in three seconds. Track the last reported
    // change separately so a slow device never looks like a paused scan.
    if (recent.empty() || entries!=recent.back().entries || skipped!=counts.skipped) lastChange=activeMs;
    volume=sample.position;
    skipped=counts.skipped;
    quietMs=activeMs-lastChange;
    while (!recent.empty() && activeMs-recent.front().ms>3000) recent.pop_front();
    if (!recent.empty() && activeMs==recent.back().ms) recent.back().entries=entries;
    else recent.push_back({activeMs,entries});
    const uint64_t duration=activeMs-recent.front().ms;
    const uint64_t delta=entries-recent.front().entries;
    if (duration>=500 && delta<=(UINT64_MAX-duration/2)/1000)
        perSecond=(delta*1000+duration/2)/duration;
}

namespace {
// Read the desktop's own resident pages, independently of the files being
// scanned. No privileged process needs access to file contents for this.
QString desktopMemory(SizeFormat format) {
    uint64_t virtualPages,resident;
    const auto page=sysconf(_SC_PAGESIZE);
    if (page<=0 || !(std::ifstream("/proc/self/statm")>>virtualPages>>resident)) return "—";
    return amount(resident*page,format);
}

// One line of literal text, including for paths containing markup, line
// breaks or bidi overrides. Keep the leaf visible at narrow window sizes.
QString nameText(const std::string &raw) {
    QString value=display(raw);
    for (auto &ch:value) {
        if (ch.category()==QChar::Other_Control || ch.category()==QChar::Separator_Line ||
            ch.category()==QChar::Separator_Paragraph || (ch.unicode()>=0x202a && ch.unicode()<=0x202e) ||
            (ch.unicode()>=0x2066 && ch.unicode()<=0x2069)) ch=QChar::ReplacementCharacter;
    }
    return value;
}

class PathLabel final : public QLabel {
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setPen(palette().windowText().color());
        p.drawText(contentsRect(),Qt::AlignVCenter|Qt::AlignLeft|Qt::TextSingleLine,
                   fontMetrics().elidedText(text(),Qt::ElideLeft,contentsRect().width()));
    }
public:
    explicit PathLabel(const char *id) {
        setTextFormat(Qt::PlainText);
        setObjectName(id);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
};

QLabel *line() {
    auto *rule=new QLabel;
    rule->setFixedHeight(1);
    rule->setObjectName("divider");
    return rule;
}
}

ActivityPanel::ActivityPanel() {
    setObjectName("activity");
    setMaximumWidth(500);
    auto *layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(8);
    auto *top=new QHBoxLayout;
    disk=new QLabel;
    top->addWidget(disk);
    mount=new PathLabel("scanMount");
    top->addWidget(mount,1);
    volumes=new QLabel;
    volumes->setObjectName("scanVolumes");
    volumes->setToolTip("Mounts in this scan. Finished mounts can include skipped entries.");
    top->addWidget(volumes);
    layout->addLayout(top);
    layout->addWidget(line());
    layout->addStretch();
    auto *grid=new QGridLayout;
    grid->setVerticalSpacing(1);
    grid->setHorizontalSpacing(12);
    grid->setColumnStretch(0,1);
    grid->setColumnStretch(1,1);
    grid->setRowMinimumHeight(2,12);
    auto reading=[&](int row,int column,const char *id,const QString &title,const QString &tip) {
        auto *caption=new QLabel(title);
        caption->setObjectName("subtle");
        auto *value=new QLabel("—");
        value->setObjectName(id);
        value->setProperty("reading",true);
        // Keep the changing number as the accessible name of the label.
        value->setAccessibleDescription(title);
        value->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        caption->setBuddy(value);
        caption->setToolTip(tip);
        value->setToolTip(tip);
        grid->addWidget(caption,row,column);
        grid->addWidget(value,row+1,column);
        return value;
    };
    entries=reading(0,0,"scanEntries","Entries processed","Files and directories counted across this scan.");
    rate=reading(0,1,"scanRate","Recent rate","Entries per second over the last three seconds of walking folders.");
    elapsed=reading(3,0,"scanElapsed","Active time","Time since the scan started, excluding pauses.");
    memory=reading(3,1,"scanMemory","App memory","Current resident memory of the desktop app only.");
    helper=new QLabel;
    helper->setObjectName("helperPeak");
    helper->setToolTip("Highest resident memory reported by the administrator helper during this scan.");
    grid->addWidget(helper,5,1);
    layout->addLayout(grid);
    layout->addStretch();
    layout->addWidget(line());
    auto *bottom=new QHBoxLayout;
    auto *folderIcon=picture(icon(Symbol::Folder,&Palette::folder),18);
    bottom->addWidget(folderIcon);
    folder=new PathLabel("scanFolder");
    bottom->addWidget(folder,1);
    reveal=new QPushButton("Show folder");
    reveal->setObjectName("showScanFolder");
    reveal->setCursor(Qt::PointingHandCursor);
    reveal->setCheckable(true);
    reveal->setToolTip("Show an abbreviated folder name during this scan only. Anyone viewing your screen can see it.");
    connect(reveal,&QPushButton::toggled,this,&ActivityPanel::displayFolder);
    bottom->addWidget(reveal);
    layout->addLayout(bottom);
}

void ActivityPanel::displayFolder() {
    reveal->setText(reveal->isChecked()?"Hide folder":"Show folder");
    folder->setText(!reveal->isChecked()?"Folder names hidden":
                    abbreviated.isEmpty()?"Waiting for a folder…":abbreviated);
}

void ActivityPanel::begin(bool administrator,SizeFormat sizes,bool hideFolders) {
    clear();
    format=sizes;
    hiddenFolders=hideFolders;
    reveal->setVisible(!hiddenFolders);
    const auto accent=administrator?&Palette::gold:&Palette::link;
    disk->setPixmap(icon(Symbol::Disk,accent).pixmap(QSize(20,20),devicePixelRatioF()));
    rate->setStyleSheet("color:"+(colors.*accent).name());
    present({},Progress::Discovering,0,false,false);
}

void ActivityPanel::present(const ScanActivity &sample,Progress::Stage stage,qint64 elapsedMs,bool paused,bool stopping) {
    const bool walking=stage==Progress::Walking && sample.position;
    const bool legacy=sample.position && !sample.volumes;
    const bool ended=stopping || stage==Progress::Ranking || stage==Progress::Transferring ||
                     stage==Progress::Comparing || stage==Progress::Restoring;
    const auto total=sample.summary.counts.dirs+sample.summary.counts.files;
    metrics.sample(elapsedMs,sample,walking && !stopping,paused);
    entries->setText(number(total));
    rate->setText(metrics.perSecond?number(*metrics.perSecond)+"/s":QString("—"));
    elapsed->setText(elapsedText(metrics.activeMs));
    if (elapsedMs>=nextMemoryCheck) {
        memory->setText(desktopMemory(format));
        nextMemoryCheck=elapsedMs+1000;
    }
    helper->setVisible(sample.helperPeak!=0);
    if (sample.helperPeak) helper->setText("Helper peak  "+amount(sample.helperPeak,format));
    // Keep the volume visible until its pending request returns.
    if (ended && (!walking || sample.mount.empty())) mount->setText("Scan totals");
    else if (legacy) mount->setText(QString("Volume %1").arg(sample.position));
    else mount->setText(sample.mount.empty()?"Finding mounts…":nameText(sample.mount));
    if (sample.volumes && sample.position && !ended)
        volumes->setText(QString("Volume %1 of %2  ·  %3 finished").arg(sample.position).arg(sample.volumes).arg(sample.completed));
    else if (sample.volumes)
        volumes->setText(QString("%1 of %2 volumes finished").arg(sample.completed).arg(sample.volumes));
    else volumes->setText(legacy?"Basic progress":"");
    if (hiddenFolders) {
        reveal->setEnabled(false);
        folder->setText("Folder names hidden");
        return;
    }
    reveal->setEnabled(!legacy && !ended);
    abbreviated=!ended && !legacy?nameText(sample.folder):QString();
    if (reveal->isEnabled()) displayFolder();
    else {
        reveal->setChecked(false);
        folder->setText(legacy?"Update helper for folder names":"No active folder");
    }
}

void ActivityPanel::clear() {
    metrics={};
    nextMemoryCheck=0;
    abbreviated.clear();
    reveal->setChecked(false);
    for (auto *value:{mount,volumes,entries,rate,elapsed,memory,helper,folder}) value->clear();
}
}
