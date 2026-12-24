#include "change_view.hpp"
#include "change_summary.hpp"
#include "theme.hpp"
#include "axi.hpp"
#include <QComboBox>
#include <QDateTime>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTreeView>
#include <QVBoxLayout>
#include <cmath>

namespace lens {
namespace {
enum Column {Name,Location,Previous,Current,Movement,Change,Status,Columns};
const char *columns[]={"Name","Folder","Previous","Current","Trend","Change","Status"};
const char *directions[]={"Changes","Growth","Reduction","Unchanged","New","Gone"};

QString delta(Comparison::Values v,SizeFormat format) {
    return (v.now==v.before?QString():v.now>v.before?QString("+"):QString("−"))+amount(v.magnitude(),format);
}

QColor colour(Comparison::Values v) {
    return v.now==v.before?colors.secondary:v.now>v.before?colors.folder:theme::developer()?colors.secondary:colors.good;
}

const char *status(Comparison::Row row,Comparison::Values v) {
    if (row.before==none) return "New path";
    if (row.now==none) return "Gone";
    if (v.now==v.before) return "Unchanged";
    return v.now>v.before?"Grew":"Shrank";
}

QLabel *label(const char *id,const QString &text={}) {
    auto field=new QLabel(text);
    field->setObjectName(id);
    field->setTextFormat(Qt::PlainText);
    return field;
}

// The snapshot controls and the current font both affect the space left
// for the time range. Keep it together and move it below the title if needed.
class ComparisonHeading final: public QWidget {
    QLabel *caption=label("heading","What changed?");
    QLabel *period;
    QBoxLayout *row=new QHBoxLayout(this);
    bool event(QEvent *event) override {
        if (event->type()==QEvent::Resize || event->type()==QEvent::LayoutRequest) {
            const bool stack=caption->sizeHint().width()+10+period->sizeHint().width()>width();
            const auto direction=stack?QBoxLayout::TopToBottom:QBoxLayout::LeftToRight;
            if (row->direction()!=direction) {
                row->setDirection(direction);
                row->setSpacing(stack?0:10);
            }
        }
        return QWidget::event(event);
    }
public:
    explicit ComparisonHeading(QLabel *time):period(time) {
        row->setContentsMargins(0,0,0,0);
        row->setSpacing(10);
        row->addWidget(caption);
        row->addWidget(period,1);
    }
};

QTabBar *buttons(const char *id,const char *description,QStringList captions) {
    auto bar=new QTabBar;
    bar->setObjectName(id);
    bar->setProperty("changes",true);
    bar->setAccessibleName(description);
    bar->setDrawBase(false);
    bar->setExpanding(false);
    bar->setUsesScrollButtons(false);
    bar->setElideMode(Qt::ElideNone);
    bar->setCursor(Qt::PointingHandCursor);
    for (const auto &caption:captions) bar->addTab(caption);
    return bar;
}

// Keep the sign and status as text alongside the relative scale. Bars
// diverge from a common zero so growth and reduction stay distinguishable.
class Trend final: public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p,const QStyleOptionViewItem &option,const QModelIndex &index) const override {
        QStyledItemDelegate::paint(p,option,index);
        const auto area=option.rect.adjusted(7,0,-7,0);
        const auto centre=area.center();
        const double ratio=index.data(Qt::UserRole+1).toDouble();
        const auto half=area.width()/2;
        const int length=std::clamp(qRound(std::abs(ratio)*half),2,std::max(half,2));
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(theme::track());
        p->drawRoundedRect(QRect(area.x(),centre.y()-3,area.width(),6),theme::developer()?0:3,theme::developer()?0:3);
        if (ratio!=0) {
            p->setBrush(ratio>0?colors.end:theme::developer()?axi::comparison():colors.good);
            p->drawRoundedRect(QRect(centre.x()-(ratio<0?length:0),centre.y()-3,length,6),theme::radius(2),theme::radius(2));
        }
        p->setPen(colors.secondary);
        p->drawLine(centre.x(),centre.y()-6,centre.x(),centre.y()+6);
        p->restore();
    }
};
}

