// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fluctus Glass: draws Liquid Glass (real refraction of what is behind) for surfaces that
// request it over com.kogical.Fluctus.Glass1, or for every blur request in global mode.
//
// Chain position 19 runs before KWin's Blur effect (20): the clean backdrop is captured and the
// glass drawn first, then the window is passed on flagged PAINT_WINDOW_TRANSFORMED, which makes
// stock blur (and kwin-effects-glass) skip that one window. No double blur, no frame of plain blur,
// and every other window keeps stock blur. See glass/README.md for the full design.
#pragma once

#include "glassservice.hpp"
#include "material.hpp"

#include <liquidglass.h>

#include "core/colorspace.h"
#include "core/region.h"
#include "effect/effect.h"
#include "opengl/glvertexbuffer.h"

#include <KConfigWatcher>

#include <QPointer>
#include <QUuid>

#include <chrono>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace KWin {
class BackgroundEffectItem;
class EffectWindow;
class GLFramebuffer;
class GLShader;
class GLTexture;
class GLVertexBuffer;
class RenderView;
} // namespace KWin

namespace fluctus::glass {

/// Dual Kawase levels 1..n (level 0 is the shared capture).
struct BlurChain {
    std::vector<std::unique_ptr<KWin::GLTexture>> textures;
    std::vector<std::unique_ptr<KWin::GLFramebuffer>> framebuffers;
};

/// Per render view (output): the sharp backdrop capture, cached between frames like KWin's blur,
/// plus the stock-strength blur chain for plain blur regions (Liquid Glass blur textures are
/// cached inside the Rust `LgGlRenderer`).
///
/// The capture is registered to screen coordinates (`captureRect`) and only re-allocated when the
/// area the shaders need leaves it, so a growing dock pill or a moving window does not reallocate
/// textures every frame, and the cached pixels never shift relative to the screen.
struct RenderData {
    std::unique_ptr<KWin::GLTexture> capture;
    std::unique_ptr<KWin::GLFramebuffer> captureFramebuffer;
    KWin::Rect captureRect;                          ///< logical screen rect held by `capture`
    KWin::Rect lastNeeded;                           ///< part of it the shaders sampled last frame
    BlurChain plain;
    std::chrono::steady_clock::time_point lastUsed{}; ///< freed after a few idle seconds
};

/// One glass shape of a window, resolved for rendering (window-local logical px).
struct ResolvedShape {
    QRectF rect;
    qreal radius{0};
    Material material;
};

struct WindowState {
    // Inputs (window-local logical px, as KWin's Blur effect computes them).
    std::optional<KWin::RegionF> content;
    std::optional<KWin::RegionF> frame;
    bool forced{false};   ///< global-mode "force glass" window class
    bool global{false};   ///< eligible for global-mode glass
    bool takeOver{false}; ///< a request disabled the backdrop effect somewhere (mode "none")

    // Derived
    std::vector<ResolvedShape> shapes;
    std::vector<QRectF> plainRects;   ///< blur region left to plain frosted blur
    QRectF effectBounds;              ///< draw extent (+ in-window capture), window-local, clamped to the window
    QRectF sampleBounds;              ///< everything the shaders may sample, window-local, unclamped
    std::unique_ptr<KWin::BackgroundEffectItem> item;
    std::unordered_map<KWin::RenderView *, RenderData> render;

    // Renderer materials for `shapes`, converted to the color space they were last drawn in.
    std::shared_ptr<KWin::ColorDescription> lgSpace;
    std::vector<LgMaterial> lgMaterials;

    // Pointer
    QPointF pointer;           ///< window-local logical px
    qreal pointerStrength{0};
    qreal pointerTarget{0};

    // Animated optical effects stepped via crates/liquidglass FFI (0% idle CPU when inactive)
    LgEffectsState effects{lg_effects_default()};
    bool shimmerActive{false};
    float shimmerPeriodSeconds{2.4F};
    float rippleDurationSeconds{2.5F};
    int lastRippleSeq{0};
    bool effectsAnimating{false};
};

class GlassEffect : public KWin::Effect {
    Q_OBJECT

public:
    GlassEffect();
    ~GlassEffect() override;

    GlassEffect(const GlassEffect &) = delete;
    GlassEffect &operator=(const GlassEffect &) = delete;
    GlassEffect(GlassEffect &&) = delete;
    GlassEffect &operator=(GlassEffect &&) = delete;

    static bool supported();
    static bool enabledByDefault();

    void reconfigure(ReconfigureFlags flags) override;
    void prePaintScreen(KWin::ScreenPrePaintData &data) override;
    bool paintScreen(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, int mask,
        const KWin::Region &deviceRegion, KWin::LogicalOutput *screen) override;
    void postPaintScreen() override;
    bool drawWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport,
        KWin::EffectWindow *w, int mask, const KWin::Region &deviceRegion, KWin::WindowPaintData &data) override;

    bool isActive() const override;
    bool blocksDirectScanout() const override;
    bool provides(Feature feature) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    QString debug(const QString &parameter) const override;

    int requestedEffectChainPosition() const override {
        return 19;
    }

private:
    struct Shaders;

