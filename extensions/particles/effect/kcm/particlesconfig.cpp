// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "particlesconfig.hpp"

#include "fluctusparticlesconfig.h"

#include "FluctusParticles/ParticlesProtocol.hpp"

#include <KLocalizedString>
#include <KPluginFactory>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

namespace fluctus::particles {

namespace {

struct SnowMoodPreset {
    const char *label;
    const char *tooltip;
    int intensityPct;
    int minSizeTenths;
    int maxSizeTenths;
    int fallSpeedPct;
    int opacityPct;
    int windPx;
    int turbulencePct;
    int maxHeightPx;
    int accumRatePct;
    int meltHundredths;
};

constexpr std::array kSnowMoods{
    SnowMoodPreset{
        .label = "Quiet Dusting",
        .tooltip = "Sparse fine snow with light drifts",
        .intensityPct = 40,
        .minSizeTenths = 10,
        .maxSizeTenths = 38,
        .fallSpeedPct = 75,
        .opacityPct = 80,
        .windPx = 8,
        .turbulencePct = 60,
        .maxHeightPx = 10,
        .accumRatePct = 50,
        .meltHundredths = 0,
    },
    SnowMoodPreset{
        .label = "Gentle Flurry",
        .tooltip = "Relaxed medium snowflakes and soft sway",
        .intensityPct = 80,
        .minSizeTenths = 12,
        .maxSizeTenths = 52,
        .fallSpeedPct = 90,
        .opacityPct = 92,
        .windPx = 12,
        .turbulencePct = 85,
        .maxHeightPx = 14,
        .accumRatePct = 80,
        .meltHundredths = 0,
    },
    SnowMoodPreset{
        .label = "Christmas Eve",
        .tooltip = "Rich layered crystals with cozy 18 px snowcaps (default)",
        .intensityPct = 100,
        .minSizeTenths = 14,
        .maxSizeTenths = 64,
        .fallSpeedPct = 100,
        .opacityPct = 100,
        .windPx = 18,
        .turbulencePct = 100,
        .maxHeightPx = 18,
        .accumRatePct = 100,
        .meltHundredths = 0,
    },
    SnowMoodPreset{
        .label = "Blizzard",
        .tooltip = "Heavy fast snowfall, strong sideways gusts, and deep drifts",
        .intensityPct = 200,
        .minSizeTenths = 16,
        .maxSizeTenths = 92,
        .fallSpeedPct = 170,
        .opacityPct = 100,
        .windPx = 85,
        .turbulencePct = 190,
        .maxHeightPx = 28,
        .accumRatePct = 190,
        .meltHundredths = 0,
    },
};

enum class RenderLayerMode : std::uint8_t {
    BehindOnly = 0,
    Both = 1,
    OverOnly = 2,
};

int roundedInt(double v) {
    return static_cast<int>(std::lround(v));
}

QLabel *mutedCaption(const QString &text, QWidget *parent) {
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    QFont font = label->font();
    font.setPointSizeF(std::max(8.0, font.pointSizeF() - 1.0));
    label->setFont(font);
    QPalette pal = label->palette();
    QColor fg = pal.color(QPalette::WindowText);
    fg.setAlphaF(0.68F);
    pal.setColor(QPalette::WindowText, fg);
    label->setPalette(pal);
    return label;
}

void sendParticlesCall(const QString &method) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QString(protocol::kService),
        QString(protocol::kPath),
        QString(protocol::kInterface),
        method);
    QDBusConnection::sessionBus().asyncCall(msg);
}

QString formatWind(int pxPerSec) {
    if (pxPerSec == 0) {
        return i18nc("@item:inrange wind speed", "Calm");
    }
    if (pxPerSec < 0) {
        return i18nc("@item:inrange wind blowing left", "← %1 px/s", -pxPerSec);
    }
    return i18nc("@item:inrange wind blowing right", "%1 px/s →", pxPerSec);
}

} // namespace