class ChangeView::Model final: public QAbstractTableModel {
    RowOrder positions;
    ColumnOrder current{Movement,false};
    bool pending=false;
    static bool text(int column) {return column==Name || column==Location || column==Status;}

    RowOrder sorted(ColumnOrder order,std::stop_token stop) const {
        // Group indexes already contain the descending absolute changes.
        // A second ordering is private to the visible tab and filter.
        if (order==ColumnOrder{Movement,false}) return {};
        const Id count=group->count(choice.filter);
        auto source=[&](Id pos){return group->at(choice.filter,pos);};
        if (order.column==Location)
            return orderLabels(count,order,stop,[&](Id i){return comparison->parentKey(*report,source(i));},
                [&](Id i){
                    auto value=comparison->path(*report,source(i));
                    value.resize(value.rfind('/')+1);
                    return value;
                });
        return RowOrder::build(count,stop,[&](Id a,Id b) {
            const auto left=source(a),right=source(b);
            if (order.column==Name)
                return order.compare(compareNames(comparison->name(*report,left),comparison->name(*report,right)),0);
            const auto x=comparison->values(*report,left,choice.metric);
            const auto y=comparison->values(*report,right,choice.metric);
            switch (order.column) {
            case Previous:return order.size(left.before==none?unknownSize:x.before,right.before==none?unknownSize:y.before);
            case Current:return order.size(left.now==none?unknownSize:x.now,right.now==none?unknownSize:y.now);
            case Movement:return order.compare(x.magnitude(),y.magnitude());
            case Change: {
                // Preserve the full unsigned range of a sparse file's length.
                const bool loss=x.now<x.before,otherLoss=y.now<y.before;
                if (loss!=otherLoss) return order.compare(otherLoss,loss);
                return loss?order.compare(y.magnitude(),x.magnitude()):order.compare(x.magnitude(),y.magnitude());
            }
            default:return order.compare(std::string_view(status(left,x)),std::string_view(status(right,y)));
            }
        });
    }

    void reorder(ColumnOrder order) {
        choice.order=order;
        pending=rowCount()>=int(SortTask::threshold) && order!=ColumnOrder{Movement,false};
        if (pending) emit headerDataChanged(Qt::Horizontal,0,Columns-1);
        sorting.start(pending,[this,order](std::stop_token stop){return sorted(order,stop);},
            [this,order](std::optional<RowOrder> result){
                pending=false;
                if (result) {
                    emit layoutAboutToBeChanged({},VerticalSortHint);
                    const auto old=persistentIndexList();
                    QModelIndexList next;
                    next.reserve(old.size());
                    for (auto &idx:old) next.append(index(result->view(positions.source(idx.row())),idx.column()));
                    positions=std::move(*result);
                    current=order;
                    changePersistentIndexList(old,next);
                    emit layoutChanged({},VerticalSortHint);
                } else choice.order=current;
                emit headerDataChanged(Qt::Horizontal,0,Columns-1);
            });
    }
public:
    SortTask sorting;
    const Report *report=nullptr;
    const Comparison *comparison=nullptr;
    const Comparison::Group *group=nullptr;
    ChangeSelection choice;
    SizeFormat format;
    const QIcon folders=icon(Symbol::Folder,&Palette::folder),files=icon(Symbol::File,&Palette::link);

