// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "particleseffect.hpp"

#include "fluctusparticlesconfig.h"

#include "FluctusParticles/ParticlesProtocol.hpp"

#include "core/colorspace.h"
#include "core/output.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"
#include "effect/effectwindow.h"
#include "input_event.h"
#include "scene/borderradius.h"
#include "wayland/surface.h"
#include "window.h"
#include "workspace.h"

#include <epoxy/egl.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QRectF>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <string_view>

Q_LOGGING_CATEGORY(FLUCTUS_PARTICLES, "fluctus.particles", QtWarningMsg)

namespace fluctus::particles {

using namespace KWin;

namespace {

const void *glProcAddress(const char *name, void *) {
    // EGL hands out function pointers; the C ABI wants them as data pointers.
    return reinterpret_cast<const void *>(eglGetProcAddress(name)); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

std::uint64_t hashQString(const QString &s) {
    const QByteArray utf8 = s.toUtf8();
    return protocol::stableColliderId(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

bool isScreenshotOrOverlayWindow(const EffectWindow *w) {
    if (!w) {
        return true;
    }
    if (w->isPopupWindow() || w->isOnScreenDisplay() || w->isNotification() || w->isTooltip()) {
        return true;
    }
    const QString cls = w->windowClass().toLower();
    return cls.contains(QLatin1String("spectacle"))
        || cls.contains(QLatin1String("flameshot"))
        || cls.contains(QLatin1String("ksnip"))
        || cls.contains(QLatin1String("kscreenshot"));
}

bool isEligibleWindow(const EffectWindow *w) {
    if (!w || w->isDeleted() || w->isMinimized() || !w->isOnCurrentDesktop() || !w->isOnCurrentActivity()) {
        return false;
    }
    if (w->isDesktop() || w->isFullScreen() || w->isSplash() || w->isTooltip() || w->isPopupMenu()
        || w->isDropdownMenu() || w->isMenu() || w->isOnScreenDisplay() || isScreenshotOrOverlayWindow(w)) {
        return false;
    }
    if (w->opacity() <= 0.05) {
        return false;
    }
    const RectF geo = w->frameGeometry();
    return geo.width() >= 24.0 && geo.height() >= 16.0;
}

float windowCornerRadius(const EffectWindow *w) {
    if (!w) {
        return 6.0F;
    }
    // For docks and floating panels (like Fluctus Dock), derive the actual pill corner radius
    // directly from the topmost scanline inset of the Wayland blur region.
    if (w->isDock()) {
        if (const SurfaceInterface *surface = w->surface(); surface && !surface->blurRegion().isEmpty()) {
            const RegionF blur = surface->blurRegion();
            const RectF bounds = blur.boundingRect();
            qreal topWidth = bounds.width();
            for (const RectF &r : blur.rects()) {
                if (std::abs(r.top() - bounds.top()) < 1.0) {
                    topWidth = std::min(topWidth, r.width());
                }
            }
            const auto inferred = static_cast<float>(bounds.width() - topWidth) * 0.5F;
            if (inferred >= 2.0F) {
                return std::clamp(inferred, 2.0F, static_cast<float>(bounds.height()) * 0.5F);
            }
        }
    }
    if (w->window()) {
        const BorderRadius border = w->window()->borderRadius();
        if (!border.isNull()) {
            return static_cast<float>(std::max(border.topLeft(), border.topRight()));
        }
    }
    return w->isDock() ? 12.0F : 6.0F;
}

} // namespace

ParticlesEffect::ParticlesEffect()
    : m_engine(fp_engine_new(nullptr)) {
    loadConfig();
    if (m_engine) {
        fp_engine_set_config(m_engine, &m_service.config());
    }

    connect(&m_service, &ParticlesService::configUpdated, this, [this]() {
        if (m_engine) {
            fp_engine_set_config(m_engine, &m_service.config());
        }
        saveConfig();
        effects->addRepaintFull();
    });
    connect(&m_service, &ParticlesService::plasmoidsUpdated, this, [this]() {
        effects->addRepaintFull();
    });
    connect(&m_service, &ParticlesService::pickModeRequested, this, &ParticlesEffect::setPickModeActive);
    connect(&m_service, &ParticlesService::ignoredUpdated, this, [this](const QString &key, bool ignored) {
        saveConfig();
        if (ignored && m_engine) {
            for (const auto &[id, meta] : m_colliderMeta) {
                if (meta.ignoreKey == key) {
                    fp_engine_burst_collider(m_engine, id);
                }
            }
        }
        effects->addRepaintFull();
    });
    connect(&m_service, &ParticlesService::clearSnowRequested, this, [this]() {
        if (m_engine) {
            fp_engine_clear_accumulation(m_engine);
            effects->addRepaintFull();
        }
    });

    connect(effects, &EffectsHandler::mouseChanged, this,
        [this](const QPointF &pos, const QPointF &, Qt::MouseButtons, Qt::MouseButtons, Qt::KeyboardModifiers, Qt::KeyboardModifiers) {
            m_cursorPos = pos;
            m_cursorValid = true;
            if (m_pickActive) {
                effects->addRepaintFull();
            }
        });

    // Wake the compositor loop immediately when leaving fullscreen, unlocking, or switching windows.
    auto wake = [this]() {
        effects->addRepaintFull();
    };
    connect(effects, &EffectsHandler::windowActivated, this, wake);
    connect(effects, &EffectsHandler::windowAdded, this, wake);
    connect(effects, &EffectsHandler::windowDeleted, this, wake);
    connect(effects, &EffectsHandler::desktopChanged, this, wake);
    connect(effects, &EffectsHandler::activeFullScreenEffectChanged, this, wake);
    connect(effects, &EffectsHandler::screenLockingChanged, this, wake);
    connect(effects, &EffectsHandler::screenAdded, this, [this]() {
        schedulePlasmaConfigReload();
        effects->addRepaintFull();
    });
    connect(effects, &EffectsHandler::screenRemoved, this, [this]() {
        schedulePlasmaConfigReload();
        effects->addRepaintFull();
    });
    if (Workspace *ws = Workspace::self()) {
        connect(ws, &Workspace::outputOrderChanged, this, [this]() {
            schedulePlasmaConfigReload();
            effects->addRepaintFull();
        });
    }
    connect(effects, &EffectsHandler::currentActivityChanged, this, [this]() {
        schedulePlasmaConfigReload();
        effects->addRepaintFull();
    });

    // Auto-discover desktop plasmoids directly from Plasma's config (so desktop widgets collide
    // even if the companion Fluctus Particles widget isn't placed on a panel).
    m_plasmaReloadDebounce.setSingleShot(true);
    m_plasmaReloadDebounce.setInterval(250);
    connect(&m_plasmaReloadDebounce, &QTimer::timeout, this, &ParticlesEffect::reloadPlasmaConfigPlasmoids);

    const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (!cfgDir.isEmpty()) {
        m_plasmaConfigPath = QDir(cfgDir).filePath(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"));
        // Watch the config directory too because KConfig saves atomically via rename.
        m_plasmaConfigWatcher.addPath(cfgDir);
        if (QFileInfo::exists(m_plasmaConfigPath)) {
            m_plasmaConfigWatcher.addPath(m_plasmaConfigPath);
        }
        connect(&m_plasmaConfigWatcher, &QFileSystemWatcher::fileChanged, this, [this]() {
            if (QFileInfo::exists(m_plasmaConfigPath) && !m_plasmaConfigWatcher.files().contains(m_plasmaConfigPath)) {
                m_plasmaConfigWatcher.addPath(m_plasmaConfigPath);
            }
            schedulePlasmaConfigReload();
        });
        connect(&m_plasmaConfigWatcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
            if (QFileInfo::exists(m_plasmaConfigPath) && !m_plasmaConfigWatcher.files().contains(m_plasmaConfigPath)) {
                m_plasmaConfigWatcher.addPath(m_plasmaConfigPath);
            }
            schedulePlasmaConfigReload();
        });
        reloadPlasmaConfigPlasmoids();
    }

    m_service.start();
    effects->addRepaintFull();
}

ParticlesEffect::~ParticlesEffect() {
    setPickModeActive(false);
    m_service.stop();
    if (m_renderer) {
        effects->makeOpenGLContextCurrent();
        fp_gl_renderer_destroy(m_renderer);
        m_renderer = nullptr;
    }
    if (m_engine) {
        fp_engine_destroy(m_engine);
        m_engine = nullptr;
    }
}

bool ParticlesEffect::supported() {
    return effects->isOpenGLCompositing();
}

bool ParticlesEffect::enabledByDefault() {
    return false;
}

void ParticlesEffect::reconfigure(ReconfigureFlags) {
    loadConfig();
    if (m_engine) {
        fp_engine_set_config(m_engine, &m_service.config());
    }
    effects->addRepaintFull();
}

void ParticlesEffect::loadConfig() {
    m_syncingConfig = true;
    FluctusParticlesConfig::self()->read();
    FpConfig cfg = fp_config_default();
    cfg.enabled = FluctusParticlesConfig::enabled() ? 1 : 0;
    cfg.intensity = static_cast<float>(FluctusParticlesConfig::intensity());
    cfg.wind = static_cast<float>(FluctusParticlesConfig::wind());
    cfg.max_snow_height = static_cast<float>(FluctusParticlesConfig::maxSnowHeight());
    cfg.accumulation_rate = static_cast<float>(FluctusParticlesConfig::accumulationRate());
    cfg.opacity = static_cast<float>(FluctusParticlesConfig::opacity());
    cfg.spawn_top_fraction = static_cast<float>(FluctusParticlesConfig::spawnTopFraction());
    cfg.min_flake_size = static_cast<float>(FluctusParticlesConfig::minFlakeSize());
    cfg.max_flake_size = static_cast<float>(FluctusParticlesConfig::maxFlakeSize());
    cfg.fall_speed = static_cast<float>(FluctusParticlesConfig::fallSpeed());
    cfg.turbulence = static_cast<float>(FluctusParticlesConfig::turbulence());
    cfg.cursor_radius = static_cast<float>(FluctusParticlesConfig::cursorRadius());
    cfg.melt_speed = static_cast<float>(FluctusParticlesConfig::meltSpeed());
    cfg.accumulate_windows = FluctusParticlesConfig::accumulateWindows() ? 1 : 0;
    cfg.accumulate_panels = FluctusParticlesConfig::accumulatePanels() ? 1 : 0;
    cfg.accumulate_plasmoids = FluctusParticlesConfig::accumulatePlasmoids() ? 1 : 0;
    cfg.accumulate_screen_bottom = FluctusParticlesConfig::accumulateScreenBottom() ? 1 : 0;
    cfg.cursor_interaction = FluctusParticlesConfig::cursorInteraction() ? 1 : 0;
    cfg.background_layer = FluctusParticlesConfig::backgroundLayer() ? 1 : 0;
    cfg.foreground_layer = FluctusParticlesConfig::foregroundLayer() ? 1 : 0;
    m_service.setPauseOnFullscreen(FluctusParticlesConfig::pauseOnFullscreen());
    m_service.loadIgnoredEntries(FluctusParticlesConfig::ignoredElements());
    m_service.setConfig(cfg, true);
    m_syncingConfig = false;
}

void ParticlesEffect::saveConfig() {
    if (m_syncingConfig) {
        return;
    }
    const FpConfig &cfg = m_service.config();
    FluctusParticlesConfig::setEnabled(cfg.enabled != 0);
    FluctusParticlesConfig::setIntensity(static_cast<double>(cfg.intensity));
    FluctusParticlesConfig::setWind(static_cast<double>(cfg.wind));
    FluctusParticlesConfig::setMaxSnowHeight(static_cast<double>(cfg.max_snow_height));
    FluctusParticlesConfig::setAccumulationRate(static_cast<double>(cfg.accumulation_rate));
    FluctusParticlesConfig::setOpacity(static_cast<double>(cfg.opacity));
    FluctusParticlesConfig::setSpawnTopFraction(static_cast<double>(cfg.spawn_top_fraction));
    FluctusParticlesConfig::setMinFlakeSize(static_cast<double>(cfg.min_flake_size));
    FluctusParticlesConfig::setMaxFlakeSize(static_cast<double>(cfg.max_flake_size));
    FluctusParticlesConfig::setFallSpeed(static_cast<double>(cfg.fall_speed));
    FluctusParticlesConfig::setTurbulence(static_cast<double>(cfg.turbulence));
    FluctusParticlesConfig::setCursorRadius(static_cast<double>(cfg.cursor_radius));
    FluctusParticlesConfig::setMeltSpeed(static_cast<double>(cfg.melt_speed));
    FluctusParticlesConfig::setAccumulateWindows(cfg.accumulate_windows != 0);
    FluctusParticlesConfig::setAccumulatePanels(cfg.accumulate_panels != 0);
    FluctusParticlesConfig::setAccumulatePlasmoids(cfg.accumulate_plasmoids != 0);
    FluctusParticlesConfig::setAccumulateScreenBottom(cfg.accumulate_screen_bottom != 0);
    FluctusParticlesConfig::setCursorInteraction(cfg.cursor_interaction != 0);
    FluctusParticlesConfig::setBackgroundLayer(cfg.background_layer != 0);
    FluctusParticlesConfig::setForegroundLayer(cfg.foreground_layer != 0);
    FluctusParticlesConfig::setIgnoredElements(m_service.serializeIgnoredEntries());
    FluctusParticlesConfig::self()->save();
}

bool ParticlesEffect::ensureGlRenderer() {
    if (m_renderer) {
        return true;
    }
    if (m_glInitFailed) {
        return false;
    }
    const FpStatus st = fp_gl_renderer_new(&glProcAddress, nullptr, &m_renderer);
    if (st != FP_STATUS_OK || !m_renderer) {
        qCWarning(FLUCTUS_PARTICLES) << "Failed to initialize Rust particles GL renderer, status:" << static_cast<int>(st);
        m_glInitFailed = true;
        return false;
    }
    return true;
}

void ParticlesEffect::setPickModeActive(bool active) {
    if (m_pickActive == active) {
        return;
    }
    m_pickActive = active;
    if (active) {
        effects->startMouseInterception(this, Qt::CrossCursor);
        m_keyboardGrabbed = effects->grabKeyboard(this);
        m_cursorPos = effects->cursorPos();
        m_cursorValid = true;
    } else {
        effects->stopMouseInterception(this);
        if (m_keyboardGrabbed) {
            effects->ungrabKeyboard();
            m_keyboardGrabbed = false;
        }
    }
    m_service.setPickMode(active);
    effects->addRepaintFull();
}

bool ParticlesEffect::shouldPauseGlobal() const {
    if (m_pickActive) {
        return false;
    }
    if (effects->isScreenLocked() || effects->activeFullScreenEffect()) {
        return true;
    }
    if (m_service.pauseOnFullscreen()) {
        // Pause simulation globally only if EVERY output has a visible fullscreen window covering it.
        const auto outs = effects->screens();
        if (!outs.isEmpty()) {
            bool allCovered = true;
            for (const LogicalOutput *out : outs) {
                if (!isOutputCoveredByFullscreen(out)) {
                    allCovered = false;
                    break;
                }
            }
            if (allCovered) {
                return true;
            }
        }
    }
    return false;
}

void ParticlesEffect::schedulePlasmaConfigReload() {
    if (!m_plasmaReloadDebounce.isActive()) {
        m_plasmaReloadDebounce.start();
    }
}

void ParticlesEffect::reloadPlasmaConfigPlasmoids() {
    if (m_plasmaConfigPath.isEmpty()) {
        return;
    }
    QFile file(m_plasmaConfigPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }
    const QString content = QString::fromUtf8(file.readAll());

    std::vector<OutputWorkArea> outputs;
    // Plasma's `lastScreen` index follows KWin's priority-sorted outputOrder (kde_output_order_v1),
    // not the raw DRM connector order returned by `effects->screens()`.
    const QList<LogicalOutput *> orderedScreens =
        Workspace::self() && !Workspace::self()->outputOrder().isEmpty()
        ? Workspace::self()->outputOrder()
        : effects->screens();
    outputs.reserve(static_cast<std::size_t>(orderedScreens.size()));
    int idx = 0;
    for (LogicalOutput *out : orderedScreens) {
        if (!out) {
            ++idx;
            continue;
        }
        const Rect geo = out->geometry();
        const RectF work = effects->clientArea(MaximizeArea, out);
        outputs.push_back(OutputWorkArea{
            .screenIndex = idx,
            .screenSize = QSize(geo.width(), geo.height()),
            .workAreaOrigin = QPointF(work.x(), work.y()),
        });
        ++idx;
    }

    auto parsed = parsePlasmaAppletsConfig(content, outputs, effects->currentActivity());
    m_service.setConfigPlasmoids(std::move(parsed));
}

bool ParticlesEffect::isTopEdgePanel(const EffectWindow *w, const QRectF &geo) {
    if (!w || !w->isDock() || !w->screen()) {
        return false;
    }
    const Rect screenGeo = w->screen()->geometry();
    return geo.top() <= static_cast<qreal>(screenGeo.top()) + 8.0;
}

float ParticlesEffect::computeSpawnBaseY() const {
    const Rect virtualRect = effects->virtualScreenGeometry();
    auto baseY = static_cast<double>(virtualRect.y());
    bool found = false;
    for (LogicalOutput *out : effects->screens()) {
        if (!out) {
            continue;
        }
        const RectF work = effects->clientArea(MaximizeArea, out);
        if (!found || work.y() < baseY) {
            baseY = work.y();
            found = true;
        }
    }
    return static_cast<float>(baseY);
}

bool ParticlesEffect::isOutputCoveredByFullscreen(const LogicalOutput *screen) const {
    if (!screen || !m_service.pauseOnFullscreen() || m_pickActive) {
        return false;
    }
    for (const EffectWindow *w : effects->stackingOrder()) {
        if (!w || w->isDeleted() || w->isMinimized() || !w->isOnCurrentDesktop() || !w->isOnCurrentActivity()) {
            continue;
        }
        if (w->isFullScreen() && !w->isDesktop() && w->screen() == screen
            && !isScreenshotOrOverlayWindow(w) && w->opacity() >= 0.99) {
            return true;
        }
    }
    return false;
}

QRectF ParticlesEffect::windowColliderRect(const EffectWindow *w) {
    const RectF frame = w->frameGeometry();
    // Docks and floating Plasma panels (such as Fluctus Dock) reserve invisible hover headroom
    // inside their surface geometry; their Wayland blur region bounds the actual visible pill.
    if (w->isDock()) {
        if (const SurfaceInterface *surface = w->surface(); surface && !surface->blurRegion().isEmpty()) {
            const RectF blur = surface->blurRegion().boundingRect();
            if (blur.width() >= 24.0 && blur.height() >= 12.0) {
                const QPointF origin = w->pos() + QPointF(w->contentsRect().x(), w->contentsRect().y());
                return {origin.x() + blur.x(), origin.y() + blur.y(), blur.width(), blur.height()};
            }
        }
    }
    return {frame.x(), frame.y(), frame.width(), frame.height()};
}

std::uint64_t ParticlesEffect::windowColliderId(const EffectWindow *w) {
    return hashQString(QStringLiteral("win:") + w->internalId().toString(QUuid::WithoutBraces));
}

QString ParticlesEffect::windowIgnoreKey(const EffectWindow *w) {
    const QString cls = w->windowClass().section(QLatin1Char(' '), 0, 0).trimmed().toLower();
    if (!cls.isEmpty()) {
        return (w->isDock() ? QStringLiteral("panel:") : QStringLiteral("app:")) + cls;
    }
    return QStringLiteral("win:") + w->internalId().toString(QUuid::WithoutBraces);
}

QString ParticlesEffect::windowDisplayLabel(const EffectWindow *w) {
    const QString caption = w->caption().trimmed();
    const QString cls = w->windowClass().section(QLatin1Char(' '), 0, 0).trimmed();
    if (w->isDock()) {
        return cls.isEmpty() ? QStringLiteral("Panel") : QStringLiteral("Panel (%1)").arg(cls);
    }
    if (!cls.isEmpty() && !caption.isEmpty()) {
        return caption.size() > 36 ? cls : caption;
    }
    return !caption.isEmpty() ? caption : cls;
}

void ParticlesEffect::buildFrameColliders() {
    m_scratchColliders.clear();
    m_colliderMeta.clear();

    // 1. Desktop plasmoids (lowest z-layer, sitting inside DesktopView behind open windows).
    for (const PlasmoidCollider &p : m_service.plasmoids()) {
        const bool ignored = m_service.isIgnored(p.key);
        m_colliderMeta.insert_or_assign(p.id, ColliderMeta{.ignoreKey = p.key, .label = p.label});
        m_scratchColliders.push_back(FpCollider{
            .id = p.id,
            .x = p.x,
            .y = p.y,
            .width = p.width,
            .height = p.height,
            .corner_radius = p.radius,
            .kind = FP_COLLIDER_KIND_PLASMOID,
            .ignored = static_cast<uint8_t>(ignored ? 1 : 0),
            .occludes = static_cast<uint8_t>(p.hasBackground ? 1 : 0),
            .accumulates = static_cast<uint8_t>(p.hasBackground ? 1 : 0),
            ._pad = 0,
        });
    }

    // 2. KWin windows & panels in exact bottom-to-top stacking order.
    for (EffectWindow *w : effects->stackingOrder()) {
        if (!isEligibleWindow(w)) {
            continue;
        }
        const std::uint64_t id = windowColliderId(w);
        const QString ignoreKey = windowIgnoreKey(w);
        const bool ignored = m_service.isIgnored(ignoreKey);
        m_colliderMeta.insert_or_assign(id, ColliderMeta{.ignoreKey = ignoreKey, .label = windowDisplayLabel(w)});

        const QRectF geo = windowColliderRect(w);
        if (isTopEdgePanel(w, geo)) {
            // A panel glued to the top monitor edge cannot visibly hold snow above it; skipping it
            // prevents snow from piling up off-screen at y=0 and starving the desktop below.
            continue;
        }
        m_scratchColliders.push_back(FpCollider{
            .id = id,
            .x = static_cast<float>(geo.x()),
            .y = static_cast<float>(geo.y()),
            .width = static_cast<float>(geo.width()),
            .height = static_cast<float>(geo.height()),
            .corner_radius = windowCornerRadius(w),
            .kind = w->isDock() ? FP_COLLIDER_KIND_PANEL : FP_COLLIDER_KIND_WINDOW,
            .ignored = static_cast<uint8_t>(ignored ? 1 : 0),
            .occludes = 1,
            .accumulates = 1,
            ._pad = 0,
        });
    }

    // 3. Screen bottom edge per active output.
    for (const LogicalOutput *out : effects->screens()) {
        if (!out) {
            continue;
        }
        const Rect geo = out->geometry();
        const std::uint64_t id = hashQString(QStringLiteral("bottom:") + out->name());
        m_scratchColliders.push_back(FpCollider{
            .id = id,
            .x = static_cast<float>(geo.x()),
            .y = static_cast<float>(geo.y() + geo.height()),
            .width = static_cast<float>(geo.width()),
            .height = 4.0F,
            .corner_radius = 0.0F,
            .kind = FP_COLLIDER_KIND_SCREEN_BOTTOM,
            .ignored = 0,
            .occludes = 0,
            .accumulates = 1,
            ._pad = 0,
        });
    }
}

void ParticlesEffect::prePaintScreen(ScreenPrePaintData &data) {
    if (!m_engine) {
        effects->prePaintScreen(data);
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    float dt = 1.0F / 60.0F;
    if (m_lastFrame != std::chrono::steady_clock::time_point{}) {
        dt = std::clamp(std::chrono::duration<float>(now - m_lastFrame).count(), 0.0F, 0.05F);
    }
    m_lastFrame = now;

    m_paused = shouldPauseGlobal();
    m_frameUploaded = false;
    buildFrameColliders();

    const Rect virtualRect = effects->virtualScreenGeometry();
    const FpFrameInput input{
        .dt_seconds = dt,
        .bounds_x = static_cast<float>(virtualRect.x()),
        .bounds_y = static_cast<float>(virtualRect.y()),
        .bounds_width = static_cast<float>(virtualRect.width()),
        .bounds_height = static_cast<float>(virtualRect.height()),
        .spawn_base_y = computeSpawnBaseY(),
        .cursor_x = static_cast<float>(m_cursorPos.x()),
        .cursor_y = static_cast<float>(m_cursorPos.y()),
        .cursor_valid = static_cast<uint8_t>(m_cursorValid ? 1 : 0),
        .paused = static_cast<uint8_t>(m_paused ? 1 : 0),
        .pick_mode = static_cast<uint8_t>(m_pickActive ? 1 : 0),
        ._pad = 0,
        .colliders = m_scratchColliders.empty() ? nullptr : m_scratchColliders.data(),
        .collider_count = static_cast<uint32_t>(m_scratchColliders.size()),
    };
    fp_engine_step(m_engine, &input);

    effects->prePaintScreen(data);
}

FpRenderTarget ParticlesEffect::makeRenderTarget(const RenderTarget &renderTarget, const RenderViewport &viewport) {
    // viewport.projectionMatrix() maps scaled device coords (logical * scale) to clip space.
    // Right-scaling by `scale` lets the Rust engine keep all vertices in pure logical pixels.
    QMatrix4x4 projection = viewport.projectionMatrix();
    const auto scale = static_cast<float>(viewport.scale());
    projection.scale(scale, scale, 1.0F);

    const QVector3D white = ColorDescription::sRGB->mapTo(
        QVector3D(1.0F, 1.0F, 1.0F), *renderTarget.colorDescription(), RenderingIntent::Perceptual);
    const RectF rect = viewport.renderRect();

    FpRenderTarget out{};
    std::copy_n(projection.constData(), 16, std::begin(out.projection));
    out.reference_white[0] = white.x();
    out.reference_white[1] = white.y();
    out.reference_white[2] = white.z();
    out.scale = scale;
    out.output_x = static_cast<float>(rect.x());
    out.output_y = static_cast<float>(rect.y());
    out.output_width = static_cast<float>(rect.width());
    out.output_height = static_cast<float>(rect.height());
    return out;
}

bool ParticlesEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport,
    int mask, const Region &deviceRegion, LogicalOutput *screen) {
    if (!m_engine || m_paused || isOutputCoveredByFullscreen(screen) || !ensureGlRenderer()) {
        return effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    if (!m_frameUploaded) {
        fp_gl_upload_frame(m_renderer, m_engine);
        m_frameUploaded = true;
    }
    m_desktopLayerDrawn = false;

    const bool drawn = effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);

    const FpRenderTarget target = makeRenderTarget(renderTarget, viewport);
    if (!m_desktopLayerDrawn) {
        fp_gl_render_desktop(m_renderer, m_engine, &target);
        m_desktopLayerDrawn = true;
    }
    fp_gl_render_foreground(m_renderer, m_engine, &target);
    return drawn;
}

bool ParticlesEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport,
    EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) {
    if (m_engine && m_renderer && !m_paused && w && !w->isDesktop() && !m_desktopLayerDrawn
        && !isOutputCoveredByFullscreen(w->screen())) {
        // Fallback when no DesktopView exists (e.g. plasmashell restarting or nested KWin):
        // draw background snow behind the very first non-desktop window.
        const FpRenderTarget target = makeRenderTarget(renderTarget, viewport);
        fp_gl_render_desktop(m_renderer, m_engine, &target);
        m_desktopLayerDrawn = true;
    }

    const bool drawn = effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
    if (!m_engine || !m_renderer || m_paused || !w || isOutputCoveredByFullscreen(w->screen())) {
        return drawn;
    }

    const FpRenderTarget target = makeRenderTarget(renderTarget, viewport);
    if (w->isDesktop()) {
        // Right after DesktopView paints: background snow + desktop-plasmoid snowcaps.
        // Open windows paint after this and naturally occlude them with zero copies or masks.
        fp_gl_render_desktop(m_renderer, m_engine, &target);
        m_desktopLayerDrawn = true;
    } else if (isEligibleWindow(w)) {
        fp_gl_render_collider(m_renderer, m_engine, windowColliderId(w), &target);
    }
    return drawn;
}

void ParticlesEffect::postPaintScreen() {
    effects->postPaintScreen();
    if (m_engine && !m_paused && (fp_engine_is_active(m_engine) != 0 || m_pickActive)) {
        effects->addRepaintFull();
    } else {
        m_lastFrame = {};
    }
}

void ParticlesEffect::pointerMotion(PointerMotionEvent *event) {
    if (!m_pickActive || !event) {
        return;
    }
    m_cursorPos = event->position;
    m_cursorValid = true;
    effects->addRepaintFull();
}

void ParticlesEffect::pointerButton(PointerButtonEvent *event) {
    if (!m_pickActive || !event || event->state != PointerButtonState::Pressed) {
        return;
    }
    if (event->button == Qt::RightButton) {
        setPickModeActive(false);
        return;
    }
    if (event->button != Qt::LeftButton || !m_engine) {
        return;
    }
    const FpPickResult picked = fp_engine_pick_at(m_engine,
        static_cast<float>(event->position.x()),
        static_cast<float>(event->position.y()));
    if (picked.hit != 0) {
        const auto it = m_colliderMeta.find(picked.collider_id);
        if (it != m_colliderMeta.end()) {
            const bool nowIgnored = m_service.toggleIgnored(it->second.ignoreKey, it->second.label);
            if (nowIgnored) {
                fp_engine_burst_collider(m_engine, picked.collider_id);
            }
        }
    }
    setPickModeActive(false);
}

void ParticlesEffect::grabbedKeyboardEvent(QKeyEvent *e) {
    if (m_pickActive && e && e->type() == QEvent::KeyPress && e->key() == Qt::Key_Escape) {
        setPickModeActive(false);
    }
}

bool ParticlesEffect::isActive() const {
    return m_engine != nullptr && !m_paused && (fp_engine_is_active(m_engine) != 0 || m_pickActive);
}

bool ParticlesEffect::blocksDirectScanout() const {
    return isActive();
}

QString ParticlesEffect::debug(const QString &parameter) const {
    const QStringList args = parameter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (args.size() == 1 && args[0] == QLatin1String("stats") && m_engine) {
        const FpStats s = fp_engine_stats(m_engine);
        return QStringLiteral("flakes=%1 puffs=%2 surfaces=%3 ledges=%4 bg=%5 fg=%6 capVerts=%7 mass=%8 colliders=%9")
            .arg(s.active_flakes)
            .arg(s.active_puffs)
            .arg(s.active_surfaces)
            .arg(s.exposed_segments)
            .arg(s.background_instances)
            .arg(s.foreground_instances)
            .arg(s.snowcap_vertices)
            .arg(static_cast<double>(s.total_snow_mass), 0, 'f', 1)
            .arg(m_scratchColliders.size());
    }
    if (args.size() == 3 && args[0] == QLatin1String("pointer")) {
        auto *self = const_cast<ParticlesEffect *>(this); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        self->m_cursorPos = QPointF(args[1].toDouble(), args[2].toDouble());
        self->m_cursorValid = true;
        effects->addRepaintFull();
        return QStringLiteral("ok");
    }
    if (args.size() == 1 && args[0] == QLatin1String("clear") && m_engine) {
        fp_engine_clear_accumulation(m_engine);
        effects->addRepaintFull();
        return QStringLiteral("ok");
    }
    return QStringLiteral("active=%1 paused=%2 locked=%3 fsEffect=%4 pick=%5 ignored=%6 plasmoids=%7")
        .arg(isActive())
        .arg(m_paused)
        .arg(effects->isScreenLocked())
        .arg(effects->activeFullScreenEffect() != nullptr)
        .arg(m_pickActive)
        .arg(m_service.ignored().size())
        .arg(m_service.plasmoids().size());
}

} // namespace fluctus::particles