ParticlesEffectConfig::ParticlesEffectConfig(QObject *parent, const KPluginMetaData &data)
    : KCModule(parent, data)
    , m_moodGroup(new QButtonGroup(this)) {
    QWidget *root = widget();
    root->setMinimumSize(560, 560);
    auto *rootLayout = new QVBoxLayout(root);
    rootLayout->setContentsMargins(0, 0, 0, 0);

    // Top-level tabs: each particle effect gets its own tab (Snow today; Rain, Volleyball, etc.
    // plug in directly alongside it), plus a shared General tab for collisions, layering, and
    // click-to-ignore elements.
    auto *tabs = new QTabWidget(root);
    tabs->setDocumentMode(true);
    rootLayout->addWidget(tabs);

    // =========================================================================
    // Tab 1: Snow
    // =========================================================================
    auto *snowScroll = new QScrollArea(tabs);
    snowScroll->setFrameShape(QFrame::NoFrame);
    snowScroll->setWidgetResizable(true);
    auto *snowPage = new QWidget(snowScroll);
    auto *snowPageLayout = new QVBoxLayout(snowPage);
    snowPageLayout->setContentsMargins(8, 10, 8, 10);
    snowPageLayout->setSpacing(10);

    // Header row: Snow master toggle + live Shake button
    auto *snowHeader = new QHBoxLayout();
    m_snowEnabled = new QCheckBox(i18n("Enable Snow"), snowPage);
    QFont headerFont = m_snowEnabled->font();
    headerFont.setBold(true);
    m_snowEnabled->setFont(headerFont);
    connect(m_snowEnabled, &QCheckBox::toggled, this, [this]() {
        updateSnowEnabledState();
        markChanged();
    });
    auto *shakeBtn = new QPushButton(
        QIcon::fromTheme(QStringLiteral("edit-clear-all")),
        i18n("Shake Snow Off"),
        snowPage);
    shakeBtn->setToolTip(i18n("Immediately bursts all accumulated snow back into falling flakes"));
    connect(shakeBtn, &QPushButton::clicked, this, []() {
        sendParticlesCall(QStringLiteral("ClearSnow"));
    });
    snowHeader->addWidget(m_snowEnabled);
    snowHeader->addStretch(1);
    snowHeader->addWidget(shakeBtn);
    snowPageLayout->addLayout(snowHeader);

    m_snowContent = new QWidget(snowPage);
    auto *snowContentLayout = new QVBoxLayout(m_snowContent);
    snowContentLayout->setContentsMargins(0, 0, 0, 0);
    snowContentLayout->setSpacing(10);

    // Snowfall Mood presets (segmented checkable row, highlights active preset automatically)
    auto *moodGroup = new QGroupBox(i18nc("@title:group", "Preset"), m_snowContent);
    auto *moodRow = new QHBoxLayout(moodGroup);
    moodRow->setSpacing(6);
    m_moodGroup->setExclusive(true);
    int moodIdx = 0;
    for (const SnowMoodPreset &preset : kSnowMoods) {
        auto *btn = new QPushButton(i18n(preset.label), moodGroup);
        btn->setCheckable(true);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        btn->setToolTip(i18n(preset.tooltip));
        m_moodGroup->addButton(btn, moodIdx++);
        moodRow->addWidget(btn);
    }
    connect(m_moodGroup, &QButtonGroup::idClicked, this, [this](int id) {
        if (!m_updating) {
            applyMoodPreset(id);
        }
    });
    snowContentLayout->addWidget(moodGroup);

    // Group: Particles (amount, min/max flake size, fall speed, opacity)
    auto *particlesGroup = new QGroupBox(i18nc("@title:group", "Particles"), m_snowContent);
    auto *particlesForm = new QFormLayout(particlesGroup);
    particlesForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_intensity = addSliderRow(
        particlesForm,
        i18n("Amount:"),
        10,
        250,
        15,
        [](int v) { return i18nc("@item:inrange", "%1%", v); },
        i18n("How many snowflakes fall across the screen at once"));
    m_minFlakeSize = addSliderRow(
        particlesForm,
        i18n("Min flake size:"),
        8,
        80,
        5,
        [](int v) { return i18nc("@item:inrange", "%1 px", QString::number(v / 10.0, 'f', 1)); },
        i18n("Smallest distant snowflake radius"));
    m_maxFlakeSize = addSliderRow(
        particlesForm,
        i18n("Max flake size:"),
        15,
        140,
        5,
        [](int v) { return i18nc("@item:inrange", "%1 px", QString::number(v / 10.0, 'f', 1)); },
        i18n("Largest foreground crystal snowflake radius"));
    m_fallSpeed = addSliderRow(
        particlesForm,
        i18n("Fall speed:"),
        25,
        250,
        15,
        [](int v) { return i18nc("@item:inrange", "%1×", QString::number(v / 100.0, 'f', 2)); },
        i18n("Vertical falling speed multiplier"));
    m_opacity = addSliderRow(
        particlesForm,
        i18n("Opacity:"),
        10,
        100,
        10,
        [](int v) { return i18nc("@item:inrange", "%1%", v); },
        i18n("Overall snow transparency"));

    // Keep min <= max automatically while dragging either slider.
    connect(m_minFlakeSize.slider, &QSlider::valueChanged, this, [this](int val) {
        if (!m_updating && val > m_maxFlakeSize.slider->value()) {
            setSliderValue(m_maxFlakeSize, std::max(val, m_maxFlakeSize.slider->minimum()));
        }
    });
    connect(m_maxFlakeSize.slider, &QSlider::valueChanged, this, [this](int val) {
        if (!m_updating && val < m_minFlakeSize.slider->value()) {
            setSliderValue(m_minFlakeSize, std::min(val, m_minFlakeSize.slider->maximum()));
        }
    });
    snowContentLayout->addWidget(particlesGroup);

    // Group: Wind & Sky
    auto *motionGroup = new QGroupBox(i18nc("@title:group", "Wind && Sky"), m_snowContent);
    auto *motionForm = new QFormLayout(motionGroup);
    motionForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_wind = addSliderRow(
        motionForm,
        i18n("Wind:"),
        -180,
        180,
        15,
        formatWind,
        i18n("Steady horizontal breeze (negative blows left, positive blows right)"));
    m_turbulence = addSliderRow(
        motionForm,
        i18n("Gusts && sway:"),
        0,
        250,
        15,
        [](int v) { return v == 0 ? i18nc("@item:inrange", "Off") : i18nc("@item:inrange", "%1%", v); },
        i18n("Strength of shifting wind gusts and side-to-side flake flutter"));
    m_spawnTopPct = addSliderRow(
        motionForm,
        i18n("Start height:"),
        0,
        75,
        5,
        [](int v) {
            return v == 0 ? i18nc("@item:inrange", "Auto") : i18nc("@item:inrange", "%1% from top", v);
        },
        i18n("Where snowflakes fade in vertically (Auto starts right below your top panel)"));
    snowContentLayout->addWidget(motionGroup);

    // Group: Accumulation
    auto *accumGroup = new QGroupBox(i18nc("@title:group", "Accumulation"), m_snowContent);
    auto *accumForm = new QFormLayout(accumGroup);
    accumForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_maxHeight = addSliderRow(
        accumForm,
        i18n("Max drift height:"),
        4,
        36,
        2,
        [](int v) { return i18nc("@item:inrange", "%1 px", v); },
        i18n("Tallest snowcap allowed on windows, panels, widgets, and screen bottom"));
    m_accumRate = addSliderRow(
        accumForm,
        i18n("Build-up speed:"),
        20,
        300,
        20,
        [](int v) { return i18nc("@item:inrange", "%1×", QString::number(v / 100.0, 'f', 1)); },
        i18n("How quickly landing snowflakes build up into snowcaps"));
    m_meltSpeed = addSliderRow(
        accumForm,
        i18n("Natural melt:"),
        0,
        200,
        10,
        [](int v) {
            return v == 0 ? i18nc("@item:inrange", "Off")
                          : i18nc("@item:inrange", "%1 px/s", QString::number(v / 100.0, 'f', 2));
        },
        i18n("Slowly melts settled snow while active so drifts keep renewing (Off keeps snow until shaken)"));
    snowContentLayout->addWidget(accumGroup);

    snowPageLayout->addWidget(m_snowContent);
    snowPageLayout->addStretch(1);
    snowScroll->setWidget(snowPage);
    tabs->addTab(snowScroll, QIcon::fromTheme(QStringLiteral("weather-snow-scattered")), i18nc("@title:tab", "Snow"));

    // =========================================================================
    // Tab 2: General (shared across all effects — Snow today; Rain, Volleyball, etc. later)
    // =========================================================================
    auto *generalScroll = new QScrollArea(tabs);
    generalScroll->setFrameShape(QFrame::NoFrame);
    generalScroll->setWidgetResizable(true);
    auto *generalPage = new QWidget(generalScroll);
    auto *generalLayout = new QVBoxLayout(generalPage);
    generalLayout->setContentsMargins(8, 10, 8, 10);
    generalLayout->setSpacing(10);

    // Group: Display & Performance
    auto *displayGroup = new QGroupBox(i18nc("@title:group", "Display && Performance"), generalPage);
    auto *displayForm = new QFormLayout(displayGroup);
    displayForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_layerCombo = new QComboBox(displayGroup);
    m_layerCombo->addItem(i18n("Behind windows (recommended)"), static_cast<int>(RenderLayerMode::BehindOnly));
    m_layerCombo->addItem(i18n("Behind and over windows"), static_cast<int>(RenderLayerMode::Both));
    m_layerCombo->addItem(i18n("Over windows only"), static_cast<int>(RenderLayerMode::OverOnly));
    connect(m_layerCombo, &QComboBox::currentIndexChanged, this, [this]() { markChanged(); });
    displayForm->addRow(i18n("Render layer:"), m_layerCombo);

    m_pauseFullscreen = new QCheckBox(i18n("Pause on monitors with a fullscreen window"), displayGroup);
    connect(m_pauseFullscreen, &QCheckBox::toggled, this, [this]() { markChanged(); });
    displayForm->addRow(QString(), m_pauseFullscreen);
    generalLayout->addWidget(displayGroup);

    // Group: Surfaces & Collisions (compact 2x2 grid)
    auto *surfGroup = new QGroupBox(i18nc("@title:group", "Surfaces && Collisions"), generalPage);
    auto *surfOuter = new QVBoxLayout(surfGroup);
    surfOuter->addWidget(mutedCaption(
        i18n("Choose which desktop surfaces particles can settle on or bounce off."),
        surfGroup));
    auto *surfGrid = new QGridLayout();
    m_accumWindows = new QCheckBox(i18n("Window tops"), surfGroup);
    m_accumPanels = new QCheckBox(i18n("Panels and docks"), surfGroup);
    m_accumPlasmoids = new QCheckBox(i18n("Desktop widgets"), surfGroup);
    m_accumBottom = new QCheckBox(i18n("Screen bottom"), surfGroup);
    surfGrid->addWidget(m_accumWindows, 0, 0);
    surfGrid->addWidget(m_accumPanels, 0, 1);
    surfGrid->addWidget(m_accumPlasmoids, 1, 0);
    surfGrid->addWidget(m_accumBottom, 1, 1);
    m_bottomInFront = new QCheckBox(i18n("Draw screen-bottom snow on top of windows"), surfGroup);
    connect(m_accumBottom, &QCheckBox::toggled, m_bottomInFront, &QWidget::setEnabled);
    surfGrid->addWidget(m_bottomInFront, 2, 0, 1, 2);
    m_slideOffWidgets = new QCheckBox(i18n("Let snow slide off the sides of desktop widgets"), surfGroup);
    connect(m_accumPlasmoids, &QCheckBox::toggled, m_slideOffWidgets, &QWidget::setEnabled);
    surfGrid->addWidget(m_slideOffWidgets, 3, 0, 1, 2);
    for (QCheckBox *cb : {m_accumWindows, m_accumPanels, m_accumPlasmoids, m_accumBottom, m_bottomInFront, m_slideOffWidgets}) {
        connect(cb, &QCheckBox::toggled, this, [this]() { markChanged(); });
    }
    surfOuter->addLayout(surfGrid);
    generalLayout->addWidget(surfGroup);

    // Group: Mouse Interaction
    auto *mouseGroup = new QGroupBox(i18nc("@title:group", "Mouse Interaction"), generalPage);
    auto *mouseForm = new QFormLayout(mouseGroup);
    mouseForm->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    m_cursorInteraction = new QCheckBox(i18n("Interact with mouse cursor"), mouseGroup);
    m_cursorInteraction->setToolTip(i18n("Carve snowcaps on hover and swirl falling particles with pointer motion"));
    connect(m_cursorInteraction, &QCheckBox::toggled, this, [this]() {
        updateCursorEnabledState();
        markChanged();
    });
    mouseForm->addRow(QString(), m_cursorInteraction);

    m_cursorRadius = addSliderRow(
        mouseForm,
        i18n("Brush && wake size:"),
        6,
        48,
        4,
        [](int v) { return i18nc("@item:inrange", "%1 px", v); },
        i18n("Controls both how wide your cursor carves snowcaps and how wide its air wake sweeps falling flakes"));
    m_cursorRadiusRow = m_cursorRadius.slider->parentWidget();
    generalLayout->addWidget(mouseGroup);

    // Group: Ignored Elements
    auto *ignoreGroup = new QGroupBox(i18nc("@title:group", "Ignored Elements"), generalPage);
    auto *ignoreLayout = new QVBoxLayout(ignoreGroup);
    ignoreLayout->setSpacing(6);

    auto *ignoreActions = new QHBoxLayout();
    auto *pickBtn = new QPushButton(
        QIcon::fromTheme(QStringLiteral("color-picker")),
        i18n("Pick Element to Ignore…"),
        ignoreGroup);
    connect(pickBtn, &QPushButton::clicked, this, []() {
        sendParticlesCall(QStringLiteral("StartIgnorePicker"));
    });

    m_restoreBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-undo")), i18n("Restore"), ignoreGroup);
    m_restoreAllBtn = new QPushButton(i18n("Restore All"), ignoreGroup);
    connect(m_restoreBtn, &QPushButton::clicked, this, [this]() {
        if (QListWidgetItem *item = m_ignoredList->currentItem()) {
            delete m_ignoredList->takeItem(m_ignoredList->row(item));
            updateIgnoredButtons();
            markChanged();
        }
    });
    connect(m_restoreAllBtn, &QPushButton::clicked, this, [this]() {
        if (m_ignoredList->count() > 0) {
            m_ignoredList->clear();
            updateIgnoredButtons();
            markChanged();
        }
    });

    ignoreActions->addWidget(pickBtn);
    ignoreActions->addStretch(1);
    ignoreActions->addWidget(m_restoreBtn);
    ignoreActions->addWidget(m_restoreAllBtn);
    ignoreLayout->addLayout(ignoreActions);

    ignoreLayout->addWidget(mutedCaption(
        i18n("Click any window, panel, or desktop widget after pressing Pick to toggle particles off for it (Esc cancels)."),
        ignoreGroup));

    m_ignoredList = new QListWidget(ignoreGroup);
    m_ignoredList->setMinimumHeight(80);
    m_ignoredList->setMaximumHeight(120);
    connect(m_ignoredList, &QListWidget::currentRowChanged, this, [this]() { updateIgnoredButtons(); });
    ignoreLayout->addWidget(m_ignoredList);

    generalLayout->addWidget(ignoreGroup);
    generalLayout->addStretch(1);
    generalScroll->setWidget(generalPage);
    tabs->addTab(generalScroll, QIcon::fromTheme(QStringLiteral("preferences-desktop")), i18nc("@title:tab", "General"));

    // Live-sync the Ignored Elements list if the user uses "Pick Element to Ignore…" while open.
    QDBusConnection::sessionBus().connect(
        QString(protocol::kService),
        QString(protocol::kPath),
        QString(protocol::kInterface),
        QStringLiteral("ElementIgnored"),
        this,
        SLOT(onElementIgnoredLive(QString, QString, bool)));
}