    using QAbstractTableModel::QAbstractTableModel;
    void reset(const Report *r,const Comparison *c,const Comparison::Group *g,ChangeSelection restore) {
        sorting.cancel();
        beginResetModel();
        current={Movement,false};
        pending=false;
        positions={};
        report=r;
        comparison=c;
        group=g;
        choice=restore;
        endResetModel();
        if (g && restore.order.active() && restore.order!=current) reorder(restore.order);
    }
    void sort(int col,Qt::SortOrder order) override {
        if (group && col>=0 && col<Columns) reorder({col,order==Qt::AscendingOrder});
    }
    void click(int col) {
        if (group) reorder((pending?choice.order:current).click(col,text(col)));
    }
    int rowCount(const QModelIndex &parent={}) const override {
        return parent.isValid() || !group?0:int(group->count(choice.filter));
    }
    int columnCount(const QModelIndex &parent={}) const override {return parent.isValid()?0:Columns;}
    QVariant headerData(int col,Qt::Orientation orientation,int role) const override {
        if (orientation!=Qt::Horizontal || col<0 || col>=Columns) return {};
        if (role==Qt::TextAlignmentRole) return int(Qt::AlignVCenter |
            (col==Movement?Qt::AlignHCenter:col>=Previous && col<=Change?Qt::AlignRight:Qt::AlignLeft));
        QString help;
        if (col==Movement) help="Sort by bar length, regardless of direction. Left shows a decrease, right an increase.";
        if (col==Change) help="Sort by signed bytes, from gains to losses or the reverse.";
        if (col==Previous || col==Current) help="Missing paths stay below measured sizes in both directions.";
        const auto order=pending?choice.order:current;
        if (role==Qt::ForegroundRole && col==order.column) return colors.link;
        return sortHeading(role,columns[col],col==order.column,order.ascending,pending,help,text(col));
    }
    Comparison::Row pair(int pos) const {return group->at(choice.filter,positions.source(pos));}
    QVariant data(const QModelIndex &index,int role) const override {
        if (!index.isValid() || index.row()>=rowCount()) return {};
        const int col=index.column();
        const auto row=pair(index.row());
        if (role==Qt::UserRole) return row.now;
        if (role==Qt::DecorationRole && col==Name) return choice.files?files:folders;
        if (role==Qt::TextAlignmentRole && col>=Previous && col<=Change)
            return int(Qt::AlignRight|Qt::AlignVCenter);
        const auto v=comparison->values(*report,row,choice.metric);
        if (role==Qt::UserRole+1 && col==Movement) {
            const auto largest=group->at(choice.filter,0);
            const auto max=comparison->values(*report,largest,choice.metric).magnitude();
            return max?(v.now>v.before?1.:-1.)*double(v.magnitude())/double(max):0.;
        }
        if (role==Qt::ForegroundRole) {
            if (col==Change || col==Status) return colour(v);
            if (col==Location || col==Previous) return colors.secondary;
        }
        if (role==Qt::ToolTipRole) {
            auto path=display(comparison->path(*report,row)).toHtmlEscaped();
            const auto earlier=row.before==none?"Absent":number(v.before)+" bytes";
            const auto now=row.now==none?"Absent":number(v.now)+" bytes";
            return "<qt>"+path+"<br>"+earlier+" → "+now+
                   (row.now==none?"<br>The path may have moved or been renamed.":"")+"</qt>";
        }
        if (role!=Qt::DisplayRole && role!=Qt::AccessibleTextRole) return {};
        switch (col) {
        case Name:return display(comparison->name(*report,row));
        case Location:return display(comparison->path(*report,row)).section('/',0,-2)+"/";
        case Previous:return row.before==none?QString("—"):amount(v.before,format);
        case Current:return row.now==none?QString("—"):amount(v.now,format);
        case Movement:if (role==Qt::AccessibleTextRole) return status(row,v);break;
        case Change:return delta(v,format);
        case Status:return status(row,v);
        }
        return {};
    }
};