    void loadShaders();
    void slotWindowAdded(KWin::EffectWindow *w);
    void slotWindowDeleted(KWin::EffectWindow *w);
    void slotViewRemoved(KWin::RenderView *view);
    /// Follows the stock Blur effect so its unloading cannot withdraw our blur capability.
    void trackStockBlur();
    void slotMouseChanged(const QPointF &pos);
    /// Another window moved or closed: repaint glass whose refraction samples where it is.
    void backdropChanged(KWin::EffectWindow *other, const QRectF &extraArea = {});
    /// After a frame: repaint glass whose sampling margin (outside its own window) intersects
    /// what other, damaged windows actually repainted in it.
    void refreshBackdrops(const KWin::RenderViewport &viewport, const KWin::Region &deviceRegion);
    /// Drops capture textures of windows that have not been drawn for a while.
    void releaseIdleRenderData();
    void onRegistrationChanged(const QString &handle);

    /// Re-reads the blur region of `w` and recomputes its shapes.
    void updateWindow(KWin::EffectWindow *w);
    void rebuildShapes(KWin::EffectWindow *w, WindowState &state);
    void resolveRegistrations();
    void releaseWindow(KWin::EffectWindow *w);
    void repaintShapes(KWin::EffectWindow *w, const WindowState &state);

    [[nodiscard]] bool globallyEligible(const KWin::EffectWindow *w) const;
    [[nodiscard]] bool forcedClass(const KWin::EffectWindow *w) const;
    [[nodiscard]] KWin::RegionF blurRegion(const KWin::EffectWindow *w, const WindowState &state) const;
    [[nodiscard]] qreal globalRadius(const KWin::EffectWindow *w, const Island &island) const;
    [[nodiscard]] bool shouldRender(const KWin::EffectWindow *w, int mask, const KWin::WindowPaintData &data) const;
    [[nodiscard]] int scoreCandidate(const KWin::EffectWindow *w, const Registration &reg) const;
    /// Another request on window `id` draws the same piece of glass as `reg`.
    [[nodiscard]] bool contested(const QUuid &id, const Registration &reg) const;

    bool render(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport,
        KWin::EffectWindow *w, WindowState &state, const KWin::Region &deviceRegion, KWin::WindowPaintData &data);
    /// Makes `data.capture` hold `rect` (logical) at `size` (device px), keeping the pixels of the
    /// previous capture that still overlap. Returns the part of `rect` with no cached pixels.
    bool ensureCapture(RenderData &data, const KWin::Rect &rect, const KWin::Rect &scaledRect, unsigned int format,
        KWin::Region &uncached);
    bool ensureChain(BlurChain &chain, const QSize &size, std::size_t iterations, unsigned int format);
    void runDualKawase(RenderData &data, BlurChain &chain, KWin::GLVertexBuffer *vbo, float offset);

    std::unique_ptr<Shaders> m_shaders;
    LgGlRenderer *m_rustRenderer{nullptr};
    std::vector<LgShape> m_scratchShapes;
    std::vector<LgRect> m_scratchClips;
    std::vector<KWin::RectF> m_scratchDeviceClips;
    std::vector<KWin::GLVertex2D> m_scratchVertices;
    // Windows damaged since each view last checked them (refreshBackdrops()).
    std::unordered_map<KWin::EffectWindow *, quint64> m_damagedWindows;
    std::unordered_map<KWin::RenderView *, quint64> m_viewDamageSerial;
    quint64 m_damageSerial{0};
    std::chrono::steady_clock::time_point m_lastIdleSweep{};
    // Why the glass was repainted, for `debug("stats")` (counts since the last read).
    struct Stats {
        quint64 frames{0};      ///< paintScreen() calls
        quint64 renders{0};     ///< glass passes actually drawn
        quint64 pointer{0};     ///< repaints from pointer moves
        quint64 fade{0};        ///< repaints from the pointer fade animation
        quint64 margin{0};      ///< repaints from damage in the refraction margin
        quint64 backdrop{0};    ///< repaints from backdropChanged()
        quint64 stale{0};       ///< repaints of capture area the cache could not vouch for
        quint64 update{0};      ///< repaints from window/shape updates
    };
    mutable Stats m_stats;
    mutable std::chrono::steady_clock::time_point m_statsSince{std::chrono::steady_clock::now()};
    GlassService m_service;
    Material m_globalMaterial;
    std::unordered_map<KWin::EffectWindow *, WindowState> m_windows;
    std::unordered_map<KWin::EffectWindow *, std::vector<QMetaObject::Connection>> m_windowConnections;
    KWin::RenderView *m_currentView{nullptr};
    KWin::Region m_frameDamage;   ///< device region repainted this frame (valid backdrop pixels)
    std::chrono::steady_clock::time_point m_lastFrame{};
    QMetaObject::Connection m_mouseConnection;
    QPointer<KWin::Effect> m_stockBlur;
    KConfigWatcher::Ptr m_pluginsWatcher;
    QStringList m_excludedClasses;
    QStringList m_forcedClasses;
    int m_windowRadius{-1};
    int m_menuRadius{-1};
    int m_panelRadius{-1};
    int m_plainStrength{10};
    qreal m_plainSaturation{1.0};
    bool m_globalMode{false};
    bool m_globalWindows{true};
    bool m_globalDecorations{true};
    bool m_globalMenus{true};
    bool m_globalPanels{true};
    bool m_globalNotifications{true};
    bool m_pointerEffects{true};
    bool m_pointerEffectsOnWindows{false}; ///< global mode: pointer response on app windows too
    bool m_advertisedBlur{false};
    bool m_valid{false};
};

} // namespace fluctus::glass