ParticlesEffectConfig::SliderControl ParticlesEffectConfig::addSliderRow(
    QFormLayout *form,
    const QString &label,
    int min,
    int max,
    int pageStep,
    std::function<QString(int)> format,
    const QString &tooltip) {
    auto *container = new QWidget(form->parentWidget());
    auto *row = new QHBoxLayout(container);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(10);

    auto *slider = new QSlider(Qt::Horizontal, container);
    slider->setRange(min, max);
    slider->setPageStep(pageStep);
    slider->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *valLabel = new QLabel(container);
    valLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    valLabel->setMinimumWidth(96);
    valLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    if (!tooltip.isEmpty()) {
        slider->setToolTip(tooltip);
        valLabel->setToolTip(tooltip);
    }

    row->addWidget(slider, 1);
    row->addWidget(valLabel, 0);
    form->addRow(label, container);

    SliderControl ctrl{
        .slider = slider,
        .valueLabel = valLabel,
        .format = std::move(format),
    };
    connect(slider, &QSlider::valueChanged, this, [this, valLabel, fmt = ctrl.format](int v) {
        valLabel->setText(fmt(v));
        if (!m_updating) {
            syncMoodSelection();
            markChanged();
        }
    });
    valLabel->setText(ctrl.format(min));
    return ctrl;
}