ChangeView::ChangeView() {
    setObjectName("changes");
    auto frame=new QVBoxLayout(this);
    frame->setContentsMargins(0,0,0,0);
    pages=new QStackedWidget;
    frame->addWidget(pages);
    auto start=new QFrame;
    start->setObjectName("card");
    auto message=new QVBoxLayout(start);
    message->setContentsMargins(18,14,18,14);
    message->setSpacing(10);
    message->addStretch();
    auto mark=picture(icon(Symbol::Changes,&Palette::link),42);
    mark->setObjectName("changeIcon");
    message->addWidget(mark,0,Qt::AlignHCenter);
    title=label("changeTitle");
    message->addWidget(title,0,Qt::AlignHCenter);
    explanation=label("changeExplanation");
    explanation->setWordWrap(true);
    explanation->setAlignment(Qt::AlignCenter);
    explanation->setFixedWidth(560);
    message->addWidget(explanation,0,Qt::AlignHCenter);
    rescan=new QPushButton("Rescan && compare");
    rescan->setObjectName("compareAgain");
    rescan->setCursor(Qt::PointingHandCursor);
    rescan->setIcon(icon(Symbol::Scan,&Palette::page));
    message->addWidget(rescan,0,Qt::AlignHCenter);
    message->addWidget(label("subtle","Scan comparisons stay in memory for this session."),0,Qt::AlignHCenter);
    message->addStretch();
    pages->addWidget(start);
    connect(rescan,&QPushButton::clicked,this,[this]{if (compareAgain) compareAgain();});

    auto results=new QWidget;
    pages->addWidget(results);
    auto layout=new QVBoxLayout(results);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(8);
    auto heading=new QHBoxLayout;
    heading->setSpacing(10);
    period=label("changeTime");
    period->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    heading->addWidget(new ComparisonHeading(period),1);
    scope=buttons("changeScope","Scan scope",{"Live","Snapshots"});
    kind=buttons("changeKind","Comparison view",{"Folders","Files","Summary"});
    metric=new QComboBox;
    metric->setObjectName("changeMetric");
    metric->setAccessibleName("Measure changes by");
    metric->addItems({"Allocated","Apparent"});
    heading->addWidget(scope);
    heading->addWidget(kind);
    heading->addWidget(metric);
    layout->addLayout(heading);
    auto filters=new QHBoxLayout;
    filter=buttons("changeFilter","Change direction",{});
    for (auto direction:directions) filter->addTab(direction);
    filters->addWidget(filter);
    filters->addStretch();
    net=label("changeTotal");
    filters->addWidget(net);
    layout->addLayout(filters);
    coverage=label("changeCoverage");
    coverage->setWordWrap(true);
    layout->addWidget(coverage);
    summary=new ChangeSummary;
    layout->addWidget(summary,1);
    summary->hide();
    summary->showFolder=[this](Id id){if (showInTree) showInTree(id);};
    summary->showFiles=[this](Comparison::Filter direction) {
        QSignalBlocker block(filter);
        filter->setCurrentIndex(direction);
        kind->setCurrentIndex(1);
        table->setFocus();
    };

    table=new QTreeView;
    table->setObjectName("changeTable");
    table->setAccessibleName("Scan comparison");
    table->setRootIsDecorated(false);
    table->setItemsExpandable(false);
    table->setUniformRowHeights(true);
    table->setAlternatingRowColors(true);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setTextElideMode(Qt::ElideMiddle);
    table->setIconSize({18,18});
    model=new Model(table);
    table->setModel(model);
    table->setItemDelegateForColumn(Movement,new Trend(table));
    table->header()->setStretchLastSection(false);
    table->header()->setSectionsClickable(true);
    table->header()->setSortIndicatorShown(false);
    connect(table->header(),&QHeaderView::sectionClicked,model,&Model::click);
    connect(model,&QAbstractItemModel::layoutChanged,this,[this]{
        // A user-selected path follows its new position. The initial
        // automatic highlight should instead show the new first row.
        if (followSelection && table->currentIndex().isValid()) table->scrollTo(table->currentIndex());
        else {
            table->setCurrentIndex(model->index(0,0));
            table->scrollToTop();
            followSelection=false;
        }
        details();
    });
    table->header()->setSectionsMovable(false);
    table->header()->setSectionResizeMode(QHeaderView::Fixed);
    table->header()->setSectionResizeMode(Name,QHeaderView::Stretch);
    layout->addWidget(table,1);
    empty=label("changeEmpty");
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    layout->addWidget(empty,1);
    auto foot=new QHBoxLayout;
    path=label("changePath");
    path->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    foot->addWidget(path,1);
    reveal=new QPushButton(icon(Symbol::Layers,&Palette::drive),"Show in tree");
    reveal->setObjectName("changeTree");
    reveal->setCursor(Qt::PointingHandCursor);
    foot->addWidget(reveal);
    layout->addLayout(foot);
    tip=label("changeHint");
    layout->addWidget(tip);
    for (auto b:{filter,scope,kind}) connect(b,&QTabBar::currentChanged,this,[this]{populate();});
    connect(metric,&QComboBox::currentIndexChanged,this,[this]{populate();});
    connect(table,&QTreeView::pressed,this,[this]{followSelection=true;});
    connect(table->selectionModel(),&QItemSelectionModel::currentChanged,this,[this]{
        followSelection=true;
        details();
    });
    connect(reveal,&QPushButton::clicked,this,[this]{
        const auto index=table->currentIndex();
        if (!index.isValid()) return;
        const Id id=model->pair(index.row()).now;
        if (id!=none && showInTree) showInTree(id);
    });
    connect(table,&QTreeView::activated,this,[this]{reveal->click();});
}

