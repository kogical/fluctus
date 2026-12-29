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
#include <cstdint>
#include <iterator>
#include <ranges>
#include <string_view>
#include <utility>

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

/// How long a window must sit still before the snow behind it is considered hidden. Covers
/// open, close and maximize animations, which show more of the desktop than the final geometry.
constexpr auto kSettleTime = std::chrono::milliseconds(450);
/// Seconds snow takes to come back after a fullscreen app, Overview or the lock screen.
constexpr float kFadeSeconds = 0.6F;

bool isOverlayWindow(const EffectWindow *w) {
    if (w->isPopupWindow() || w->isOnScreenDisplay() || w->isNotification() || w->isCriticalNotification()
        || w->isTooltip() || w->isSplash() || w->isPopupMenu() || w->isDropdownMenu() || w->isMenu()
        || w->isComboBox() || w->isDNDIcon() || w->isOutline() || w->isInputMethod() || w->isLockScreen()) {
        return true;
    }
    const QString cls = w->windowClass().toLower();
    return cls.contains(QLatin1String("spectacle"))
        || cls.contains(QLatin1String("flameshot"))
        || cls.contains(QLatin1String("ksnip"))
        || cls.contains(QLatin1String("kscreenshot"));
}

bool isShown(const EffectWindow *w) {
    return !w->isDeleted() && !w->isMinimized() && !w->isHidden() && !w->isHiddenByShowDesktop()
        && w->isOnCurrentDesktop() && w->isOnCurrentActivity() && w->opacity() > 0.05;
}

bool covers(const RectF &geo, const Rect &output) {
    return geo.left() <= output.left() + 1.0 && geo.top() <= output.top() + 1.0
        && geo.right() >= output.right() - 1.0 && geo.bottom() >= output.bottom() - 1.0;
}

/// Fullscreen in effect, whether or not the app says so: many games just open a borderless
/// window the size of the monitor instead of asking for fullscreen.
bool isFullscreenLike(const EffectWindow *w, const Rect &output) {
    if (w->isDesktop() || w->isDock()) {
        return false;
    }
    if (w->isFullScreen()) {
        return covers(w->frameGeometry(), output) || (w->screen() && w->screen()->geometry() == output);
    }
    const Window *window = w->window();
    return window && !window->isDecorated() && window->maximizeMode() != MaximizeFull
        && !window->inherits("KWin::LayerShellV1Window") && covers(w->frameGeometry(), output);
}