void ParticlesEffectConfig::setSliderValue(SliderControl &control, int value) {
    const int clamped = std::clamp(value, control.slider->minimum(), control.slider->maximum());
    control.slider->setValue(clamped);
    control.valueLabel->setText(control.format(clamped));
}

void ParticlesEffectConfig::populateIgnoredList(const QStringList &entries) {
    m_ignoredList->clear();
    for (const QString &entry : entries) {
        const qsizetype sep = entry.indexOf(QLatin1Char('\t'));
        const QString key = (sep >= 0 ? entry.left(sep) : entry).trimmed();
        if (key.isEmpty()) {
            continue;
        }
        const QString label = sep >= 0 ? entry.mid(sep + 1).trimmed() : key;
        const QString display = label.isEmpty() ? key : label;
        auto *item = new QListWidgetItem(display);
        item->setData(Qt::UserRole, key);
        item->setData(Qt::UserRole + 1, display);
        item->setToolTip(key);
        m_ignoredList->addItem(item);
    }
    updateIgnoredButtons();
}

QStringList ParticlesEffectConfig::collectIgnoredEntries() const {
    QStringList out;
    out.reserve(m_ignoredList->count());
    for (int i = 0; i < m_ignoredList->count(); ++i) {
        if (const QListWidgetItem *item = m_ignoredList->item(i)) {
            const QString key = item->data(Qt::UserRole).toString();
            const QString label = item->data(Qt::UserRole + 1).toString();
            if (!key.isEmpty()) {
                out.append(key + QLatin1Char('\t') + label);
            }
        }
    }
    return out;
}