ChangeView::~ChangeView() {
    model->sorting.cancel();
}

ChangeSelection ChangeView::selection() const {
    return {comparison && comparison->state==Comparison::Ready,scope->currentIndex()==1,kind->currentIndex()==1,
            metric->currentIndex()?SizeMetric::Apparent:SizeMetric::Allocated,
            Comparison::Filter(filter->currentIndex()),kind->currentIndex()==2,model->choice.order};
}

const Comparison::Group &ChangeView::selectedGroup() {
    auto choice=selection();
    const auto &full=comparison->group(choice.history,choice.files,choice.metric);
    if (!driveScope) return full;
    if (filtered.source!=&full) filtered=comparison->select(*report,full,*driveScope);
    return filtered;
}

void ChangeView::setFormat(SizeFormat sizes) {
    if (model->format==sizes) return;
    model->format=sizes;
    if (comparison && comparison->state==Comparison::Ready) populate(true);
}

void ChangeView::setReport(const Report *r,const Comparison *c,ChangeSelection restore,DriveFilter drives) {
    model->reset(nullptr,nullptr,nullptr,{});
    summary->clear();
    filtered={};
    driveScope=std::move(drives);
    report=r;
    comparison=c;
    for (auto field:{title,explanation,period,net,coverage,path,empty,tip}) {
        field->clear();
        field->setToolTip({});
        field->setAccessibleName({});
    }
    pages->setCurrentIndex(0);
    QSignalBlocker a(scope),b(kind),d(metric),e(filter);
    scope->setCurrentIndex(0);
    kind->setCurrentIndex(0);
    filter->setCurrentIndex(0);
    metric->setCurrentIndex(0);
    for (int i=0;i<filter->count();++i) {
        filter->setTabText(i,directions[i]);
        filter->setTabToolTip(i,{});
    }
    reveal->setEnabled(false);
    reveal->setToolTip({});
    if (!c || !r) {
        title->setText("Compare two scans");
        explanation->setText("Start a scan, then scan the same target again to see what changed.");
        explanation->setFixedHeight(explanation->heightForWidth(explanation->width()));
        rescan->setText("Start scan");
        return;
    }
    if (c->state!=Comparison::Ready) {
        title->setText("Ready to compare");
        QString reason;
        switch (c->state) {
        case Comparison::TooLarge:
            title->setText("Comparison needs a smaller target");
            reason="These scans exceed the comparison memory budget. Choose a folder or a single mount and scan it twice.";
            break;
        case Comparison::TargetChanged:reason="The scan target changed.";break;
        case Comparison::MountsChanged:reason="The mounted drives changed.";break;
        case Comparison::OptionsChanged:reason="The external drive or snapshot options changed.";break;
        case Comparison::ModeChanged:reason="Standard and administrator results are kept separate.";break;
        case Comparison::Incomplete:reason="Two complete scans with indexed entries are needed.";break;
        case Comparison::Unavailable:reason="Some paths couldn’t be matched reliably.";break;
        default:break;
        }
        if (c->state!=Comparison::TooLarge) {
            if (!reason.isEmpty()) reason+=" ";
            reason+="Scan the same target again with the same options to see which folders and files grew or shrank.";
        }
        explanation->setText(reason);
        explanation->setFixedHeight(explanation->heightForWidth(explanation->width()));
        rescan->setText(r->stopped || r->items.empty()?"Scan again":"Rescan && compare");
        return;
    }
    scope->setVisible(c->snapshots);
    metric->setEnabled(c->apparent);
    metric->setToolTip(c->apparent?"Allocated blocks or apparent file lengths":"Both scans need a helper that reports file lengths.");
    if (!restore.chosen) {
        const auto changed=[&](bool history,bool files){
            const auto &g=c->group(history,files,SizeMetric::Allocated);
            if (!driveScope) return g.changed!=0;
            return std::any_of(g.rows.begin(),g.rows.begin()+g.changed,
                               [&](auto row){return c->includes(*r,row,*driveScope);});
        };
        restore.history=c->snapshots && !changed(false,false) && !changed(false,true) &&
                        (changed(true,false) || changed(true,true));
        restore.files=!changed(restore.history,false) && changed(restore.history,true);
    }
    scope->setCurrentIndex(c->snapshots && restore.history?1:0);
    kind->setCurrentIndex(restore.summary?2:restore.files?1:0);
    metric->setCurrentIndex(c->apparent && restore.metric==SizeMetric::Apparent?1:0);
    filter->setCurrentIndex(int(restore.filter));
    model->choice.order=restore.order;
    pages->setCurrentIndex(1);
    populate();
}

