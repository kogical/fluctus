// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <KCModule>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QWidget;

namespace fluctus::particles {

class ParticlesEffectConfig : public KCModule {
    Q_OBJECT

public:
    explicit ParticlesEffectConfig(QObject *parent, const KPluginMetaData &data);

    void load() override;
    void save() override;
    void defaults() override;

private Q_SLOTS:
    void onElementIgnoredLive(const QString &key, const QString &label, bool ignored);

private:
    struct SliderControl {
        QSlider *slider{nullptr};
        QLabel *valueLabel{nullptr};
        std::function<QString(int)> format;
    };

    SliderControl addSliderRow(
        QFormLayout *form,
        const QString &label,
        int min,
        int max,
        int pageStep,
        std::function<QString(int)> format,
        const QString &tooltip = QString());

    void setSliderValue(SliderControl &control, int value);
    void populateIgnoredList(const QStringList &entries);
    [[nodiscard]] QStringList collectIgnoredEntries() const;
    void updateIgnoredButtons();
    void updateSnowEnabledState();
    void updateCursorEnabledState();
    void syncMoodSelection();
    void applyMoodPreset(int presetIndex);
    void markChanged();
    [[nodiscard]] bool matchesDefaults() const;

    // Snow tab
    QCheckBox *m_snowEnabled{nullptr};
    QWidget *m_snowContent{nullptr};
    QButtonGroup *m_moodGroup{nullptr};

    SliderControl m_intensity;      // 10..250 -> 0.10..2.50
    SliderControl m_minFlakeSize;   // 8..80   -> 0.8..8.0 px
    SliderControl m_maxFlakeSize;   // 15..140 -> 1.5..14.0 px
    SliderControl m_fallSpeed;      // 25..250 -> 0.25..2.50x
    SliderControl m_opacity;        // 10..100 -> 10%..100%
    SliderControl m_wind;           // -180..180 px/s
    SliderControl m_turbulence;     // 0..250  -> 0%..250%
    SliderControl m_spawnTopPct;    // 0..75   -> 0%..75%
    SliderControl m_maxHeight;      // 4..36 px
    SliderControl m_accumRate;      // 20..300 -> 0.20..3.00x
    SliderControl m_meltSpeed;      // 0..200  -> 0.00..2.00 px/s

    // General tab
    QComboBox *m_layerCombo{nullptr};
    QCheckBox *m_pauseFullscreen{nullptr};
    QCheckBox *m_accumWindows{nullptr};
    QCheckBox *m_accumPanels{nullptr};
    QCheckBox *m_accumPlasmoids{nullptr};
    QCheckBox *m_accumBottom{nullptr};
    QCheckBox *m_bottomInFront{nullptr};
    QCheckBox *m_slideOffWidgets{nullptr};
    QCheckBox *m_cursorInteraction{nullptr};
    SliderControl m_cursorRadius;   // 6..48 px
    QWidget *m_cursorRadiusRow{nullptr};

    QListWidget *m_ignoredList{nullptr};
    QPushButton *m_restoreBtn{nullptr};
    QPushButton *m_restoreAllBtn{nullptr};

    bool m_updating{false};
};

} // namespace fluctus::particles