void ParticlesEffectConfig::onElementIgnoredLive(const QString &key, const QString &label, bool ignored) {
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    for (int i = 0; i < m_ignoredList->count(); ++i) {
        if (QListWidgetItem *item = m_ignoredList->item(i); item && item->data(Qt::UserRole).toString() == trimmed) {
            if (!ignored) {
                delete m_ignoredList->takeItem(i);
            }
            updateIgnoredButtons();
            return;
        }
    }
    if (ignored) {
        const QString display = label.trimmed().isEmpty() ? trimmed : label.trimmed();
        auto *item = new QListWidgetItem(display);
        item->setData(Qt::UserRole, trimmed);
        item->setData(Qt::UserRole + 1, display);
        item->setToolTip(trimmed);
        m_ignoredList->addItem(item);
        updateIgnoredButtons();
    }
}

void ParticlesEffectConfig::updateIgnoredButtons() {
    m_restoreBtn->setEnabled(m_ignoredList->currentItem() != nullptr);
    m_restoreAllBtn->setEnabled(m_ignoredList->count() > 0);
}

void ParticlesEffectConfig::updateSnowEnabledState() {
    m_snowContent->setEnabled(m_snowEnabled->isChecked());
}

void ParticlesEffectConfig::updateCursorEnabledState() {
    if (m_cursorRadiusRow) {
        m_cursorRadiusRow->setEnabled(m_cursorInteraction->isChecked());
    }
}