void ChangeView::populate(bool keepRows) {
    if (!comparison || comparison->state!=Comparison::Ready) return;
    // selectedGroup may replace the filtered rows the old worker is reading.
    if (!keepRows) model->sorting.cancel();
    const auto choice=selection();
    filter->setVisible(!choice.summary);
    net->setVisible(!choice.summary);
    summary->setVisible(choice.summary);
    // The summary needs only per-mount totals and the first five visible
    // growing folders. Skip materializing a filtered comparison table.
    const auto group=choice.summary?nullptr:&selectedGroup();
    if (keepRows) table->viewport()->update();
    else model->reset(report,comparison,group,choice);
    const auto totals=comparison->totals(choice.history,choice.metric,driveScope);
    if (totals) {
        net->setText(QString("%1 total   ").arg(choice.history?"Snapshot":"Live")+delta(*totals,model->format));
        theme::tone(net,totals->now==totals->before?"":totals->now>totals->before?"folder":"good");
        net->setToolTip(number(totals->before)+" bytes → "+number(totals->now)+
                        (driveScope?" bytes across visible mounts in both scans.":" bytes across the whole scope."));
    } else {
        theme::tone(net,{});
        net->setText("Total unavailable");
        net->setToolTip("A complete total couldn’t be measured for both scans.");
    }
    QStringList limits;
    const auto selected=comparison->coverage(driveScope);
    if (selected.partial) limits<<"partial coverage";
    if (selected.condensed) limits<<"condensed list";
    if (comparison->uncertainSnapshots) limits<<"uncertain snapshot boundaries";
    auto missing=[&](const Comparison::Group &g) {
        if (!driveScope) return g.missingLengths;
        for (Id i=0;i<g.missingByMount.size();++i)
            if (g.missingByMount[i] && driveScope->includes(i)) return true;
        return false;
    };
    if (group?group->missingLengths:missing(comparison->group(choice.history,true,choice.metric)) ||
                                  missing(comparison->group(choice.history,false,choice.metric))) limits<<"missing lengths";
    coverage->setVisible(!limits.isEmpty());
    coverage->setText(limits.isEmpty()?QString():"Limited comparison  ·  "+limits.join(", ")+". Uncertain rows are omitted.");
    coverage->setToolTip("Skipped entries and unindexed children can hide changes. Complete folder subtotals can include condensed rows.");
    if (choice.summary) {
        table->hide();
        empty->hide();
        reveal->hide();
        path->hide();
        tip->setText("Select a folder to open it in Drive tree. Folder sizes can overlap. Moves can appear in both New and Gone.");
        summary->populate(*report,*comparison,driveScope,choice,model->format);
        return fit();
    }
    tip->setText(choice.files?"A move or rename can appear as two changes. Hard links count once.":
                              "Folder totals can overlap. Moves and renames can appear as separate changes.");
    const bool hasRows=model->rowCount()>0;
    table->setVisible(hasRows);
    empty->setVisible(!hasRows);
    reveal->setVisible(hasRows);
    path->setVisible(hasRows);
    if (hasRows && !keepRows) {
        table->setCurrentIndex(model->index(0,0));
        table->scrollToTop();
        followSelection=false;
    } else if (!hasRows) {
        const QString what=choice.files?"files":"folders";
        const QString scopeName=choice.history?"snapshot":"live";
        const QString text=choice.filter==Comparison::Changes?"No changes found in comparable %1 %2.":
                           choice.filter==Comparison::Unchanged?"No unchanged %1 %2 to show.":
                           choice.filter==Comparison::Added?"No new %1 %2 in comparable paths.":
                           choice.filter==Comparison::Gone?"No %1 %2 missing from comparable paths.":
                           choice.filter==Comparison::Growth?"No growth found in comparable %1 %2.":
                           "No reduction found in comparable %1 %2.";
        empty->setText(text.arg(scopeName,what));
    }
    fit();
}

