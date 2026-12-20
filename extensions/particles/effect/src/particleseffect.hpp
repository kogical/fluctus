// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fluctus Particles: ultra-thin KWin 6.8 effect stub (GPL-3.0-or-later).
// Collects visible windows/panels/plasmoids and delegates all simulation, occlusion, heightfields
// and zero-copy OpenGL rendering to the Apache-2.0 Rust `particles` crate.
#pragma once

#include "particlesservice.hpp"

#include <particles.h>

#include "effect/effect.h"

#include <QFileSystemWatcher>
#include <QPointF>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace KWin {
class EffectWindow;
class LogicalOutput;
struct PointerButtonEvent;
struct PointerMotionEvent;
class RenderTarget;
class RenderViewport;
} // namespace KWin

namespace fluctus::particles {

/// Mapping from a Rust 64-bit collider ID back to its persistent ignore key and display label.
struct ColliderMeta {
    QString ignoreKey;
    QString label;
};

class ParticlesEffect : public KWin::Effect {
    Q_OBJECT

public:
    ParticlesEffect();
    ~ParticlesEffect() override;

    ParticlesEffect(const ParticlesEffect &) = delete;
    ParticlesEffect &operator=(const ParticlesEffect &) = delete;
    ParticlesEffect(ParticlesEffect &&) = delete;
    ParticlesEffect &operator=(ParticlesEffect &&) = delete;

    static bool supported();
    static bool enabledByDefault();

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(KWin::ScreenPrePaintData &data) override;
    bool paintScreen(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport,
        int mask, const KWin::Region &deviceRegion, KWin::LogicalOutput *screen) override;
    bool drawWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport,
        KWin::EffectWindow *w, int mask, const KWin::Region &deviceRegion, KWin::WindowPaintData &data) override;
    void postPaintScreen() override;

    void pointerMotion(KWin::PointerMotionEvent *event) override;
    void pointerButton(KWin::PointerButtonEvent *event) override;
    void grabbedKeyboardEvent(QKeyEvent *e) override;

    bool isActive() const override;
    bool blocksDirectScanout() const override;
    QString debug(const QString &parameter) const override;

    int requestedEffectChainPosition() const override {
        return 75;
    }

private:
    bool ensureGlRenderer();
    void loadConfig();
    void saveConfig();
    void reloadPlasmaConfigPlasmoids();
    void schedulePlasmaConfigReload();
    void setPickModeActive(bool active);
    void buildFrameColliders();
    [[nodiscard]] float computeSpawnBaseY() const;
    [[nodiscard]] bool shouldPauseGlobal() const;
    [[nodiscard]] bool isOutputCoveredByFullscreen(const KWin::LogicalOutput *screen) const;
    [[nodiscard]] static bool isTopEdgePanel(const KWin::EffectWindow *w, const QRectF &geo);
    [[nodiscard]] static QRectF windowColliderRect(const KWin::EffectWindow *w);
    [[nodiscard]] static FpRenderTarget makeRenderTarget(const KWin::RenderTarget &renderTarget,
        const KWin::RenderViewport &viewport);
    [[nodiscard]] static std::uint64_t windowColliderId(const KWin::EffectWindow *w);
    [[nodiscard]] static QString windowIgnoreKey(const KWin::EffectWindow *w);
    [[nodiscard]] static QString windowDisplayLabel(const KWin::EffectWindow *w);

    ParticlesService m_service;
    FpEngine *m_engine{nullptr};
    FpGlRenderer *m_renderer{nullptr};
    bool m_glInitFailed{false};

    std::vector<FpCollider> m_scratchColliders;
    std::unordered_map<std::uint64_t, ColliderMeta> m_colliderMeta;
    QFileSystemWatcher m_plasmaConfigWatcher;
    QTimer m_plasmaReloadDebounce;
    QString m_plasmaConfigPath;

    std::chrono::steady_clock::time_point m_lastFrame{};
    QPointF m_cursorPos;
    bool m_cursorValid{false};
    bool m_paused{false};
    bool m_frameUploaded{false};
    bool m_desktopLayerDrawn{false};
    bool m_pickActive{false};
    bool m_keyboardGrabbed{false};
    bool m_syncingConfig{false};
};

} // namespace fluctus::particles
