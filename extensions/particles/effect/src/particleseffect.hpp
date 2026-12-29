// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fluctus Particles: ultra-thin KWin 6.8 effect stub (GPL-3.0-or-later).
// Collects visible windows/panels/plasmoids and delegates all simulation, occlusion, heightfields
// and zero-copy OpenGL rendering to the Apache-2.0 Rust `particles` crate.
#pragma once

#include "particlesservice.hpp"

#include <particles.h>

#include "core/rect.h"
#include "core/region.h"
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

/// What the effect remembers about a window, so nothing string-heavy runs per frame.
struct WindowInfo {
    std::uint64_t id{0};
    QString ignoreKey;
    /// Screenshot tools, menus, notifications and the like: never touched by snow.
    bool overlay{false};
    KWin::RectF geometry;
    std::chrono::steady_clock::time_point movedAt{};
    /// Position in this frame's stacking order.
    std::size_t stackIndex{0};
};

struct OutputState {
    KWin::Rect geometry;
    std::uint64_t bottomId{0};
    /// A fullscreen app owns this output: nothing is drawn, simulated or repainted here.
    bool covered{false};
    /// Snow fades in over this after the output was covered or the effect paused.
    float fade{0.0F};
    std::chrono::steady_clock::time_point fadedAt{};
    /// Logical area snow can currently change.
    KWin::Region damage;
};

/// A snowcap waiting for its window's turn in the paint order.
struct PendingCap {
    std::size_t stackIndex{0};
    std::uint64_t id{0};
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
    void syncPlasmaOutputWorkAreas();
    [[nodiscard]] std::vector<OutputWorkArea> plasmaOutputWorkAreas() const;
    void schedulePlasmaConfigReload();
    void setPickModeActive(bool active);
    WindowInfo &windowInfo(KWin::EffectWindow *w);
    void updateWindows(std::chrono::steady_clock::time_point now);
    void updateOutputs();
    void buildFrameColliders();
    /// Works out what has to be repainted on `out` for the snow to move, and which caps to draw.
    void updateDamage(OutputState &out, std::chrono::steady_clock::time_point now);
    [[nodiscard]] KWin::Region opaqueRegion(KWin::EffectWindow *w, const WindowInfo &info,
        std::chrono::steady_clock::time_point now) const;
    [[nodiscard]] bool snowVisible() const;
    void drawDesktopLayer(const FpRenderTarget &target);
    void drawCapsBelow(std::size_t stackIndex, const FpRenderTarget &target);
    [[nodiscard]] float computeSpawnBaseY() const;
    [[nodiscard]] bool shouldPauseGlobal() const;
    [[nodiscard]] static bool isTopEdgePanel(const KWin::EffectWindow *w, const QRectF &geo);
    [[nodiscard]] static QRectF windowColliderRect(const KWin::EffectWindow *w);
    [[nodiscard]] FpRenderTarget makeRenderTarget(const KWin::RenderTarget &renderTarget,
        const KWin::RenderViewport &viewport) const;
    [[nodiscard]] static std::uint64_t windowColliderId(const KWin::EffectWindow *w);
    [[nodiscard]] static QString windowIgnoreKey(const KWin::EffectWindow *w);
    [[nodiscard]] static QString windowDisplayLabel(const KWin::EffectWindow *w);

    ParticlesService m_service;
    FpEngine *m_engine{nullptr};
    FpGlRenderer *m_renderer{nullptr};
    bool m_glInitFailed{false};

    std::vector<FpCollider> m_scratchColliders;
    std::vector<FpRect> m_frozen;
    std::unordered_map<const KWin::EffectWindow *, WindowInfo> m_windows;
    std::unordered_map<const KWin::LogicalOutput *, OutputState> m_outputs;
    /// The output being painted right now; null for screencasts of a free region.
    const KWin::LogicalOutput *m_paintedScreen{nullptr};
    OutputState m_regionState;
    OutputState *m_painted{nullptr};
    std::vector<FpClipRect> m_clip;
    bool m_clipped{false};
    std::vector<PendingCap> m_caps;
    std::size_t m_nextCap{0};
    QFileSystemWatcher m_plasmaConfigWatcher;
    QTimer m_plasmaReloadDebounce;
    QString m_plasmaConfigPath;
    std::vector<OutputWorkArea> m_plasmaOutputAreas;

    std::chrono::steady_clock::time_point m_lastFrame{};
    QPointF m_cursorPos;
    bool m_cursorValid{false};
    bool m_paused{false};
    bool m_inPaintScreen{false};
    bool m_desktopLayerDrawn{false};
    bool m_pickActive{false};
    bool m_keyboardGrabbed{false};
    bool m_syncingConfig{false};
};

} // namespace fluctus::particles