void ChangeView::fit() {
    if (!comparison || comparison->state!=Comparison::Ready) return;
    auto before=QDateTime::fromMSecsSinceEpoch(comparison->previousTime).toLocalTime();
    auto now=QDateTime::fromMSecsSinceEpoch(comparison->currentTime).toLocalTime();
    const auto date=before.date()!=now.date()?"MM-dd HH:mm":
                    before.toSecsSinceEpoch()==now.toSecsSinceEpoch()?"HH:mm:ss.zzz":"HH:mm:ss";
    period->setText(before.toString(date)+"  →  "+now.toString(date));
    period->setToolTip(before.toString(Qt::ISODateWithMs)+" → "+now.toString(Qt::ISODateWithMs));
    if (selection().summary) return;
    auto &g=selectedGroup();
    for (int i=0;i<filter->count();++i) {
        auto count=number(g.count(Comparison::Filter(i)));
        auto text=directions[i]+QString("  ")+count;
        filter->setTabText(i,count.size()>6 || width()<960?directions[i]:text);
        filter->setTabToolTip(i,text);
    }
    if (filter->sizeHint().width()+net->sizeHint().width()+24>width())
        for (int i=0;i<filter->count();++i) filter->setTabText(i,directions[i]);
    // The first comparison can add counts while this page is hidden.
    // Invalidate the width cached for the shorter, unnumbered labels.
    filter->updateGeometry();
    // Keep Folder reachable at minimum width alongside the signed values.
    const bool narrow=width()<970;
    table->setColumnWidth(Location,narrow?width()/7:width()/5);
    table->setColumnWidth(Previous,narrow?99:120);
    table->setColumnWidth(Current,narrow?99:120);
    table->setColumnWidth(Movement,narrow?78:std::min(width()/8,160));
    table->setColumnWidth(Change,narrow?108:130);
    table->setColumnWidth(Status,narrow?102:112);
    details();
}

void ChangeView::details() {
    const auto current=table->currentIndex();
    const auto row=current.isValid() && current.row()<model->rowCount()?model->pair(current.row()):Comparison::Row{};
    const auto name=row.before!=none || row.now!=none?display(comparison->path(*report,row)):QString();
    path->setText(path->fontMetrics().elidedText(name,Qt::ElideMiddle,path->width()));
    path->setToolTip(name.toHtmlEscaped());
    path->setAccessibleName(name);
    reveal->setEnabled(row.now!=none);
    reveal->setToolTip(row.now==none?"This path is absent from the current scan.":"Show this entry in the current drive tree.");
}

void ChangeView::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    fit();
}
}
