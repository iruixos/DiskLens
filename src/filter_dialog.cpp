#include "type_view.hpp"
#include "theme.hpp"
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace lens {
namespace {
QLabel *caption(const QString &text,const char *style) {
    auto label=new QLabel(text);
    label->setObjectName(style);
    label->setTextFormat(Qt::PlainText);
    return label;
}
QPushButton *action(const char *name,const QString &label) {
    auto button=new QPushButton(label);
    button->setObjectName(name);
    button->setAutoDefault(false);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}
QComboBox *options(const QString &name,const QStringList &labels) {
    auto box=new QComboBox;
    box->setObjectName(name);
    box->addItems(labels);
    return box;
}
QDateEdit *calendar(const char *name,const QString &label) {
    auto field=new QDateEdit;
    field->setObjectName(name);
    field->setAccessibleName(label);
    field->setDisplayFormat("yyyy-MM-dd");
    field->setCalendarPopup(true);
    field->setKeyboardTracking(false);
    return field;
}
struct Limit {
    QLineEdit *value=new QLineEdit;
    QComboBox *unit;
    Limit(QGridLayout *grid,int column,const QString &name,const QString &label):
        unit(options(name+"Unit",SizeBound::units)) {
        value->setObjectName(name);
        value->setMaxLength(28);
        value->setPlaceholderText("No limit");
        value->setAccessibleName(label);
        value->setToolTip("Decimal values such as 1.5 are allowed.");
        unit->setAccessibleName(label+" unit");
        auto row=new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(value,1);
        row->addWidget(unit);
        grid->addWidget(caption(label,"filterLabel"),2,column);
        grid->addLayout(row,3,column);
    }
    void set(const SizeBound &bound) const {
        value->setText(bound.text);
        unit->setCurrentIndex(bound.unit);
    }
    SizeBound get() const {return {value->text().trimmed(),unit->currentIndex()};}
};
}

std::optional<ItemFilter> editFilters(QWidget *parent,const Report &report,const ItemFilter &current) {
    QDialog dialog(parent);
    dialog.setObjectName("filterDialog");
    dialog.setWindowTitle("DiskLens filters");
    auto layout=new QVBoxLayout(&dialog);
    layout->setContentsMargins(22,18,22,18);
    layout->setSpacing(12);
    auto top=new QHBoxLayout;
    top->addWidget(picture(icon(Symbol::Filter,&Palette::link),24));
    top->addWidget(caption("Filter items","settingsTitle"));
    top->addStretch();
    if (report.condensed()) top->addWidget(caption("Indexed rows only","indexedOnly"));
    layout->addLayout(top);
    auto sizes=new QHBoxLayout;
    auto measure=options("filterMetric",{"Allocated size","Apparent size"});
    measure->setAccessibleName("Measure size limits by");
    measure->setEnabled(report.canCompare());
    auto sizeHint=caption({},"settingsIntro");
    sizeHint->setWordWrap(true);
    sizeHint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    sizes->addWidget(measure);
    sizes->addWidget(sizeHint,1);
    layout->addLayout(sizes);

    auto quick=new QHBoxLayout;
    auto large=action("overOne","Files > 1 GiB");
    auto huge=action("overTen","Files > 10 GiB");
    auto recent=action("lastMonth","Last 30 days");
    for (auto button:{large,huge,recent}) quick->addWidget(button,1);
    layout->addLayout(quick);

    auto card=new QFrame;
    card->setObjectName("card");
    auto grid=new QGridLayout(card);
    grid->setContentsMargins(16,12,16,16);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(0,1);
    grid->setColumnStretch(1,1);
    auto field=[&](int row,int column,const QString &label,QWidget *control) {
        grid->addWidget(caption(label,"filterLabel"),row,column);
        control->setAccessibleName(label);
        grid->addWidget(control,row+1,column);
    };
    auto kind=options("filterKind",{"All types","Files","Directories"});
    const int categoryIndex=kind->count();
    if (current.category.active())
        kind->addItem(typeName(current.category.type)+(current.category.history?" · Snapshots":" · Live"));
    field(0,0,"Item type",kind);
    auto extensions=new QLineEdit;
    extensions->setObjectName("extensions");
    extensions->setClearButtonEnabled(true);
    extensions->setMaxLength(256);
    extensions->setPlaceholderText("mkv, mp4, tar.gz");
    extensions->setToolTip("Files matching any listed extension. Separate entries with a comma or space.");
    field(0,1,"File extensions",extensions);
    Limit lower(grid,0,"lowerSize","Larger than");
    Limit upper(grid,1,"upperSize","Up to and including");
    auto hidden=options("hiddenItems",{"Include hidden","Exclude hidden","Hidden only"});
    hidden->setToolTip("A dot at the start of a name hides that item and everything under it within the scan.");
    field(4,0,"Hidden items",hidden);
    auto source=options("itemSource",{"Live and snapshots","Live only","Snapshots only"});
    field(4,1,"Source",source);
    auto modified=options("modified",{"Any time","Last 30 days","On or after","On or before","Between dates"});
    grid->addWidget(caption("Modified","filterLabel"),6,0,1,2);
    auto dates=new QHBoxLayout;
    dates->setSpacing(8);
    modified->setAccessibleName("Modified");
    dates->addWidget(modified);
    auto from=calendar("modifiedFrom","First date, inclusive");
    auto to=calendar("modifiedTo","Last date, inclusive");
    auto through=caption("to","subtle");
    through->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
    dates->addWidget(from);
    dates->addWidget(through);
    dates->addWidget(to);
    auto dateNote=caption({},"subtle");
    dateNote->setWordWrap(true);
    dateNote->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    dates->addWidget(dateNote,1);
    grid->addLayout(dates,7,0,1,2);
    layout->addWidget(card);
    auto note=caption({},"filterNote");
    note->setWordWrap(true);
    layout->addWidget(note);
    auto footer=new QHBoxLayout;
    auto reset=action("resetFilters","Reset");
    auto cancel=action("cancelFilters","Cancel");
    auto apply=action("applyFilters","Apply filters");
    apply->setDefault(true);
    footer->addWidget(reset);
    footer->addStretch();
    footer->addWidget(cancel);
    footer->addWidget(apply);
    layout->addLayout(footer);

    const bool haveDates=report.datedEntries>0;
    recent->setEnabled(haveDates);
    modified->setEnabled(haveDates);
    const bool snapshots=report.includeSnapshots;
    QString dateHint="Dates use local time and include both endpoints.";
    if (!haveDates) dateHint=report.legacyDates?"Update the admin helper and rescan to filter by date."
                                                :"No modification dates in this index.";
    else if (report.datedEntries<report.order.size()) dateHint="Date filters exclude items without a recorded date.";
    dateNote->setText(dateHint);
    auto read=[&] {
        const bool category=kind->currentIndex()==categoryIndex;
        ItemFilter result(category?int(ItemModel::Files):kind->currentIndex(),category?current.category:FileSelection{});
        auto &f=result.advanced;
        f.lower=lower.get();
        f.upper=upper.get();
        if (measure->isEnabled() && measure->currentIndex()==1) f.sizeMetric=SizeMetric::Apparent;
        if (result.kind!=ItemModel::Directories) f.extensions=extensions->text().trimmed();
        f.hidden=AdvancedFilters::Visibility(hidden->currentIndex());
        if (snapshots && !category) f.source=AdvancedFilters::Source(source->currentIndex());
        if (haveDates) f.modified=AdvancedFilters::Modified(modified->currentIndex());
        f.from=from->date();
        f.to=to->date();
        return result;
    };
    auto refresh=[&] {
        const auto f=read().advanced;
        if (report.legacySizes) sizeHint->setText("Update the admin helper and rescan to use apparent size.");
        else if (f.sizeMetric==SizeMetric::Apparent)
            sizeHint->setText(report.missingSizes?"File lengths. Limits exclude unknown lengths.":
                                                  "Use file lengths for limits and shortcuts.");
        else sizeHint->setText("Use disk blocks for limits and shortcuts.");
        extensions->setEnabled(kind->currentIndex()!=ItemModel::Directories);
        from->setVisible(f.modified==AdvancedFilters::Since || f.modified==AdvancedFilters::Between);
        to->setVisible(f.modified==AdvancedFilters::Through || f.modified==AdvancedFilters::Between);
        through->setVisible(f.modified==AdvancedFilters::Between);
        dateNote->setVisible(f.modified==AdvancedFilters::Any || f.modified==AdvancedFilters::Recent);
        if (haveDates && report.datedEntries==report.order.size())
            dateNote->setText(f.modified==AdvancedFilters::Recent?"From 30 days ago through now.":dateHint);
        const auto error=f.error();
        apply->setEnabled(error.isEmpty());
        QString message="Hidden items include the contents of hidden folders.";
        if (!snapshots) message="To search snapshots, turn on Include snapshots and rescan.";
        if (kind->currentIndex()==categoryIndex) message="The selected file category sets the source. Choose Files to change it.";
        if (f.modified>=AdvancedFilters::Since) message=dateHint;
        note->setText(error.isEmpty()?message:error);
        note->setStyleSheet(error.isEmpty()?QString():QString("color:%1").arg(colors.warning.name()));
    };
    auto syncSource=[&] {
        const bool category=kind->currentIndex()==categoryIndex;
        const bool wasLocked=!source->isEnabled();
        source->setEnabled(snapshots && !category);
        if (category || !snapshots || wasLocked)
            source->setCurrentIndex(category?(current.category.history?AdvancedFilters::Snapshots:AdvancedFilters::Live):
                                    snapshots?AdvancedFilters::Both:AdvancedFilters::Live);
        refresh();
    };
    auto load=[&](const ItemFilter &selection) {
        const auto &f=selection.advanced;
        measure->setCurrentIndex(report.canCompare() && f.sizeMetric==SizeMetric::Apparent?1:0);
        kind->setCurrentIndex(selection.category.active()?categoryIndex:selection.kind);
        extensions->setText(f.extensions);
        lower.set(f.lower);
        upper.set(f.upper);
        hidden->setCurrentIndex(f.hidden);
        syncSource();
        if (source->isEnabled()) source->setCurrentIndex(f.source);
        modified->setCurrentIndex(haveDates?f.modified:AdvancedFilters::Any);
        const QDate today=QDate::currentDate();
        from->setDate(f.from.isValid()?f.from:today.addDays(-30));
        to->setDate(f.to.isValid()?f.to:today);
        refresh();
    };
    load(current);
    QObject::connect(kind,&QComboBox::currentIndexChanged,&dialog,syncSource);
    for (auto input:{extensions,lower.value,upper.value})
        QObject::connect(input,&QLineEdit::textChanged,&dialog,refresh);
    for (auto combo:{lower.unit,upper.unit,modified,source,hidden,measure})
        QObject::connect(combo,&QComboBox::currentIndexChanged,&dialog,refresh);
    for (auto date:{from,to}) QObject::connect(date,&QDateEdit::dateChanged,&dialog,refresh);
    auto sizeShortcut=[&](const QString &size) {
        if (kind->currentIndex()!=categoryIndex) kind->setCurrentIndex(ItemModel::Files);
        lower.set({size,3});
        upper.set({});
    };
    QObject::connect(large,&QPushButton::clicked,&dialog,[&]{sizeShortcut("1");});
    QObject::connect(huge,&QPushButton::clicked,&dialog,[&]{sizeShortcut("10");});
    QObject::connect(recent,&QPushButton::clicked,&dialog,[&]{modified->setCurrentIndex(AdvancedFilters::Recent);});
    QObject::connect(reset,&QPushButton::clicked,&dialog,[&]{load(ItemModel::All);});
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(apply,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.resize(qMin(650,parent->width()-36),dialog.sizeHint().height());
    if (dialog.exec()!=QDialog::Accepted) return {};
    return read();
}
}
