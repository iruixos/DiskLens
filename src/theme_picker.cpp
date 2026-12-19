#include "theme_picker.hpp"
#include "header.hpp"
#include "theme.hpp"
#include <QButtonGroup>
#include <QDialog>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

namespace lens {
namespace {
// Use real radio buttons for focus traversal, accessibility and the checked
// state. The preview image is decorative. Each choice has a readable label.
class GridChoice : public QRadioButton {
    int columns;
    virtual int vertical(int index, int rows) const { return index + rows * columns; }
    bool hitButton(const QPoint &point) const override {
        return rect().contains(point) && (mask().isEmpty() || mask().contains(point));
    }
    void keyPressEvent(QKeyEvent *event) override {
        // The buttons are added in visual order. IDs stay tied to saved preferences.
        const auto choices = group()->buttons();
        int index = choices.indexOf(this);
        switch (event->key()) {
        case Qt::Key_Home:
            index = 0;
            break;
        case Qt::Key_End:
            index = choices.size() - 1;
            break;
        case Qt::Key_Left:
            --index;
            break;
        case Qt::Key_Right:
            ++index;
            break;
        case Qt::Key_Up:
            index = vertical(index, -1);
            break;
        case Qt::Key_Down:
            index = vertical(index, 1);
            break;
        default:
            QRadioButton::keyPressEvent(event);
            return;
        }
        if (auto next = choices.value(index)) {
            next->setFocus(Qt::TabFocusReason);
            next->click();
        }
    }

protected:
    GridChoice(const QString &name, int columns) : QRadioButton(name), columns(columns) {
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
};

constexpr int themeColumns = 3;
constexpr Theme order[] = {
    Theme::Dark, Theme::Light, Theme::Terminal, Theme::Glacier,
    Theme::Solar, Theme::Ultraviolet, Theme::Contrast,
    Theme::Skyline, Theme::Atlas, Theme::Aurora,
    Theme::Graphite, Theme::SeaGlass, Theme::Developer,
};
static_assert(std::size(order) == size_t(Theme::Count));
constexpr int tileHeight = 78;

class IruixosTile final : public QWidget {
    QRadioButton *dark, *light;
    void resizeEvent(QResizeEvent *) override {
        const int middle = width() / 2, tilt = slant(width());
        const int top = middle + tilt, bottom = middle - tilt;
        // Complementary masks give the two radios one shared, clickable diagonal.
        const QRegion left(QPolygon{{0, 0}, {top, 0}, {bottom, height()}, {0, height()}});
        dark->setGeometry(0, 0, top, height());
        light->setGeometry(bottom, 0, width() - bottom, height());
        dark->setMask(left);
        light->setMask(QRegion(rect()).subtracted(left).translated(-bottom, 0));
    }

public:
    static int slant(int width) { return qMin(13, width / 10); }
    IruixosTile(QRadioButton *dark, QRadioButton *light) : dark(dark), light(light) {
        setObjectName("iruixosTile");
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setFixedHeight(tileHeight);
        dark->setParent(this);
        light->setParent(this);
    }
};

class ThemeChoice final : public GridChoice {
    Theme id;
    QPixmap sample;
    QColor previous;
    int vertical(int index, int rows) const override {
        // Left/right visit both halves. Up/down move by a whole row of tiles.
        const int cell = qMax(0, index - 1) + rows * themeColumns;
        return cell > 0 ? cell + 1 : cell;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool dark = id == Theme::Dark, split = dark || id == Theme::Light;
        const auto &preview = theme::palette(id);
        const auto &base = split ? preview : colors;
        const auto frame = split ? parentWidget()->rect().translated(-pos()) : rect();
        const int tilt = split ? IruixosTile::slant(frame.width()) : 0;
        QPainterPath path;
        path.addRoundedRect(QRectF(frame).adjusted(1, 1, -1, -1), theme::radius(9), theme::radius(9));
        p.setClipPath(path);
        p.fillRect(rect(), isChecked() ? base.selection : base.raised);

        // Centre the lens in each half without squeezing the artwork.
        const int h = height() - 31;
        const int centre = dark ? width() / 2 : (width() + tilt) / 2;
        const QSize art(split ? qMax(width(), centre + qRound(h * 1.39)) : width(), h);
        if (previous != preview.accent || sample.size() != art * devicePixelRatioF() ||
            sample.devicePixelRatio() != devicePixelRatioF()) {
            sample = themePreview(id, art, devicePixelRatioF());
            previous = preview.accent;
        }
        p.drawPixmap(0, 0, sample);
        const int n = int(preview.mapTiles.size());
        const int inset = 2 * tilt * (height() - h - 5) / height();
        const int start = dark ? 0 : inset, span = width() - inset;
        for (int i = 0; i < n; ++i)
            p.fillRect(start + i * span / n, h, (i + 1) * span / n - i * span / n, 5, preview.mapTiles[i]);
        if (isChecked()) {
            p.save();
            const bool compact = split && width() < 94;
            const int inset = compact ? 11 : split ? 14 : 16;
            p.translate(id == Theme::Light ? width() - inset : inset, inset);
            if (compact) p.scale(.8, .8);
            p.setPen(QPen(base.page, 1.4));
            p.setBrush(base.link);
            p.drawEllipse(QPointF(), 9, 9);
            p.setPen(QPen(base.page, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{-4, 0}, {-1, 3}, {4, -3}});
            p.restore();
        }
        auto face = font();
        face.setWeight(isChecked() ? QFont::DemiBold : QFont::Medium);
        face.setUnderline(hasFocus());
        const int labelWidth = width() - 2 * tilt;
        const auto label = split && labelWidth < 83 ? (dark ? "Dark" : "Light") : text();
        int px = 13;
        do {
            face.setPixelSize(px--);
        } while (px >= 11 && QFontMetrics(face).horizontalAdvance(label) > labelWidth - 6);
        p.setFont(face);
        p.setPen(base.ink);
        p.drawText(dark ? 0 : tilt, height() - 27, dark ? labelWidth : width() - tilt, 26, Qt::AlignCenter, label);
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        const auto edge = hasFocus() ? base.warning : isChecked() || underMouse() ? base.link : base.control;
        p.setPen(QPen(edge, hasFocus() || isChecked() ? 2. : 1.));
        p.drawPath(path);
        if (split) {
            p.setPen(QPen(edge, isChecked() || hasFocus() ? 4. : 2.));
            p.drawLine(dark ? width() : 2 * tilt, 1, dark ? labelWidth : 0, height() - 1);
        }
    }

public:
    explicit ThemeChoice(Theme id) : GridChoice(theme::palette(id).name, themeColumns), id(id) {
        setObjectName("theme" + QString::number(int(id)));
        setAccessibleDescription(
            "Theme preview. Use the arrow keys to choose a theme. Cancel restores the previous theme.");
        setFixedHeight(tileHeight);
        if (id == Theme::Dark || id == Theme::Light) setToolTip(text());
    }
};

struct Preset {
    const char *name;
    unsigned rgb;
};
constexpr Preset presets[] = {
    {"Electric Blue", 0x3e81f6}, {"Electric Cyan", 0x27d1ee},      {"Refined Cyan", 0x5eacd4},
    {"Warm Amber", 0xf59d22},    {"Emerald Mint", 0x37d298},       {"Rose Pink", 0xf4415e},
    {"Violet", 0x8a5cf6},        {"Crimson Red", 0xef4646},        {"Slate Silver", 0x92a2b6},
    {"Ocean Teal", 0x1bb7a5},    {"Amber Gold", defaultHighlight}, {"Bronze", 0xd39f20}};
constexpr int presetColumns = 4;

QString hexName(unsigned rgb) { return QColor::fromRgb(rgb).name().toUpper(); }

class Swatch final : public GridChoice {
    const QColor tint;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        const auto box = rect().adjusted(1, 1, -5, -5);
        p.fillRect(box.translated(4, 4), QColor("#101215"));
        p.fillRect(box, isChecked() || underMouse() ? colors.raised : colors.panel);
        p.setPen(QPen(isChecked() ? colors.accent : underMouse() ? colors.control : QColor("#141619"), 3));
        p.drawRect(box);
        const auto bar = box.adjusted(11, 10, -11, -30);
        p.fillRect(bar, tint);
        if (isChecked()) {
            p.fillRect(bar.right() - 18, bar.center().y() - 8, 17, 17, colors.page);
            p.setPen(QPen(colors.ink, 2));
            const auto x = bar.right() - 10, y = bar.center().y();
            p.drawPolyline(QPolygon{{x - 5, y}, {x - 1, y + 4}, {x + 5, y - 4}});
        }
        p.setPen(colors.ink);
        auto f = font();
        f.setWeight(QFont::Bold);
        f.setPixelSize(13);
        f.setUnderline(hasFocus());
        p.setFont(f);
        p.drawText(box.adjusted(11, bar.height() + 10, -6, -1), Qt::AlignVCenter | Qt::AlignLeft, text());
    }

public:
    explicit Swatch(const Preset &preset)
        : GridChoice(preset.name, presetColumns), tint(QColor::fromRgb(preset.rgb)) {
        setFixedHeight(72);
        setToolTip(hexName(preset.rgb));
        setAccessibleDescription(toolTip() + ". Use the arrow keys to choose a highlight.");
    }
};

unsigned pickHighlight(QWidget *owner, unsigned original) {
    QDialog dialog(owner);
    dialog.setWindowTitle("The Developer · Highlight colour");
    dialog.setObjectName("highlightDialog");
    dialog.resize(QSize(700, 448).boundedTo(owner->size() - QSize(32, 32)));
    auto box = new QVBoxLayout(&dialog);
    box->setContentsMargins(20, 16, 20, 16);
    box->setSpacing(10);
    auto heading = new QLabel("Highlight colour");
    heading->setObjectName("heading");
    box->addWidget(heading);
    auto area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidgetResizable(true);
    area->setFocusPolicy(Qt::NoFocus);
    auto panel = new QWidget;
    auto layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setSpacing(10);
    auto grid = new QGridLayout;
    grid->setSpacing(7);
    layout->addLayout(grid);
    auto group = new QButtonGroup(&dialog);
    group->setObjectName("highlightPresets");
    for (int i = 0; i < int(std::size(presets)); ++i) {
        auto choice = new Swatch(presets[i]);
        grid->addWidget(choice, i / presetColumns, i % presetColumns);
        group->addButton(choice, i);
    }
    auto line = new QHBoxLayout;
    auto title = new QLabel("Custom hex");
    title->setObjectName("profileCaption");
    auto field = new QLineEdit;
    field->setObjectName("highlightHex");
    field->setAccessibleName("Custom highlight colour in hexadecimal");
    field->setPlaceholderText("#FFC440");
    field->setFixedWidth(122);
    title->setBuddy(field);
    line->addWidget(title);
    line->addWidget(field);
    auto sample = new QLabel;
    sample->setFixedSize(34, 29);
    line->addWidget(sample);
    line->addStretch();
    auto reset = new QPushButton("Use default");
    reset->setObjectName("resetHighlight");
    reset->setAutoDefault(false);
    line->addWidget(reset);
    layout->addLayout(line);
    auto help = new QLabel;
    help->setWordWrap(true);
    help->setObjectName("subtle");
    layout->addWidget(help);
    layout->addStretch();
    area->setWidget(panel);
    box->addWidget(area, 1);

    auto actions = new QHBoxLayout;
    actions->addStretch();
    auto cancel = new QPushButton("Cancel"), accept = new QPushButton("Use colour");
    cancel->setObjectName("cancelHighlight");
    cancel->setAutoDefault(false);
    accept->setObjectName("highlightApply");
    accept->setDefault(true);
    actions->addWidget(cancel);
    actions->addWidget(accept);
    box->addLayout(actions);
    unsigned choice = original;
    auto validate = [&](const QString &input) {
        static const QRegularExpression pattern("\\A#?[0-9A-Fa-f]{6}\\z");
        const auto value = input.trimmed();
        const bool ok = pattern.match(value).hasMatch();
        accept->setEnabled(ok);
        QSignalBlocker block(group);
        group->setExclusive(false);
        if (auto prev = group->checkedButton()) prev->setChecked(false);
        group->setExclusive(true);
        theme::tone(help, ok ? "" : "warning");
        if (!ok) {
            help->setText("Enter six hexadecimal digits, for example #3E81F6.");
            sample->clear();
            return;
        }
        choice = value.right(6).toUInt(nullptr, 16);
        for (int i = 0; i < int(std::size(presets)); ++i)
            if (presets[i].rgb == choice) group->button(i)->setChecked(true);
        theme::apply(Theme::Developer, choice);
        QPixmap square(sample->size());
        square.fill(QColor::fromRgb(choice));
        sample->setPixmap(square);
        help->setText(
            "Only The Developer uses this colour. Dark shades are lightened where needed for readability.");
    };
    QObject::connect(field, &QLineEdit::textChanged, &dialog, validate);
    QObject::connect(group, &QButtonGroup::idClicked, &dialog,
                     [&](int i) { field->setText(hexName(presets[i].rgb)); });
    QObject::connect(reset, &QPushButton::clicked, &dialog, [&] { field->setText(hexName(defaultHighlight)); });
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(accept, &QPushButton::clicked, &dialog, &QDialog::accept);
    field->setText(hexName(original));
    if (auto current = group->checkedButton())
        current->setFocus();
    else
        field->setFocus();
    return dialog.exec() == QDialog::Accepted && accept->isEnabled() ? choice : original;
}
}

ThemePicker::ThemePicker() : group(new QButtonGroup(this)) {
    group->setObjectName("themePicker");
    auto box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(10);
    auto grid = new QGridLayout;
    grid->setSpacing(8);
    auto choice = [this](Theme id) {
        auto button = new ThemeChoice(id);
        group->addButton(button, int(id));
        return button;
    };
    auto dark = choice(order[0]);
    auto light = choice(order[1]);
    grid->addWidget(new IruixosTile(dark, light), 0, 0);
    for (int i = 2; i < int(std::size(order)); ++i) {
        const int cell = i - 1;
        grid->addWidget(choice(order[i]), cell / themeColumns, cell % themeColumns);
    }
    box->addLayout(grid);
    customize = new QPushButton;
    customize->setObjectName("customizeHighlight");
    customize->setCursor(Qt::PointingHandCursor);
    customize->setAutoDefault(false);
    box->addWidget(customize);
    connect(group, &QButtonGroup::idToggled, this, [this](int, bool checked) {
        if (checked) preview();
    });
    connect(customize, &QPushButton::clicked, this, [this] {
        highlight = pickHighlight(window(), highlight);
        preview();
        customize->setFocus(Qt::TabFocusReason);
    });
}

void ThemePicker::preview() {
    auto id = Theme(group->checkedId());
    theme::apply(id, highlight);
    setFocusProxy(group->checkedButton());
    if (onPreview) onPreview();
    customize->setVisible(id == Theme::Developer);
    if (id != Theme::Developer) return;
    QString name = hexName(highlight);
    for (const auto &preset : presets)
        if (preset.rgb == highlight) name = preset.name;
    customize->setText("Highlight colour  ·  " + name + "…");
    QPixmap chip(28, 16);
    chip.fill(QColor::fromRgb(highlight));
    customize->setIcon(QIcon(chip));
    customize->setIconSize(chip.size());
    // The last row can be below the fold in a small window. Wait until
    // the button has joined the layout before asking the page to scroll.
    QTimer::singleShot(0, customize, [this] {
        if (!customize->isVisible()) return;
        for (auto parent = parentWidget(); parent; parent = parent->parentWidget())
            if (auto area = qobject_cast<QScrollArea *>(parent)) {
                area->ensureWidgetVisible(customize, 0, 6);
                break;
            }
    });
}

void ThemePicker::select(const Settings &values) {
    highlight = values.highlight;
    auto choice = group->button(int(values.theme));
    if (choice->isChecked())
        preview();
    else
        choice->setChecked(true);
}

void ThemePicker::copyTo(Settings &values) const {
    values.theme = Theme(group->checkedId());
    values.highlight = highlight;
}
}