/// Windows snow can land on.
bool isLedge(const EffectWindow *w) {
    const RectF geo = w->frameGeometry();
    return !w->isDesktop() && !w->isFullScreen() && geo.width() >= 24.0 && geo.height() >= 16.0;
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
            for (const auto &[window, info] : m_windows) {
                if (info.ignoreKey == key) {
                    fp_engine_burst_collider(m_engine, info.id);
                }
            }
            for (const PlasmoidCollider &p : m_service.plasmoids()) {
                if (p.key == key) {
                    fp_engine_burst_collider(m_engine, p.id);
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
    auto wake = []() {
        effects->addRepaintFull();
    };
    connect(effects, &EffectsHandler::windowActivated, this, wake);
    connect(effects, &EffectsHandler::windowAdded, this, wake);
    connect(effects, &EffectsHandler::windowClosed, this, wake);
    connect(effects, &EffectsHandler::windowDeleted, this, [this](EffectWindow *w) {
        m_windows.erase(w);
        effects->addRepaintFull();
    });
    connect(effects, &EffectsHandler::stackingOrderChanged, this, wake);
    connect(effects, &EffectsHandler::desktopChanged, this, wake);
    connect(effects, &EffectsHandler::activeFullScreenEffectChanged, this, wake);
    connect(effects, &EffectsHandler::screenLockingChanged, this, wake);
    connect(effects, &EffectsHandler::screenAdded, this, [this]() {
        schedulePlasmaConfigReload();
        effects->addRepaintFull();
    });
    connect(effects, &EffectsHandler::screenRemoved, this, [this](LogicalOutput *screen) {
        if (m_painted && m_paintedScreen == screen) {
            m_painted = nullptr;
            m_paintedScreen = nullptr;
        }
        m_outputs.erase(screen);
        schedulePlasmaConfigReload();
        effects->addRepaintFull();
    });
    if (Workspace *ws = Workspace::self()) {
        connect(ws, &Workspace::outputOrderChanged, this, [this]() {
            schedulePlasmaConfigReload();
            effects->addRepaintFull();
        });
        connect(ws, &Workspace::aboutToRearrange, this, &ParticlesEffect::syncPlasmaOutputWorkAreas,
            Qt::QueuedConnection);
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
    cfg.screen_bottom_in_front = FluctusParticlesConfig::screenBottomInFront() ? 1 : 0;
    cfg.slide_off_widgets = FluctusParticlesConfig::slideOffWidgets() ? 1 : 0;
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
    FluctusParticlesConfig::setScreenBottomInFront(cfg.screen_bottom_in_front != 0);
    FluctusParticlesConfig::setSlideOffWidgets(cfg.slide_off_widgets != 0);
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
    return !m_outputs.empty()
        && std::ranges::all_of(m_outputs, [](const auto &entry) { return entry.second.covered; });
}

void ParticlesEffect::schedulePlasmaConfigReload() {
    if (!m_plasmaReloadDebounce.isActive()) {
        m_plasmaReloadDebounce.start();
    }
}

std::vector<OutputWorkArea> ParticlesEffect::plasmaOutputWorkAreas() const {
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
    return outputs;
}

void ParticlesEffect::syncPlasmaOutputWorkAreas() {
    if (m_plasmaConfigPath.isEmpty()) {
        return;
    }
    if (plasmaOutputWorkAreas() != m_plasmaOutputAreas) {
        schedulePlasmaConfigReload();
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

    std::vector<OutputWorkArea> outputs = plasmaOutputWorkAreas();
    m_plasmaOutputAreas = outputs;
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

WindowInfo &ParticlesEffect::windowInfo(EffectWindow *w) {
    const auto [it, isNew] = m_windows.try_emplace(w);
    if (isNew) {
        it->second.id = windowColliderId(w);
        const auto classify = [this, w]() {
            if (const auto known = m_windows.find(w); known != m_windows.end()) {
                known->second.ignoreKey = windowIgnoreKey(w);
                known->second.overlay = isOverlayWindow(w);
            }
        };
        classify();
        if (w->window()) {
            connect(w->window(), &Window::windowClassChanged, this, classify);
        }
    }
    return it->second;
}

void ParticlesEffect::updateWindows(std::chrono::steady_clock::time_point now) {
    std::size_t index = 0;
    for (EffectWindow *w : effects->stackingOrder()) {
        WindowInfo &info = windowInfo(w);
        info.stackIndex = index++;
        if (info.geometry != w->frameGeometry()) {
            info.geometry = w->frameGeometry();
            info.movedAt = now;
        }
    }
}

void ParticlesEffect::updateOutputs() {
    const QList<EffectWindow *> stack = effects->stackingOrder();
    for (const LogicalOutput *screen : effects->screens()) {
        if (!screen) {
            continue;
        }
        OutputState &out = m_outputs[screen];
        out.geometry = screen->geometry();
        if (out.bottomId == 0) {
            out.bottomId = hashQString(QStringLiteral("bottom:") + screen->name());
        }
        out.covered = false;
        if (!m_service.pauseOnFullscreen() || m_pickActive) {
            continue;
        }
        // Only the topmost regular window counts: a fullscreen app buried under other windows
        // must not take their snow away. Small always-on-top helpers don't uncover a game.
        for (const EffectWindow *w : stack | std::views::reverse) {
            if (!isShown(w) || w->isDesktop() || w->isDock() || windowInfo(const_cast<EffectWindow *>(w)).overlay // NOLINT(cppcoreguidelines-pro-type-const-cast)
                || !w->frameGeometry().intersects(RectF(out.geometry))) {
                continue;
            }
            if (isFullscreenLike(w, out.geometry)) {
                out.covered = w->opacity() >= 0.99;
                break;
            }
            if (!w->keepAbove() && !w->isUtility() && !w->isSkipSwitcher()) {
                break;
            }
        }
    }
}

void ParticlesEffect::buildFrameColliders() {
    m_scratchColliders.clear();
    m_frozen.clear();

    // 1. Desktop plasmoids (lowest z-layer, sitting inside DesktopView behind open windows).
    for (const PlasmoidCollider &p : m_service.plasmoids()) {
        const bool ignored = m_service.isIgnored(p.key);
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
            .glass = static_cast<uint8_t>(p.glass ? 1 : 0),
        });
    }

    // 2. KWin windows & panels in exact bottom-to-top stacking order.
    for (EffectWindow *w : effects->stackingOrder()) {
        const WindowInfo &info = windowInfo(w);
        if (info.overlay || w->isDesktop() || !isShown(w)) {
            continue;
        }
        const QRectF geo = windowColliderRect(w);
        if (geo.width() < 24.0 || geo.height() < 16.0 || isTopEdgePanel(w, geo)) {
            // A panel glued to the top monitor edge cannot visibly hold snow above it; skipping it
            // prevents snow from piling up off-screen at y=0 and starving the desktop below.
            continue;
        }
        const bool fullscreen = std::ranges::any_of(m_outputs, [w](const auto &entry) {
            return isFullscreenLike(w, entry.second.geometry);
        });
        // Launcher and tray popups come and go too quickly to be worth snowing on.
        const bool ledge = isLedge(w) && !fullscreen && !w->isAppletPopup();
        m_scratchColliders.push_back(FpCollider{
            .id = info.id,
            .x = static_cast<float>(geo.x()),
            .y = static_cast<float>(geo.y()),
            .width = static_cast<float>(geo.width()),
            .height = static_cast<float>(geo.height()),
            .corner_radius = windowCornerRadius(w),
            .kind = w->isDock() ? FP_COLLIDER_KIND_PANEL : FP_COLLIDER_KIND_WINDOW,
            .ignored = static_cast<uint8_t>(m_service.isIgnored(info.ignoreKey) ? 1 : 0),
            .occludes = 1,
            .accumulates = static_cast<uint8_t>(ledge ? 1 : 0),
            .glass = 0,
        });
    }

    // 3. Screen bottom edge per active output.
    for (const auto &[screen, out] : m_outputs) {
        const auto x = static_cast<float>(out.geometry.x());
        const auto y = static_cast<float>(out.geometry.y());
        const auto width = static_cast<float>(out.geometry.width());
        const auto height = static_cast<float>(out.geometry.height());
        m_scratchColliders.push_back(FpCollider{
            .id = out.bottomId,
            .x = x,
            .y = y + height,
            .width = width,
            .height = 4.0F,
            .corner_radius = 0.0F,
            .kind = FP_COLLIDER_KIND_SCREEN_BOTTOM,
            .ignored = 0,
            .occludes = 0,
            .accumulates = 1,
            .glass = 0,
        });
        if (out.covered) {
            m_frozen.push_back(FpRect{.x = x, .y = y, .width = width, .height = height});
        }
    }
}

Region ParticlesEffect::opaqueRegion(EffectWindow *w, const WindowInfo &info,
    std::chrono::steady_clock::time_point now) const {
    const Window *window = w->window();
    const SurfaceInterface *surface = w->surface();
    if (!window || !surface || w->isDeleted() || w->opacity() < 1.0 || now - info.movedAt < kSettleTime) {
        return {};
    }
    // Skip surfaces whose buffer isn't shown 1:1 in logical pixels (scaled XWayland windows).
    const RectF buffer = window->bufferGeometry();
    if (std::abs(buffer.width() - surface->size().width()) > 1.0
        || std::abs(buffer.height() - surface->size().height()) > 1.0) {
        return {};
    }
    Region region = surface->opaque().translated(buffer.topLeft()).roundedIn();
    region &= info.geometry.toAlignedRect();
    // Leave out rounded corners: the desktop shows through them.
    const int r = static_cast<int>(std::ceil(windowCornerRadius(w)));
    const Rect g = info.geometry.toAlignedRect();
    for (const QPoint corner : {QPoint(g.x(), g.y()), QPoint(g.x() + g.width() - r, g.y()),
             QPoint(g.x(), g.y() + g.height() - r), QPoint(g.x() + g.width() - r, g.y() + g.height() - r)}) {
        region -= Rect(corner.x(), corner.y(), r, r);
    }
    return region;
}

void ParticlesEffect::updateDamage(OutputState &out, std::chrono::steady_clock::time_point now) {
    const FpConfig &cfg = m_service.config();
    Region damage;
    Region opaque;
    const auto addCap = [&](std::uint64_t id) {
        const FpRect cap = fp_engine_snowcap_rect(m_engine, id);
        const Rect rect = RectF(cap.x, cap.y, cap.width, cap.height).toAlignedRect() & out.geometry;
        if (rect.isEmpty()) {
            return false;
        }
        damage += Region(rect) - opaque;
        return true;
    };

    m_caps.clear();
    if (cfg.foreground_layer != 0 || m_pickActive) {
        damage = out.geometry;
    } else if (cfg.screen_bottom_in_front != 0) {
        addCap(out.bottomId);
    }
    for (EffectWindow *w : effects->stackingOrder() | std::views::reverse) {
        const WindowInfo &info = windowInfo(w);
        if (w->isDesktop() || !isShown(w) || !info.geometry.adjusted(-8, -96, 8, 8).intersects(RectF(out.geometry))) {
            continue;
        }
        if (!info.overlay && addCap(info.id)) {
            m_caps.push_back(PendingCap{.stackIndex = info.stackIndex, .id = info.id});
        }
        opaque += opaqueRegion(w, info, now);
    }
    std::ranges::reverse(m_caps);
    damage += Region(out.geometry) - opaque;

    // Many tiny rects cost more to clip against than they save.
    if (damage.rects().size() > 24) {
        damage = damage.boundingRect();
    }
    out.damage = std::move(damage);
}

bool ParticlesEffect::snowVisible() const {
    return m_engine && m_painted && !m_paused && !m_painted->covered;
}

void ParticlesEffect::prePaintScreen(ScreenPrePaintData &data) {
    if (!m_engine) {
        effects->prePaintScreen(data);
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    updateWindows(now);
    updateOutputs();
    const bool wasPaused = m_paused;
    m_paused = shouldPauseGlobal();
    m_paintedScreen = data.screen;
    if (const auto known = m_outputs.find(data.screen); known != m_outputs.end()) {
        m_painted = &known->second;
    } else {
        m_painted = &m_regionState;
        m_regionState.geometry = effects->virtualScreenGeometry();
        m_regionState.fade = 1.0F;
    }
    if (m_paused != wasPaused) {
        effects->addRepaintFull();
    }

    if (m_paused) {
        m_lastFrame = {};
        for (auto &[screen, out] : m_outputs) {
            out.fade = 0.0F;
        }
    } else {
        float dt = 1.0F / 60.0F;
        if (m_lastFrame != std::chrono::steady_clock::time_point{}) {
            dt = std::clamp(std::chrono::duration<float>(now - m_lastFrame).count(), 0.0F, 0.05F);
        }
        m_lastFrame = now;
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
            .paused = 0,
            .pick_mode = static_cast<uint8_t>(m_pickActive ? 1 : 0),
            ._pad = 0,
            .colliders = m_scratchColliders.empty() ? nullptr : m_scratchColliders.data(),
            .collider_count = static_cast<uint32_t>(m_scratchColliders.size()),
            .frozen = m_frozen.empty() ? nullptr : m_frozen.data(),
            .frozen_count = static_cast<uint32_t>(m_frozen.size()),
        };
        fp_engine_step(m_engine, &input);

        if (m_painted->covered) {
            m_painted->fade = 0.0F;
        } else {
            // The first frame after a pause starts the fade; its time stamp is stale.
            const float elapsed = m_painted->fade > 0.0F
                ? std::chrono::duration<float>(now - m_painted->fadedAt).count()
                : 1.0F / 60.0F;
            m_painted->fade = std::min(1.0F, m_painted->fade + (elapsed / kFadeSeconds));
            m_painted->fadedAt = now;
            const Region before = m_painted->damage;
            updateDamage(*m_painted, now);
            // `before` was already scheduled after the previous frame.
            if (const Region fresh = m_painted->damage - before; !fresh.isEmpty()) {
                effects->addRepaint(fresh);
            }
        }
    }

    effects->prePaintScreen(data);
}

FpRenderTarget ParticlesEffect::makeRenderTarget(const RenderTarget &renderTarget, const RenderViewport &viewport) const {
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
    out.opacity = m_painted ? m_painted->fade * m_painted->fade * (3.0F - 2.0F * m_painted->fade) : 1.0F;
    // Drawing outside the repainted region would blend onto pixels that already have snow.
    out.clip = m_clipped ? m_clip.data() : nullptr;
    out.clip_count = static_cast<uint32_t>(m_clip.size());
    return out;
}

void ParticlesEffect::drawDesktopLayer(const FpRenderTarget &target) {
    if (!m_desktopLayerDrawn) {
        fp_gl_render_desktop(m_renderer, m_engine, &target);
        m_desktopLayerDrawn = true;
    }
}

void ParticlesEffect::drawCapsBelow(std::size_t stackIndex, const FpRenderTarget &target) {
    for (; m_nextCap < m_caps.size() && m_caps[m_nextCap].stackIndex < stackIndex; ++m_nextCap) {
        fp_gl_render_collider(m_renderer, m_engine, m_caps[m_nextCap].id, &target);
    }
}

bool ParticlesEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport,
    int mask, const Region &deviceRegion, LogicalOutput *screen) {
    if (!snowVisible() || !ensureGlRenderer()) {
        return effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    }

    fp_gl_upload_frame(m_renderer, m_engine);
    m_desktopLayerDrawn = false;
    m_nextCap = 0;
    m_clip.clear();
    m_clipped = deviceRegion != Region::infinite();
    if (m_clipped) {
        const Rect bounds = renderTarget.transformedRect();
        const int height = renderTarget.size().height();
        for (const Rect &r : (deviceRegion & bounds).rects()) {
            const Rect mapped = viewport.transform().map(r, renderTarget.transformedSize());
            m_clip.push_back(FpClipRect{
                .x = mapped.x(),
                .y = height - (mapped.y() + mapped.height()),
                .width = mapped.width(),
                .height = mapped.height(),
            });
        }
        // Rust tells "nothing to draw" from "unclipped" by the pointer.
        m_clip.reserve(1);
    }

    m_inPaintScreen = true;
    const bool drawn = effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    m_inPaintScreen = false;

    const FpRenderTarget target = makeRenderTarget(renderTarget, viewport);
    drawDesktopLayer(target);
    drawCapsBelow(SIZE_MAX, target);
    fp_gl_render_foreground(m_renderer, m_engine, &target);
    return drawn;
}

bool ParticlesEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport,
    EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) {
    const auto known = m_windows.find(w);
    if (!m_inPaintScreen || !m_renderer || !snowVisible() || known == m_windows.end()) {
        return effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
    }

    const std::size_t index = known->second.stackIndex;
    if (w->isDesktop()) {
        const bool drawn = effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
        // Right after DesktopView paints: background snow + desktop-plasmoid snowcaps.
        // Open windows paint after this and naturally occlude them with zero copies or masks.
        if (!w->screen() || !m_paintedScreen || w->screen() == m_paintedScreen) {
            drawDesktopLayer(makeRenderTarget(renderTarget, viewport));
        }
        return drawn;
    }

    // KWin skips windows outside the repainted region, but a snowcap reaches above its window:
    // catch up on those before anything paints over them. The same goes for the desktop layer
    // when there's no DesktopView (plasmashell restarting, nested KWin).
    FpRenderTarget target = makeRenderTarget(renderTarget, viewport);
    drawDesktopLayer(target);
    drawCapsBelow(index, target);

    const bool drawn = effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
    if (m_nextCap < m_caps.size() && m_caps[m_nextCap].stackIndex == index) {
        // Follow whatever other effects do to the window (scale, slide, fade).
        const RectF frame = w->frameGeometry();
        QMatrix4x4 projection = viewport.projectionMatrix();
        const auto scale = static_cast<float>(viewport.scale());
        projection.scale(scale, scale, 1.0F);
        projection.translate(static_cast<float>(frame.x()), static_cast<float>(frame.y()));
        projection *= data.toMatrix(1.0);
        projection.translate(static_cast<float>(-frame.x()), static_cast<float>(-frame.y()));
        std::copy_n(projection.constData(), 16, std::begin(target.projection));
        target.opacity *= static_cast<float>(data.opacity());
        fp_gl_render_collider(m_renderer, m_engine, m_caps[m_nextCap].id, &target);
        ++m_nextCap;
    }
    return drawn;
}

void ParticlesEffect::postPaintScreen() {
    effects->postPaintScreen();
    // Each output only keeps itself going, and only where snow is visible: a game on the other
    // monitor is left alone, and so is everything hidden behind a maximized window.
    if (snowVisible() && m_painted != &m_regionState && isActive()) {
        effects->addRepaint(m_painted->damage);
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
        QString key;
        QString label;
        for (EffectWindow *w : effects->stackingOrder()) {
            if (const WindowInfo &info = windowInfo(w); info.id == picked.collider_id) {
                key = info.ignoreKey;
                label = windowDisplayLabel(w);
            }
        }
        for (const PlasmoidCollider &p : m_service.plasmoids()) {
            if (p.id == picked.collider_id) {
                key = p.key;
                label = p.label;
            }
        }
        if (!key.isEmpty()) {
            m_service.toggleIgnored(key, label);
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
    // Never depends on m_paused: KWin drops inactive effects from the paint chain, and then
    // nothing would notice that the pause is over.
    return m_engine != nullptr && (fp_engine_is_active(m_engine) != 0 || m_pickActive);
}

bool ParticlesEffect::blocksDirectScanout() const {
    // Asked per output, right after prePaintScreen. A covered output is all the game's.
    return snowVisible();
}

QString ParticlesEffect::debug(const QString &parameter) const {
    const QStringList args = parameter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (args.size() == 1 && args[0] == QLatin1String("stats") && m_engine) {
        const FpStats s = fp_engine_stats(m_engine);
        return QStringLiteral("flakes=%1 clumps=%10 puffs=%2 surfaces=%3 ledges=%4 bg=%5 fg=%6 capVerts=%7 mass=%8 colliders=%9")
            .arg(s.active_flakes)
            .arg(s.active_puffs)
            .arg(s.active_surfaces)
            .arg(s.exposed_segments)
            .arg(s.background_instances)
            .arg(s.foreground_instances)
            .arg(s.snowcap_vertices)
            .arg(static_cast<double>(s.total_snow_mass), 0, 'f', 1)
            .arg(m_scratchColliders.size())
            .arg(s.active_clumps);
    }
    if (args.size() == 1 && args[0] == QLatin1String("outputs")) {
        QStringList lines;
        for (const auto &[screen, out] : m_outputs) {
            qint64 area = 0;
            for (const Rect &r : out.damage.rects()) {
                area += static_cast<qint64>(r.width()) * r.height();
            }
            lines << QStringLiteral("%1: covered=%2 fade=%3 damage=%4% rects=%5")
                         .arg(screen->name())
                         .arg(out.covered)
                         .arg(static_cast<double>(out.fade), 0, 'f', 2)
                         .arg(100 * area / std::max<qint64>(1, static_cast<qint64>(out.geometry.width()) * out.geometry.height()))
                         .arg(out.damage.rects().size());
        }
        return lines.join(QLatin1Char('\n'));
    }
    if (args.size() == 1 && args[0] == QLatin1String("panels")) {
        const auto text = [](const QRectF &r) {
            return QStringLiteral("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
        };
        QStringList lines;
        for (const EffectWindow *w : effects->stackingOrder()) {
            if (w->isDock()) {
                const SurfaceInterface *surface = w->surface();
                lines << QStringLiteral("%1: frame=%2 blur=%3 ledge=%4 radius=%5")
                             .arg(windowIgnoreKey(w),
                                 text(w->frameGeometry()),
                                 surface ? text(surface->blurRegion().boundingRect()) : QStringLiteral("-"),
                                 text(windowColliderRect(w)))
                             .arg(static_cast<double>(windowCornerRadius(w)));
            }
        }
        return lines.join(QLatin1Char('\n'));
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