void ParticlesEffectConfig::syncMoodSelection() {
    const bool prevUpdating = m_updating;
    m_updating = true;
    int matched = -1;
    int idx = 0;
    for (const SnowMoodPreset &p : kSnowMoods) {
        if (m_intensity.slider->value() == p.intensityPct
            && m_minFlakeSize.slider->value() == p.minSizeTenths
            && m_maxFlakeSize.slider->value() == p.maxSizeTenths
            && m_fallSpeed.slider->value() == p.fallSpeedPct
            && m_opacity.slider->value() == p.opacityPct
            && m_wind.slider->value() == p.windPx
            && m_turbulence.slider->value() == p.turbulencePct
            && m_maxHeight.slider->value() == p.maxHeightPx
            && m_accumRate.slider->value() == p.accumRatePct
            && m_meltSpeed.slider->value() == p.meltHundredths) {
            matched = idx;
            break;
        }
        ++idx;
    }
    if (matched >= 0) {
        if (QAbstractButton *btn = m_moodGroup->button(matched)) {
            btn->setChecked(true);
        }
    } else {
        m_moodGroup->setExclusive(false);
        for (QAbstractButton *btn : m_moodGroup->buttons()) {
            btn->setChecked(false);
        }
        m_moodGroup->setExclusive(true);
    }
    m_updating = prevUpdating;
}

void ParticlesEffectConfig::applyMoodPreset(int presetIndex) {
    if (presetIndex < 0 || std::cmp_greater_equal(presetIndex, kSnowMoods.size())) {
        return;
    }
    const SnowMoodPreset &p = kSnowMoods.at(static_cast<std::size_t>(presetIndex));
    m_updating = true;
    setSliderValue(m_intensity, p.intensityPct);
    setSliderValue(m_minFlakeSize, p.minSizeTenths);
    setSliderValue(m_maxFlakeSize, p.maxSizeTenths);
    setSliderValue(m_fallSpeed, p.fallSpeedPct);
    setSliderValue(m_opacity, p.opacityPct);
    setSliderValue(m_wind, p.windPx);
    setSliderValue(m_turbulence, p.turbulencePct);
    setSliderValue(m_maxHeight, p.maxHeightPx);
    setSliderValue(m_accumRate, p.accumRatePct);
    setSliderValue(m_meltSpeed, p.meltHundredths);
    m_updating = false;
    syncMoodSelection();
    markChanged();
}

void ParticlesEffectConfig::markChanged() {
    if (m_updating) {
        return;
    }
    setNeedsSave(true);
    setRepresentsDefaults(matchesDefaults());
}

