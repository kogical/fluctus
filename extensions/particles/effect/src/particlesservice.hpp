// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// com.kogical.Fluctus.Particles1 D-Bus service exported from inside KWin. Pure Qt + Rust FFI
// types (no KWin dependency), so it is unit-tested headlessly in test_particles_logic.
#pragma once

#include <particles.h>

#include <QDBusContext>
#include <QMap>
#include <QObject>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <memory>
#include <vector>

class QDBusServiceWatcher;

namespace fluctus::particles {

/// Logical geometry of one output's desktop work area (below top panels, right of left panels).
struct OutputWorkArea {
    int screenIndex{0};
    QSize screenSize;
    QPointF workAreaOrigin;

    bool operator==(const OutputWorkArea &) const = default;
};

/// One desktop plasmoid collider (either live over D-Bus or auto-discovered from Plasma's config).
struct PlasmoidCollider {
    QString key;          ///< stable ignore key, e.g. "plasmoid:42"
    QString label;        ///< human-readable name for the ignore list
    std::uint64_t id{0};  ///< stable 64-bit hash of `key`
    float x{0.0F};
    float y{0.0F};
    float width{0.0F};
    float height{0.0F};
    float radius{0.0F};
    bool hasBackground{true};
    bool glass{false};    ///< see-through card that blurs what's behind it
};

/// Pure parser for Plasma's `plasma-org.kde.plasma.desktop-appletsrc` so desktop widgets collide
/// with snow out-of-the-box even when the companion Fluctus Particles applet isn't placed.
[[nodiscard]] std::vector<PlasmoidCollider> parsePlasmaAppletsConfig(
    const QString &iniContent,
    const std::vector<OutputWorkArea> &outputs,
    const QString &activeActivityId = {});

class ParticlesService : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.kogical.Fluctus.Particles1")

public:
    explicit ParticlesService(QObject *parent = nullptr);
    ~ParticlesService() override;

    ParticlesService(const ParticlesService &) = delete;
    ParticlesService &operator=(const ParticlesService &) = delete;
    ParticlesService(ParticlesService &&) = delete;
    ParticlesService &operator=(ParticlesService &&) = delete;

    bool start();
    void stop();

    [[nodiscard]] const FpConfig &config() const { return m_config; }
    void setConfig(const FpConfig &config, bool emitSignal = true);

    [[nodiscard]] bool pauseOnFullscreen() const { return m_pauseOnFullscreen; }
    void setPauseOnFullscreen(bool pause) { m_pauseOnFullscreen = pause; }

    [[nodiscard]] bool pickMode() const { return m_pickMode; }
    void setPickMode(bool active);

    [[nodiscard]] const std::vector<PlasmoidCollider> &plasmoids() const {
        return !m_livePlasmoids.empty() ? m_livePlasmoids : m_configPlasmoids;
    }
    [[nodiscard]] bool hasLivePlasmoids() const { return !m_livePlasmoids.empty(); }
    void setConfigPlasmoids(std::vector<PlasmoidCollider> colliders);
    [[nodiscard]] const QMap<QString, QString> &ignored() const { return m_ignored; }
    [[nodiscard]] bool isIgnored(const QString &key) const;

    /// Loads or serializes the ignore list for KConfig persistence (`"key\tlabel"`).
    void loadIgnoredEntries(const QStringList &entries);
    [[nodiscard]] QStringList serializeIgnoredEntries() const;

    /// Toggles `key` in the ignore set (used by the click-to-ignore picker). Returns new ignored state.
    bool toggleIgnored(const QString &key, const QString &label);

    /// Helper for tests: update plasmoids directly without D-Bus context.
    void setPlasmoidsDirect(const QVariantList &colliders);

public Q_SLOTS:
    QVariantMap GetState();
    void SetConfig(const QVariantMap &params);
    void SetPlasmoidColliders(const QVariantList &colliders);
    void StartIgnorePicker();
    void CancelIgnorePicker();
    void AddIgnored(const QString &key, const QString &label);
    void RemoveIgnored(const QString &key);
    void ClearIgnored();
    void ClearSnow();

Q_SIGNALS:
    // Exported on D-Bus
    void StateChanged(const QVariantMap &state);
    void PickModeChanged(bool active);
    void ElementIgnored(const QString &key, const QString &label, bool ignored);

    // Internal hooks for ParticlesEffect (never exported as D-Bus methods)
    void configUpdated();
    void plasmoidsUpdated();
    void pickModeRequested(bool active);
    void ignoredUpdated(const QString &key, bool ignored);
    void clearSnowRequested();

private:
    void emitState();
    void dropPlasmoidOwner(const QString &owner);
    [[nodiscard]] QString caller() const;

    FpConfig m_config{fp_config_default()};
    bool m_pauseOnFullscreen{true};
    bool m_pickMode{false};
    std::vector<PlasmoidCollider> m_livePlasmoids;
    std::vector<PlasmoidCollider> m_configPlasmoids;
    QString m_plasmoidOwner;
    QMap<QString, QString> m_ignored;
    std::unique_ptr<QDBusServiceWatcher> m_ownerWatcher;
    bool m_exported{false};
    bool m_serviceRegistered{false};
};

} // namespace fluctus::particles
