#pragma once
#include "drive_scope.hpp"
#include "filters.hpp"
#include "preference.hpp"
#include "sorting.hpp"
#include "theme.hpp"
#include <QAbstractButton>
#include <QAbstractItemModel>
#include <span>
#include <QColor>
#include <QIcon>
#include <QWidget>
#include <functional>
#include <optional>
#include <unordered_map>

class QLabel;
class QItemSelection;

namespace lens {
enum class Symbol { Folder, File, Disk, Warning, Shield, Admin, Scan, Stop, Search, Filter, Chevron, Info, Layers, Settings, Gauge, Home, Back, Power, Display, Map, Types, Changes, Themes };
QIcon icon(Symbol mark,Tint color);
QIcon navigationIcon(Symbol mark,Tint color);
void paintSymbol(QPainter &p,Symbol mark,QColor color,int x,int y,int size);
QLabel *picture(QIcon image,int size);
Tint driveTint(const Volume &mount);
QIcon logo();
QString display(const std::string &raw);
QString driveName(const Volume &mount);
QString driveMount(const Volume &mount);
QString mountInfo(const Volume &mount);
QString formatName(const Volume &mount);
QColor driveColor(const Volume &mount);
QString amount(uint64_t bytes,SizeFormat format={});
QString entryType(const Entry &entry);
QString entrySizeNote(const Entry &entry);
QString number(uint64_t value);
QString elapsedText(qint64 milliseconds);
QString durationText(uint64_t ns);

class Summary : public QWidget {
    bool targeted=false;
    ScanSummary values;
    QString notes[4];
    bool ready=false;
public:
    SizeFormat format;
    Summary(QWidget *p=nullptr);
    void set(const ScanSummary &value);
    void setTargeted(bool value);
    void clear() { ready=false; values={}; setAccessibleName({}); update(); }
    void paintEvent(QPaintEvent *) override;
};

class Rank : public QAbstractButton {
    bool folder;
    int rank;
    QString title,location,bytes,drive;
    int inside=0;
    Tint driveTintRole=&Palette::drive;
    double ratio=0;
    bool partial=false;
public:
    Id id=none;
    Rank(bool folder,int rank);
    void fill(const Report *report,Id row,uint64_t peak,int ancestor=0,SizeFormat format={},
              std::optional<uint64_t> directBytes={},SizeMetric metric=SizeMetric::Allocated);
    void paintEvent(QPaintEvent *) override;
};

// The size indexes belong to the shared report. Other orders are private
// to the view and only rearrange siblings within each visible parent.
class SizeModel : public QAbstractItemModel {
    const int allocatedColumn;
    const bool tree;
    ColumnOrder current,requested;
    bool pending=false;
    using Groups=std::unordered_map<Id,RowOrder>;
    mutable Groups ordered;
    RowOrder orderGroup(Id parent,ColumnOrder order,std::stop_token stop) const;
    void install(ColumnOrder order,Groups groups);
    virtual RowOrder orderMounts(ColumnOrder) const {return {};}
    virtual bool flat() const {return false;}
    virtual std::span<const Id> rows(Id parent) const;
protected:
    SortTask sorting;
    const Report *report=nullptr;
    SizeMetric metric=SizeMetric::Allocated;
    bool ascending=false;
    SizeModel(QObject *parent,int column,bool tree=false):QAbstractItemModel(parent),allocatedColumn(column),tree(tree){}
    void setSizeOrder(const Report *r,SizeMetric by,bool reverse);
    QVariant sizeHeader(int column,int role) const;
    QVariant heading(int column,int role,const QString &title,const QString &help={}) const;
    Id mapRow(Id parent,std::span<const Id> siblings,Id pos,bool inverse=false) const;
    Id mapMount(Id pos,bool inverse=false) const;
public:
    virtual QModelIndex forNode(Id id,int column=0) const=0;
    bool isAscending() const {return pending?requested.ascending:ascending;}
    bool isSorting() const {return pending;}
    SizeMetric sortMetric() const {return metric;}
    int sizeColumn(SizeMetric by) const {return allocatedColumn+(by==SizeMetric::Apparent);}
    int sortColumn() const {return pending?requested.column:current.column;}
    int chosenColumn() const {return requested.column;}
    void sort(int column,Qt::SortOrder order) override;
    void sortBy(int column);
};

class TreeModel : public SizeModel {
    DriveFilter driveScope;
    RowOrder orderMounts(ColumnOrder order) const override;
public:
    SizeFormat format;
    enum Column { Name, Drive, Type, Share, Size, Apparent, Columns };
    explicit TreeModel(QObject *owner):SizeModel(owner,Size,true){}
    ~TreeModel() override {sorting.cancel();}
    void setReport(const Report *report,SizeMetric by=SizeMetric::Allocated,bool reverse=false,DriveFilter scope={},int column=-1);
    QModelIndex index(int row,int column,const QModelIndex &parent={}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    QModelIndex forNode(Id node,int column=0) const override;
    int rowCount(const QModelIndex &parent={}) const override;
    int columnCount(const QModelIndex & = {}) const override {return Columns;}
    QVariant data(const QModelIndex &index,int role) const override;
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override;
};

struct FileSelection {
    FileType type=FileType::Count;
    bool history=false;
    AgeBand age=AgeBand::Count;
    bool byAge() const {return age!=AgeBand::Count;}
    bool active() const {return type!=FileType::Count || byAge();}
    QString label() const;
};
struct ItemFilter {
    int kind;
    FileSelection category;
    AdvancedFilters advanced;
    ItemFilter(int kind,FileSelection category={},AdvancedFilters advanced={}):
        kind(kind),category(category),advanced(std::move(advanced)){}
};
std::optional<ItemFilter> editFilters(QWidget *parent,const Report &report,const ItemFilter &current);
// The file and folder counts describe the supplied rows. Sizes include the
// contents of each independent folder, even when the folder is collapsed.
struct ItemTotals {
    uint64_t allocated=0,apparent=0;
    size_t files=0,folders=0,covered=0,duplicates=0,missingBlocks=0,missingLengths=0;
    bool partial=false,snapshots=false;
    size_t count() const {return files+folders;}
    size_t independent() const {return count()-covered-duplicates;}
    void add(const Entry &entry,bool inside=false);
    static ItemTotals measure(const Report &r,std::span<const Id> ids,std::stop_token stop={});
    QString summary(SizeFormat format,bool selection,bool compact=false) const;
    QString breakdown() const;
    QString details(bool selection) const;
};
struct ItemRows {
    DriveFilter driveScope;
    ItemTotals totals;
    std::vector<Id> roots,directories,apparentRoots,apparentDirectories;
    std::vector<bool> inResult;
    int kind=0,volume=-1;
    bool flat=false;
};

class ItemModel : public SizeModel {
    ItemRows result;
    std::span<const Id> rows(Id directory) const override;
    bool flat() const override {return result.flat;}
    Id visibleParent(Id id) const;
public:
    SizeFormat format;
    explicit ItemModel(QObject *parent):SizeModel(parent,Size){}
    ~ItemModel() override {sorting.cancel();}
    enum Column { Name, Drive, Location, Type, Size, Apparent, Columns };
    enum Kind { All, Files, Directories };
    void setReport(const Report *r);
    ItemRows setReport(const Report *r,ItemRows rows,bool reverse,SizeMetric by=SizeMetric::Allocated,int column=-1);
    static ItemRows collect(const Report &r,const QString &name,ItemFilter filter,int volume,
                            std::stop_token stop={},DriveFilter scope={});
    const ItemTotals &totals() const {return result.totals;}
    ItemTotals selectedTotals(const QItemSelection &selection) const;
    void apply(ItemRows rows);
    QModelIndex forNode(Id node,int column=0) const override;
    void filter(const QString &name,ItemFilter filter,int volume);
    QModelIndex index(int row,int column,const QModelIndex &parent={}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent={}) const override;
    int columnCount(const QModelIndex & = {}) const override {return Columns;}
    QVariant data(const QModelIndex &index,int role) const override;
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override;
    void reverseSizeOrder() {sortBy(sortColumn());}
};
}
