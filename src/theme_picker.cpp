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
    bool hitButton(const QPoint &point) const override { return rect().contains(point); }
    void keyPressEvent(QKeyEvent *event) override {
        int index = group()->id(this);
        switch (event->key()) {
        case Qt::Key_Home:
            index = 0;
            break;
        case Qt::Key_End:
            index = group()->buttons().size() - 1;
            break;
        case Qt::Key_Left:
            --index;
            break;
        case Qt::Key_Right:
            ++index;
            break;
        case Qt::Key_Up:
            index -= columns;
            break;
        case Qt::Key_Down:
            index += columns;
            break;
        default:
            QRadioButton::keyPressEvent(event);
            return;
        }
        if (auto next = group()->button(index)) {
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
class ThemeChoice final : public GridChoice {
    Theme id;
    QPixmap sample;
    QColor previous;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto frame = QRectF(rect()).adjusted(1, 1, -1, -1);
        QPainterPath path;
        path.addRoundedRect(frame, theme::radius(9), theme::radius(9));
        p.setClipPath(path);
        p.fillRect(rect(), isChecked() ? colors.selection : colors.raised);
        QSize art(width(), height() - 31);
        const auto &preview = theme::palette(id);
        if (previous != preview.accent || sample.size() != art * devicePixelRatioF() ||
            sample.devicePixelRatio() != devicePixelRatioF()) {
            sample = themePreview(id, art, devicePixelRatioF());
            previous = preview.accent;
        }
        p.drawPixmap(0, 0, sample);
        const int n = int(preview.mapTiles.size());
        for (int i = 0; i < n; ++i)
            p.fillRect(i * width() / n, art.height(), (i + 1) * width() / n - i * width() / n, 5,
                       preview.mapTiles[i]);
        if (isChecked()) {
            p.setPen(QPen(colors.page, 1.4));
            p.setBrush(colors.link);
            p.drawEllipse(QPointF(16, 16), 9, 9);
            p.setPen(QPen(colors.page, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{12, 16}, {15, 19}, {20, 13}});
        }
        auto face = font();
        face.setWeight(isChecked() ? QFont::DemiBold : QFont::Medium);
        face.setUnderline(hasFocus());
        int px = 13;
        do {
            face.setPixelSize(px--);
        } while (px >= 11 && QFontMetrics(face).horizontalAdvance(text()) > width() - 6);
        p.setFont(face);
        p.setPen(colors.ink);
        p.drawText(0, height() - 27, width(), 26, Qt::AlignCenter, text());
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        const auto edge = hasFocus() ? colors.warning : isChecked() || underMouse() ? colors.link : colors.control;
        p.setPen(QPen(edge, hasFocus() || isChecked() ? 2. : 1.));
        p.drawPath(path);
    }

public:
    explicit ThemeChoice(Theme id) : GridChoice(theme::palette(id).name, themeColumns), id(id) {
        setObjectName("theme" + QString::number(int(id)));
        setAccessibleDescription(
            "Theme preview. Use the arrow keys to choose a theme. Cancel restores the previous theme.");
        setFixedHeight(78);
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
    for (int i = 0; i < int(Theme::Count); ++i) {
        auto button = new ThemeChoice(Theme(i));
        group->addButton(button, i);
        grid->addWidget(button, i / themeColumns, i % themeColumns);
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