bool ParticlesEffectConfig::matchesDefaults() const {
    return m_snowEnabled->isChecked()
        && m_intensity.slider->value() == 100
        && m_minFlakeSize.slider->value() == 14
        && m_maxFlakeSize.slider->value() == 64
        && m_fallSpeed.slider->value() == 100
        && m_opacity.slider->value() == 100
        && m_wind.slider->value() == 18
        && m_turbulence.slider->value() == 100
        && m_spawnTopPct.slider->value() == 0
        && m_maxHeight.slider->value() == 18
        && m_accumRate.slider->value() == 100
        && m_meltSpeed.slider->value() == 0
        && m_layerCombo->currentData().toInt() == static_cast<int>(RenderLayerMode::BehindOnly)
        && m_pauseFullscreen->isChecked()
        && m_accumWindows->isChecked()
        && m_accumPanels->isChecked()
        && m_accumPlasmoids->isChecked()
        && m_accumBottom->isChecked()
        && !m_bottomInFront->isChecked()
        && m_slideOffWidgets->isChecked()
        && m_cursorInteraction->isChecked()
        && m_cursorRadius.slider->value() == 18
        && m_ignoredList->count() == 0;
}

void ParticlesEffectConfig::load() {
    KCModule::load();
    FluctusParticlesConfig::self()->read();

    m_updating = true;
    m_snowEnabled->setChecked(FluctusParticlesConfig::enabled());
    setSliderValue(m_intensity, roundedInt(FluctusParticlesConfig::intensity() * 100.0));
    setSliderValue(m_minFlakeSize, roundedInt(FluctusParticlesConfig::minFlakeSize() * 10.0));
    setSliderValue(m_maxFlakeSize, roundedInt(FluctusParticlesConfig::maxFlakeSize() * 10.0));
    setSliderValue(m_fallSpeed, roundedInt(FluctusParticlesConfig::fallSpeed() * 100.0));
    setSliderValue(m_opacity, roundedInt(FluctusParticlesConfig::opacity() * 100.0));
    setSliderValue(m_wind, roundedInt(FluctusParticlesConfig::wind()));
    setSliderValue(m_turbulence, roundedInt(FluctusParticlesConfig::turbulence() * 100.0));
    setSliderValue(m_spawnTopPct, roundedInt(FluctusParticlesConfig::spawnTopFraction() * 100.0));
    setSliderValue(m_maxHeight, roundedInt(FluctusParticlesConfig::maxSnowHeight()));
    setSliderValue(m_accumRate, roundedInt(FluctusParticlesConfig::accumulationRate() * 100.0));
    setSliderValue(m_meltSpeed, roundedInt(FluctusParticlesConfig::meltSpeed() * 100.0));

    const bool bg = FluctusParticlesConfig::backgroundLayer();
    const bool fg = FluctusParticlesConfig::foregroundLayer();
    const RenderLayerMode layerMode = (bg && fg)
        ? RenderLayerMode::Both
        : (fg ? RenderLayerMode::OverOnly : RenderLayerMode::BehindOnly);
    const int comboIdx = m_layerCombo->findData(static_cast<int>(layerMode));
    m_layerCombo->setCurrentIndex(comboIdx >= 0 ? comboIdx : 0);

    m_pauseFullscreen->setChecked(FluctusParticlesConfig::pauseOnFullscreen());
    m_accumWindows->setChecked(FluctusParticlesConfig::accumulateWindows());
    m_accumPanels->setChecked(FluctusParticlesConfig::accumulatePanels());
    m_accumPlasmoids->setChecked(FluctusParticlesConfig::accumulatePlasmoids());
    m_accumBottom->setChecked(FluctusParticlesConfig::accumulateScreenBottom());
    m_bottomInFront->setChecked(FluctusParticlesConfig::screenBottomInFront());
    m_bottomInFront->setEnabled(m_accumBottom->isChecked());
    m_slideOffWidgets->setChecked(FluctusParticlesConfig::slideOffWidgets());
    m_slideOffWidgets->setEnabled(m_accumPlasmoids->isChecked());
    m_cursorInteraction->setChecked(FluctusParticlesConfig::cursorInteraction());
    setSliderValue(m_cursorRadius, roundedInt(FluctusParticlesConfig::cursorRadius()));
    populateIgnoredList(FluctusParticlesConfig::ignoredElements());
    m_updating = false;

    updateSnowEnabledState();
    updateCursorEnabledState();
    syncMoodSelection();
    setNeedsSave(false);
    setRepresentsDefaults(matchesDefaults());
}

void ParticlesEffectConfig::defaults() {
    KCModule::defaults();
    m_updating = true;
    m_snowEnabled->setChecked(true);
    setSliderValue(m_intensity, 100);
    setSliderValue(m_minFlakeSize, 14);
    setSliderValue(m_maxFlakeSize, 64);
    setSliderValue(m_fallSpeed, 100);
    setSliderValue(m_opacity, 100);
    setSliderValue(m_wind, 18);
    setSliderValue(m_turbulence, 100);
    setSliderValue(m_spawnTopPct, 0);
    setSliderValue(m_maxHeight, 18);
    setSliderValue(m_accumRate, 100);
    setSliderValue(m_meltSpeed, 0);
    m_layerCombo->setCurrentIndex(0);
    m_pauseFullscreen->setChecked(true);
    m_accumWindows->setChecked(true);
    m_accumPanels->setChecked(true);
    m_accumPlasmoids->setChecked(true);
    m_accumBottom->setChecked(true);
    m_bottomInFront->setChecked(false);
    m_slideOffWidgets->setChecked(true);
    m_cursorInteraction->setChecked(true);
    setSliderValue(m_cursorRadius, 18);
    m_ignoredList->clear();
    m_updating = false;

    updateSnowEnabledState();
    updateCursorEnabledState();
    updateIgnoredButtons();
    syncMoodSelection();
    setNeedsSave(true);
    setRepresentsDefaults(true);
}

void ParticlesEffectConfig::save() {
    KCModule::save();
    FluctusParticlesConfig::setEnabled(m_snowEnabled->isChecked());
    FluctusParticlesConfig::setIntensity(m_intensity.slider->value() / 100.0);
    FluctusParticlesConfig::setMinFlakeSize(m_minFlakeSize.slider->value() / 10.0);
    FluctusParticlesConfig::setMaxFlakeSize(m_maxFlakeSize.slider->value() / 10.0);
    FluctusParticlesConfig::setFallSpeed(m_fallSpeed.slider->value() / 100.0);
    FluctusParticlesConfig::setOpacity(m_opacity.slider->value() / 100.0);
    FluctusParticlesConfig::setWind(static_cast<double>(m_wind.slider->value()));
    FluctusParticlesConfig::setTurbulence(m_turbulence.slider->value() / 100.0);
    FluctusParticlesConfig::setSpawnTopFraction(m_spawnTopPct.slider->value() / 100.0);
    FluctusParticlesConfig::setMaxSnowHeight(static_cast<double>(m_maxHeight.slider->value()));
    FluctusParticlesConfig::setAccumulationRate(m_accumRate.slider->value() / 100.0);
    FluctusParticlesConfig::setMeltSpeed(m_meltSpeed.slider->value() / 100.0);

    const int layerMode = m_layerCombo->currentData().toInt();
    FluctusParticlesConfig::setBackgroundLayer(layerMode != static_cast<int>(RenderLayerMode::OverOnly));
    FluctusParticlesConfig::setForegroundLayer(layerMode != static_cast<int>(RenderLayerMode::BehindOnly));

    FluctusParticlesConfig::setPauseOnFullscreen(m_pauseFullscreen->isChecked());
    FluctusParticlesConfig::setAccumulateWindows(m_accumWindows->isChecked());
    FluctusParticlesConfig::setAccumulatePanels(m_accumPanels->isChecked());
    FluctusParticlesConfig::setAccumulatePlasmoids(m_accumPlasmoids->isChecked());
    FluctusParticlesConfig::setAccumulateScreenBottom(m_accumBottom->isChecked());
    FluctusParticlesConfig::setScreenBottomInFront(m_bottomInFront->isChecked());
    FluctusParticlesConfig::setSlideOffWidgets(m_slideOffWidgets->isChecked());
    FluctusParticlesConfig::setCursorInteraction(m_cursorInteraction->isChecked());
    FluctusParticlesConfig::setCursorRadius(static_cast<double>(m_cursorRadius.slider->value()));
    FluctusParticlesConfig::setIgnoredElements(collectIgnoredEntries());
    FluctusParticlesConfig::self()->save();

    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"),
        QStringLiteral("reconfigureEffect"));
    message << QString(protocol::kEffectId);
    QDBusConnection::sessionBus().asyncCall(message);

    setNeedsSave(false);
    setRepresentsDefaults(matchesDefaults());
}

} // namespace fluctus::particles

using fluctus::particles::ParticlesEffectConfig;
K_PLUGIN_CLASS(ParticlesEffectConfig)

#include "particlesconfig.moc"
