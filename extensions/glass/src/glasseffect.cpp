// SPDX-FileCopyrightText: 2010 Fredrik Höglund <fredrik@kde.org>
// SPDX-FileCopyrightText: 2011 Philipp Knechtges <philipp-dev@knechtges.com>
// SPDX-FileCopyrightText: 2018 Alex Nemeth <alex.nemeth329@gmail.com>
// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Backdrop capture, Dual Kawase chain and blur-region handling follow KWin's own Blur effect
// (plasma/kwin src/plugins/blur, GPL-2.0-or-later); the glass pass and request handling are new.

#include "glasseffect.hpp"

#include "binding.hpp"

#include "fluctusglassconfig.h"

#include "FluctusGlass/GlassProtocol.hpp"

#include "core/colorspace.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"
#include "effect/effectwindow.h"
#include "opengl/eglcontext.h"
#include "opengl/glframebuffer.h"
#include "opengl/glplatform.h"
#include "opengl/glshader.h"
#include "opengl/glshadermanager.h"
#include "opengl/gltexture.h"
#include "opengl/glvertexbuffer.h"
#include "scene/backgroundeffectitem.h"
#include "scene/borderradius.h"
#include "scene/windowitem.h"
#include "wayland/backgroundeffect_v1.h"
#include "wayland/surface.h"
#include "wayland_server.h"
#include "window.h"

#include <KConfigGroup>
#include <KDecoration3/Decoration>

#include <epoxy/egl.h>

#include <QEvent>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

Q_LOGGING_CATEGORY(FLUCTUS_GLASS, "fluctus.glass", QtWarningMsg)

static void fluctusGlassInitResources() {
    // The effect is a module loaded at runtime; register its embedded shaders explicitly.
    Q_INIT_RESOURCE(fluctusglass);
}

namespace fluctus::glass {

using namespace KWin;

namespace {

constexpr std::chrono::milliseconds kPointerFade{140};
constexpr qreal kPointerHitMargin = 24.0;
constexpr qreal kShapeInsetLimit = 64.0;

/// KWin Blur's strength table (strength 1..15 -> Dual Kawase iterations + offset) and the minimum
/// expansion each iteration needs, from the renderer (crates/liquidglass) so both sides agree.
struct KawaseStep {
    std::size_t iterations;
    float offset;
};

/// strength 1..15 (KWin units; 0 = no blur). Device-resolution captures get one more iteration on
/// HiDPI to blur as far as KWin's logical-resolution blur does.
KawaseStep kawaseForStrength(int strength, qreal scale) {
    const LgKawaseStep step = lg_kawase_for_strength(static_cast<uint32_t>(std::max(strength, 0)), static_cast<float>(scale));
    return {.iterations = step.iterations, .offset = step.offset};
}

/// Frost 0..1 -> KWin strength (0 = sharp, no blur), eased so the light frost of Liquid Glass stays
/// a soft veil while Frosted / Acrylic (0.75+) reach stock blur strength.
int strengthForFrost(qreal frost) {
    return static_cast<int>(lg_strength_for_frost(static_cast<float>(frost)));
}

int expandForIterations(std::size_t iterations) {
    return static_cast<int>(lg_kawase_expand_for_iterations(static_cast<uint32_t>(iterations)));
}

/// Capture slack: grow the captured area by this fraction per side (at least kCaptureSlackMin
/// logical px) so it can follow a growing or moving shape for a while without reallocating.
constexpr qreal kCaptureSlack = 0.125;
constexpr qreal kCaptureSlackMin = 32.0;
/// A capture this many times larger than needed is reallocated smaller.
constexpr qreal kCaptureMaxOversize = 2.5;
/// Capture textures of windows not drawn for this long are freed.
constexpr std::chrono::seconds kRenderDataIdle{5};

/// Menus, popups and tooltips. Plasma applet popups (calendar, notifications, system tray and any
/// third-party plasmoid's popup) are their own window type, not a popup menu, so name them here.
bool isPopupLike(const EffectWindow *w) {
    return w->isMenu() || w->isPopupMenu() || w->isDropdownMenu() || w->isTooltip() || w->isPopupWindow()
        || w->isAppletPopup();
}

bool isAppWindow(const EffectWindow *w) {
    return !(w->isDock() || isPopupLike(w) || w->isNotification() || w->isCriticalNotification() || w->isOnScreenDisplay());
}

QMatrix4x4 saturationMatrix(qreal saturation) {
    QMatrix4x4 matrix;
    if (!qFuzzyCompare(saturation, 1.0)) {
        const auto rval = static_cast<float>((1.0 - saturation) * 0.2126);
        const auto gval = static_cast<float>((1.0 - saturation) * 0.7152);
        const auto bval = static_cast<float>((1.0 - saturation) * 0.0722);
        const auto s = static_cast<float>(saturation);
        matrix = QMatrix4x4(rval + s, rval, rval, 0.0F,
            gval, gval + s, gval, 0.0F,
            bval, bval, bval + s, 0.0F,
            0.0F, 0.0F, 0.0F, 1.0F);
    }
    return matrix;
}

QRectF toQRectF(const RectF &rect) {
    return {rect.x(), rect.y(), rect.width(), rect.height()};
}

RectF toRectF(const QRectF &rect) {
    return {rect.x(), rect.y(), rect.width(), rect.height()};
}

void appendQuad(std::vector<GLVertex2D> &out, const RectF &rect, const QSizeF &texSize) {
    const auto x0 = static_cast<float>(rect.left());
    const auto y0 = static_cast<float>(rect.top());
    const auto x1 = static_cast<float>(rect.right());
    const auto y1 = static_cast<float>(rect.bottom());
    const auto w = static_cast<float>(texSize.width());
    const auto h = static_cast<float>(texSize.height());
    const float u0 = x0 / w;
    const float v0 = 1.0F - y0 / h;
    const float u1 = x1 / w;
    const float v1 = 1.0F - y1 / h;
    out.push_back({.position = QVector2D(x0, y0), .texcoord = QVector2D(u0, v0)});
    out.push_back({.position = QVector2D(x1, y1), .texcoord = QVector2D(u1, v1)});
    out.push_back({.position = QVector2D(x0, y1), .texcoord = QVector2D(u0, v1)});
    out.push_back({.position = QVector2D(x0, y0), .texcoord = QVector2D(u0, v0)});
    out.push_back({.position = QVector2D(x1, y0), .texcoord = QVector2D(u1, v0)});
    out.push_back({.position = QVector2D(x1, y1), .texcoord = QVector2D(u1, v1)});
}

/// Clips `rect` (capture-local device px) against the paint region and appends the pieces.
void appendClipped(std::vector<GLVertex2D> &out, const RectF &rect, const std::vector<RectF> &clips, bool infinite, const QSizeF &texSize) {
    if (infinite) {
        appendQuad(out, rect, texSize);
        return;
    }
    for (const RectF &clip : clips) {
        const RectF piece = clip.intersected(rect);
        if (!piece.isEmpty()) {
            appendQuad(out, piece, texSize);
        }
    }
}

QVector4D mappedColor(const QColor &color, const ColorDescription &target) {
    const QVector3D rgb = ColorDescription::sRGB->mapTo(
        QVector3D(static_cast<float>(color.redF()), static_cast<float>(color.greenF()), static_cast<float>(color.blueF())),
        target, RenderingIntent::Perceptual);
    return {rgb, static_cast<float>(color.alphaF())};
}

bool sameClass(const EffectWindow *w, const QStringList &classes) {
    if (classes.isEmpty()) {
        return false;
    }
    const QStringList tokens = w->windowClass().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString &token : tokens) {
        for (const QString &cls : classes) {
            if (token.compare(cls.trimmed(), Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
    }
    return false;
}

bool matchesWindowType(const EffectWindow *w, const QString &type) {
    if (type == QLatin1String("dock")) {
        return w->isDock();
    }
    if (type == QLatin1String("normal")) {
        return w->isNormalWindow();
    }
    if (type == QLatin1String("dialog")) {
        return w->isDialog();
    }
    if (type == QLatin1String("popup")) {
        return w->isPopupWindow() || w->isMenu() || w->isPopupMenu() || w->isDropdownMenu() || w->isAppletPopup();
    }
    if (type == QLatin1String("tooltip")) {
        return w->isTooltip();
    }
    if (type == QLatin1String("notification")) {
        return w->isNotification() || w->isCriticalNotification();
    }
    if (type == QLatin1String("osd")) {
        return w->isOnScreenDisplay();
    }
    if (type == QLatin1String("desktop")) {
        return w->isDesktop();
    }
    return false;
}

/// The client says where its window is, and `w` is there with that size.
bool isAtPosition(const EffectWindow *w, const QVariantMap &match) {
    namespace m = protocol::match;
    const auto x = match.value(QString(m::kX));
    const auto y = match.value(QString(m::kY));
    if (!x.isValid() || !y.isValid()) {
        return false;
    }
    const QRectF expected(x.toDouble(), y.toDouble(),
        match.value(QString(m::kWidth)).toDouble(), match.value(QString(m::kHeight)).toDouble());
    const QRectF actual = toQRectF(w->frameGeometry());
    constexpr qreal kTolerance = 1.5;
    return std::abs(actual.x() - expected.x()) <= kTolerance && std::abs(actual.y() - expected.y()) <= kTolerance
        && std::abs(actual.width() - expected.width()) <= kTolerance
        && std::abs(actual.height() - expected.height()) <= kTolerance;
}

bool hasBlurRequest(const EffectWindow *w) {
    if (const SurfaceInterface *surface = w->surface(); surface && !surface->blurRegion().isEmpty()) {
        return true;
    }
    if (const QWindow *internal = w->internalWindow()) {
        return internal->property("kwin_blur").isValid();
    }
    return false;
}

const void *glProcAddress(const char *name, void *) {
    // EGL hands out function pointers; the C ABI wants them as data pointers.
    return reinterpret_cast<const void *>(eglGetProcAddress(name)); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
}

LgPixelFormat toLgPixelFormat(GLenum internalFormat) {
    switch (internalFormat) {
    case GL_RGBA16F:
        return LG_PIXEL_FORMAT_RGBA16_FLOAT;
    case GL_SRGB8_ALPHA8:
        return LG_PIXEL_FORMAT_RGBA8_UNORM_SRGB;
    default:
        return LG_PIXEL_FORMAT_RGBA8_UNORM;
    }
}

LgColor toLgColor(const QVector4D &v) {
    return LgColor{.r = v.x(), .g = v.y(), .b = v.z(), .a = v.w()};
}

LgMaterial toLgMaterial(const Material &m, const ColorDescription &target) {
    LgMaterial out = lg_material_default();
    out.intensity = static_cast<float>(m.intensity);
    out.tint = toLgColor(mappedColor(m.tint, target));
    out.bezel = static_cast<float>(m.bezel);
    out.refraction = static_cast<float>(m.refraction);
    out.magnify = static_cast<float>(m.magnify);
    out.edge_bend = static_cast<float>(m.edgeBend);
    out.dispersion = static_cast<float>(m.dispersion);
    out.frost = static_cast<float>(m.frost);
    out.saturation = static_cast<float>(m.saturation);
    out.brightness = static_cast<float>(m.brightness);
    out.edge_shade = static_cast<float>(m.edgeShade);
    out.grain = static_cast<float>(m.grain);
    out.highlight = static_cast<float>(m.highlight);
    out.highlight_width = static_cast<float>(m.highlightWidth);
    out.sheen = static_cast<float>(m.sheen);
    out.light_angle_deg = static_cast<float>(m.lightAngle);
    out.inner_border = toLgColor(mappedColor(m.innerBorder, target));
    out.outer_border = toLgColor(mappedColor(m.outerBorder, target));
    out.border_width = static_cast<float>(m.borderWidth);
    out.shadow_color = toLgColor(mappedColor(m.shadowColor, target));
    out.shadow_blur = static_cast<float>(m.shadowBlur);
    out.shadow_offset_x = static_cast<float>(m.shadowOffsetX);
    out.shadow_offset_y = static_cast<float>(m.shadowOffsetY);
    out.pointer_light = static_cast<float>(m.pointerLight);
    out.pointer_bulge = static_cast<float>(m.pointerBulge);
    out.pointer_radius = static_cast<float>(m.pointerRadius);
    return out;
}

} // namespace

struct GlassEffect::Shaders {
    std::unique_ptr<GLShader> downsample;
    std::unique_ptr<GLShader> upsample;
    std::unique_ptr<GLShader> plain;
};

GlassEffect::GlassEffect()
    : m_shaders(std::make_unique<Shaders>()) {
    FluctusGlassConfig::instance(effects->config());
    fluctusGlassInitResources();
    loadShaders();
    if (!m_shaders->downsample || !m_shaders->upsample || !m_shaders->plain || !m_rustRenderer) {
        qCWarning(FLUCTUS_GLASS) << "Fluctus Glass renderer failed to initialise; the effect stays inactive";
        return;
    }

    m_service.setChangeListener([this](const QString &handle) {
        onRegistrationChanged(handle);
    });
    reconfigure(ReconfigureAll);

    connect(effects, &EffectsHandler::windowAdded, this, &GlassEffect::slotWindowAdded);
    connect(effects, &EffectsHandler::windowDeleted, this, &GlassEffect::slotWindowDeleted);
    connect(effects, &EffectsHandler::viewRemoved, this, &GlassEffect::slotViewRemoved);

    m_mouseConnection = connect(effects, &EffectsHandler::mouseChanged, this,
        [this](const QPointF &pos, const QPointF &, Qt::MouseButtons, Qt::MouseButtons, Qt::KeyboardModifiers, Qt::KeyboardModifiers) {
            slotMouseChanged(pos);
        });

    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        slotWindowAdded(w);
    }

    // Toggling an effect in Desktop Effects rewrites kwinrc [Plugins] and then loads or unloads it.
    m_pluginsWatcher = KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals));
    connect(m_pluginsWatcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group) {
        if (group.name() != QLatin1String("Plugins")) {
            return;
        }
        // The (un)load request arrives after this notification: catch a Blur that is about to be
        // unloaded now, and a newly loaded one shortly after.
        trackStockBlur();
        QTimer::singleShot(std::chrono::milliseconds(250), this, [this]() {
            trackStockBlur();
            if (m_advertisedBlur) {
                waylandServer()->backgroundEffectManager()->addBlurCapability(); // no-op unless lost
            }
        });
    });

    m_service.start();
    m_valid = true;
}

void GlassEffect::trackStockBlur() {
    if (m_stockBlur || !m_advertisedBlur) {
        return;
    }
    m_stockBlur = effects->findEffect(QStringLiteral("blur"));
    if (!m_stockBlur) {
        return;
    }
    // The blur capability of ext_background_effect_v1 is a single flag, not a count: stock Blur
    // clears it in its destructor even while global mode serves blur. KWin delays the removal by
    // 100 ms, so setting it again right away means clients never see blur go away (otherwise
    // Plasma falls back to opaque surfaces and stops requesting blur, and global mode goes dark).
    connect(m_stockBlur.data(), &QObject::destroyed, this, [this]() {
        if (m_advertisedBlur) {
            waylandServer()->backgroundEffectManager()->addBlurCapability();
        }
    });
}

GlassEffect::~GlassEffect() {
    m_service.setChangeListener({});
    m_service.stop();
    if (m_advertisedBlur && !effects->isEffectLoaded(QStringLiteral("blur"))) {
        waylandServer()->backgroundEffectManager()->removeBlurCapability();
    }
    effects->makeOpenGLContextCurrent();
    if (m_rustRenderer) {
        lg_gl_destroy(m_rustRenderer);
        m_rustRenderer = nullptr;
    }
    m_windows.clear();
    m_shaders.reset();
}

bool GlassEffect::supported() {
    return effects->isOpenGLCompositing();
}

bool GlassEffect::enabledByDefault() {
    return false;
}

void GlassEffect::loadShaders() {
    ShaderManager *manager = ShaderManager::instance();
    const QString base = QStringLiteral(":/effects/fluctusglass/shaders/");
    m_shaders->downsample = manager->generateShaderFromFile(ShaderTrait::MapTexture, base + QStringLiteral("vertex.vert"), base + QStringLiteral("downsample.frag"));
    m_shaders->upsample = manager->generateShaderFromFile(ShaderTrait::MapTexture, base + QStringLiteral("vertex.vert"), base + QStringLiteral("upsample.frag"));
    m_shaders->plain = manager->generateShaderFromFile(ShaderTrait::MapTexture, base + QStringLiteral("vertex.vert"), base + QStringLiteral("plain.frag"));
    effects->makeOpenGLContextCurrent();
    if (const LgStatus st = lg_gl_create(&glProcAddress, nullptr, &m_rustRenderer); st != LG_STATUS_OK) {
        qCWarning(FLUCTUS_GLASS) << "Rust liquidglass GL renderer init failed with status" << static_cast<int>(st);
        m_rustRenderer = nullptr;
    }
}

void GlassEffect::reconfigure(ReconfigureFlags) {
    FluctusGlassConfig *config = FluctusGlassConfig::self();
    config->read();

    m_globalMode = config->globalMode();
    m_globalWindows = config->globalWindows();
    m_globalDecorations = config->globalDecorations();
    m_globalMenus = config->globalMenus();
    m_globalPanels = config->globalPanels();
    m_globalNotifications = config->globalNotifications();
    m_excludedClasses = config->excludedClasses().split(QLatin1Char(','), Qt::SkipEmptyParts);
    m_forcedClasses = config->forcedClasses().split(QLatin1Char(','), Qt::SkipEmptyParts);
    m_windowRadius = config->windowRadius();
    m_menuRadius = config->menuRadius();
    m_panelRadius = config->panelRadius();
    m_pointerEffects = config->pointerEffects();
    m_pointerEffectsOnWindows = config->pointerEffectsOnWindows();

    Material m;
    m.refraction = config->refraction();
    m.bezel = config->bezel();
    m.magnify = config->magnify() / 100.0;
    m.dispersion = config->dispersion() / 100.0;
    m.frost = config->frost() / 100.0;
    m.saturation = config->saturation() / 100.0;
    m.brightness = config->brightness() / 100.0;
    QColor tint = config->tintColor();
    tint.setAlphaF(static_cast<float>(config->tintStrength() / 100.0));
    m.tint = tint;
    m.highlight = config->highlight() / 100.0;
    m.edgeShade = config->edgeShade() / 100.0;
    m.sheen = config->sheen() / 100.0;
    m.pointerLight = m_pointerEffects ? 0.6 : 0.0;
    m.pointerBulge = m_pointerEffects ? config->pointerBulge() : 0.0;
    m.shadowColor = Qt::transparent; // windows bring their own shadows
    m.intensity = config->intensity() / 100.0;
    m_globalMaterial = m;

    // Plain blur next to glass must look exactly like stock blur.
    const KConfigGroup blurGroup(effects->config(), QStringLiteral("Effect-blur"));
    m_plainStrength = std::clamp(blurGroup.readEntry("BlurStrength", 15), 1, 15);
    m_plainSaturation = blurGroup.readEntry("Saturation", 150) / 100.0;

    // Global mode serves every blur request, so clients must see blur as supported even when the
    // stock Blur effect is disabled.
    if (m_globalMode && !m_advertisedBlur) {
        waylandServer()->backgroundEffectManager()->addBlurCapability();
        m_advertisedBlur = true;
    } else if (!m_globalMode && m_advertisedBlur) {
        if (!effects->isEffectLoaded(QStringLiteral("blur"))) {
            waylandServer()->backgroundEffectManager()->removeBlurCapability();
        }
        m_advertisedBlur = false;
    }
    trackStockBlur();
    m_service.setGlobalMode(m_globalMode);
    m_service.setGlobalMaterial(m_globalMaterial);

    const auto windows = effects->stackingOrder();
    for (EffectWindow *w : windows) {
        updateWindow(w);
    }
    effects->addRepaintFull();
}

// -----------------------------------------------------------------------------
// Window bookkeeping
// -----------------------------------------------------------------------------

void GlassEffect::slotWindowAdded(EffectWindow *w) {
    trackStockBlur(); // effects can finish loading after us (cheap once found)
    auto &connections = m_windowConnections[w];
    if (SurfaceInterface *surface = w->surface()) {
        connections.push_back(connect(surface, &SurfaceInterface::blurChanged, this, [this, w]() {
            updateWindow(w);
        }));
    }
    if (QWindow *internal = w->internalWindow()) {
        internal->installEventFilter(this);
    }
    // Refraction samples beyond our own window: changes there must repaint the glass too. The
    // signal carries no region, so only note the window; refreshBackdrops() checks what it really
    // repainted once the frame's damage is known.
    connections.push_back(connect(w, &EffectWindow::windowDamaged, this, [this, w]() {
        if (!m_windows.empty()) {
            m_damagedWindows[w] = ++m_damageSerial;
        }
    }));
    auto watchDecoration = [this, w, &connections]() {
        if (KDecoration3::Decoration *decoration = w->decoration()) {
            connections.push_back(connect(decoration, &KDecoration3::Decoration::blurRegionChanged, this, [this, w]() {
                updateWindow(w);
            }));
        }
    };
    watchDecoration();
    connections.push_back(connect(w, &EffectWindow::windowDecorationChanged, this, [this, w]() {
        if (KDecoration3::Decoration *decoration = w->decoration()) {
            m_windowConnections[w].push_back(connect(decoration, &KDecoration3::Decoration::blurRegionChanged, this, [this, w]() {
                updateWindow(w);
            }));
        }
        updateWindow(w);
    }));
    connections.push_back(connect(w, &EffectWindow::windowFrameGeometryChanged, this, [this, w](EffectWindow *, const RectF &old) {
        // A client can announce a new size or place before its window has it.
        if (std::ranges::any_of(m_service.registrations(), [w](const auto &entry) {
                return entry.second.pid && *entry.second.pid == w->pid();
            })) {
            resolveRegistrations();
        }
        if (m_windows.contains(w)) {
            updateWindow(w);
        }
        backdropChanged(w, toQRectF(old));
    }));

    resolveRegistrations();
    updateWindow(w);
}

void GlassEffect::slotWindowDeleted(EffectWindow *w) {
    if (auto it = m_windowConnections.find(w); it != m_windowConnections.end()) {
        for (const auto &connection : it->second) {
            disconnect(connection);
        }
        m_windowConnections.erase(it);
    }
    const QUuid id = w->internalId();
    m_damagedWindows.erase(w);
    releaseWindow(w);
    backdropChanged(w);
    m_service.unbindWindow(id);
    resolveRegistrations();
}

void GlassEffect::slotViewRemoved(RenderView *view) {
    effects->makeOpenGLContextCurrent();
    if (m_rustRenderer) {
        lg_gl_invalidate_caches(m_rustRenderer);
    }
    for (auto &[window, state] : m_windows) {
        state.render.erase(view);
    }
    m_viewDamageSerial.erase(view);
}

bool GlassEffect::eventFilter(QObject *watched, QEvent *event) {
    auto *internal = qobject_cast<QWindow *>(watched);
    if (internal && event->type() == QEvent::DynamicPropertyChange) {
        const auto *pe = static_cast<QDynamicPropertyChangeEvent *>(event); // NOLINT(cppcoreguidelines-pro-type-static-cast-downcast): type checked above
        if (pe->propertyName() == "kwin_blur") {
            if (EffectWindow *w = effects->findWindow(internal)) {
                updateWindow(w);
            }
        }
    }
    return false;
}

void GlassEffect::releaseWindow(EffectWindow *w) {
    if (auto it = m_windows.find(w); it != m_windows.end()) {
        repaintShapes(w, it->second);
        effects->makeOpenGLContextCurrent();
        m_windows.erase(it);
    }
}

bool GlassEffect::forcedClass(const EffectWindow *w) const {
    return m_globalMode && sameClass(w, m_forcedClasses) && !sameClass(w, m_excludedClasses);
}

bool GlassEffect::globallyEligible(const EffectWindow *w) const {
    if (!m_globalMode || w->isDesktop() || sameClass(w, m_excludedClasses)) {
        return false;
    }
    if (w->isDock()) {
        return m_globalPanels;
    }
    if (isPopupLike(w)) {
        return m_globalMenus;
    }
    if (w->isNotification() || w->isCriticalNotification() || w->isOnScreenDisplay()) {
        return m_globalNotifications;
    }
    return m_globalWindows;
}

RegionF GlassEffect::blurRegion(const EffectWindow *w, const WindowState &state) const {
    RegionF region;
    if (state.content.has_value()) {
        if (state.content->isEmpty()) {
            region = w->contentsRect(); // empty region: the whole window
        } else if (w->decoration()) {
            region = state.content->translated(w->contentsRect().topLeft()) & w->contentsRect();
        } else {
            region = *state.content & w->contentsRect();
        }
    }
    return region;
}

qreal GlassEffect::globalRadius(const EffectWindow *w, const Island &island) const {
    int configured = m_windowRadius;
    if (w->isDock()) {
        configured = m_panelRadius;
    } else if (isPopupLike(w)) {
        configured = m_menuRadius;
    }
    if (configured >= 0) {
        return configured;
    }
    // Whole-window blur on a rounded window: use the corner radius KWin knows about.
    const BorderRadius border = w->window()->borderRadius();
    if (!border.isNull() && intersectionOverUnion(island.rect, toQRectF(w->contentsRect())) > 0.9) {
        return std::max({border.topLeft(), border.topRight(), border.bottomLeft(), border.bottomRight()});
    }
    return island.radius;
}

void GlassEffect::updateWindow(EffectWindow *w) {
    if (!m_shaders || !m_rustRenderer) {
        return;
    }
    std::optional<RegionF> content;
    std::optional<RegionF> frame;
    if (SurfaceInterface *surface = w->surface(); surface && !surface->blurRegion().isEmpty()) {
        content = surface->blurRegion();
    }
    if (QWindow *internal = w->internalWindow()) {
        const QVariant property = internal->property("kwin_blur");
        if (property.isValid()) {
            content = property.value<RegionF>();
        }
    }
    if (w->decorationHasAlpha() && w->decoration() && !w->decoration()->blurRegion().isNull()) {
        const RegionF decorationRegion = RegionF(RectF(w->decoration()->rect())) - w->contentsRect();
        frame = decorationRegion.intersected(RegionF(w->decoration()->blurRegion()));
    }

    const bool forced = forcedClass(w);
    if (forced && !content.has_value()) {
        content = RegionF(); // whole window
    }

    bool bound = false;
    const QUuid id = w->internalId();
    for (const auto &[handle, reg] : m_service.registrations()) {
        if (reg.window == id) {
            bound = true;
            break;
        }
    }
    const bool global = !forced && globallyEligible(w) && (content.has_value() || frame.has_value());

    if (!bound && !global && !forced) {
        releaseWindow(w);
        return;
    }

    WindowState &state = m_windows[w];
    state.content = content;
    state.frame = frame;
    state.forced = forced;
    state.global = global;
    rebuildShapes(w, state);

    if (state.shapes.empty() && !state.takeOver) {
        releaseWindow(w); // nothing of ours: stock blur handles the window
        return;
    }

    if (!state.item) {
        state.item = std::make_unique<BackgroundEffectItem>(w->windowItem());
    }
    int expand = expandForIterations(kawaseForStrength(m_plainStrength, 1.0).iterations);
    for (const ResolvedShape &shape : state.shapes) {
        expand = std::max(expand, expandForIterations(kawaseForStrength(strengthForFrost(shape.material.frost), 1.0).iterations));
    }
    state.item->setPixelsToExpandRepaintsBelowOpaqueRegions(static_cast<uint32_t>(expand));
    state.item->setEffectBoundingRect(toRectF(state.effectBounds));
    ++m_stats.update;
    repaintShapes(w, state);
}

void GlassEffect::rebuildShapes(EffectWindow *w, WindowState &state) {
    const QRectF oldBounds = state.effectBounds;
    state.shapes.clear();
    state.plainRects.clear();
    state.lgMaterials.clear();

    const RegionF content = blurRegion(w, state);
    std::vector<QRectF> contentRects;
    for (const RectF &rect : content.rects()) {
        contentRects.push_back(toQRectF(rect));
    }
    const std::vector<Island> islands = findIslands(contentRects);
    std::vector<bool> claimed(islands.size(), false);
    const QPointF clientOffset = toQRectF(w->contentsRect()).topLeft();

    state.takeOver = false;
    auto addShape = [&state, &contentRects](const QRectF &rect, qreal radius, const Material &material) {
        if (rect.width() < 1.0 || rect.height() < 1.0) {
            return;
        }
        switch (material.mode) {
        case Material::Mode::Plain:
            // Keep the request's own region rects (rounded), not its square bounds.
            {
                bool any = false;
                for (const QRectF &piece : contentRects) {
                    if (rect.adjusted(-1, -1, 1, 1).contains(piece)) {
                        state.plainRects.push_back(piece);
                        any = true;
                    }
                }
                if (!any) {
                    state.plainRects.push_back(rect);
                }
                state.takeOver = true;
            }
            return;
        case Material::Mode::None:
            state.takeOver = true; // suppress stock blur there, draw nothing
            return;
        case Material::Mode::Glass:
            break;
        }
        state.shapes.push_back(ResolvedShape{
            .rect = rect,
            .radius = std::clamp(radius, 0.0, std::min(rect.width(), rect.height()) * 0.5),
            .material = material.scaled(),
        });
    };

    // Explicit requests first, in stable handle order.
    const QUuid id = w->internalId();
    for (const auto &[handle, reg] : m_service.registrations()) {
        if (reg.window != id) {
            continue;
        }
        const Material &material = reg.material;
        const qreal inset = std::clamp(material.inset, -kShapeInsetLimit, kShapeInsetLimit);
        // One piece of glass is drawn once, for the newest request: an older one is a leftover or
        // belongs to a twin window that hasn't shown up yet.
        auto superseded = [&](auto &&draws) {
            return std::ranges::any_of(m_service.registrations(), [&](const auto &entry) {
                return entry.second.window == id && entry.second.serial > reg.serial && draws(entry.second.material);
            });
        };
        if (material.shapes.empty()) {
            if (superseded([](const Material &newer) { return newer.shapes.empty(); })) {
                continue;
            }
            for (std::size_t i = 0; i < islands.size(); ++i) {
                if (!claimed[i]) {
                    claimed[i] = true;
                    addShape(islands[i].rect.adjusted(-inset, -inset, inset, inset), material.radius, material);
                }
            }
            continue;
        }
        for (const GlassShape &requested : material.shapes) {
            if (superseded([&requested](const Material &newer) {
                    return std::ranges::any_of(newer.shapes, [&requested](const GlassShape &shape) {
                        return sameGlass(requested, shape);
                    });
                })) {
                continue;
            }
            const QRectF wanted = requested.rect.translated(clientOffset);
            const int index = matchIsland(islands, wanted.adjusted(inset, inset, -inset, -inset));
            if (index >= 0 && !claimed[static_cast<std::size_t>(index)]) {
                // Geometry from the blur region: committed with the surface, so it never lags.
                claimed[static_cast<std::size_t>(index)] = true;
                const QRectF rect = islands[static_cast<std::size_t>(index)].rect.adjusted(-inset, -inset, inset, inset);
                addShape(rect, requested.radius, material);
            } else {
                addShape(wanted, requested.radius, material);
            }
        }
    }

    // Global mode: every remaining blur island becomes glass. The pointer response redraws the
    // whole shape on every pointer move, so by default it is kept to docks, panels, menus and
    // notifications rather than (often large) application windows.
    Material globalMaterial = m_globalMaterial;
    if (!m_pointerEffectsOnWindows && isAppWindow(w)) {
        globalMaterial.pointerLight = 0.0;
        globalMaterial.pointerBulge = 0.0;
    }
    if (state.global || state.forced) {
        for (std::size_t i = 0; i < islands.size(); ++i) {
            if (!claimed[i]) {
                claimed[i] = true;
                addShape(islands[i].rect, globalRadius(w, islands[i]), globalMaterial);
            }
        }
    }

    // Decoration blur.
    if (state.frame.has_value() && !state.frame->isEmpty()) {
        if ((state.global || state.forced) && m_globalDecorations) {
            Material material = globalMaterial;
            material.pointerBulge = 0.0;
            std::vector<QRectF> frameRects;
            for (const RectF &rect : state.frame->rects()) {
                frameRects.push_back(toQRectF(rect));
            }
            // The decoration is glass as one piece; its window content is drawn on top.
            QRectF bounds;
            for (const QRectF &rect : frameRects) {
                bounds = bounds.isNull() ? rect : bounds.united(rect);
            }
            const BorderRadius border = w->window()->borderRadius();
            const qreal radius = border.isNull() ? 0.0 : std::max(border.topLeft(), border.topRight());
            addShape(bounds, radius, material);
        } else {
            for (const RectF &rect : state.frame->rects()) {
                state.plainRects.push_back(toQRectF(rect));
            }
        }
    }

    // Whatever blur is left keeps a stock-looking frosted blur (we take over the whole window).
    // Islands claimed by a request (any mode) are handled above.
    for (const QRectF &rect : contentRects) {
        bool covered = false;
        for (std::size_t i = 0; i < islands.size() && !covered; ++i) {
            covered = claimed[i] && islands[i].rect.adjusted(-1, -1, 1, 1).contains(rect);
        }
        for (const ResolvedShape &shape : state.shapes) {
            covered = covered || shape.rect.intersects(rect);
        }
        if (!covered) {
            state.plainRects.push_back(rect);
        }
    }
    if (state.shapes.empty() && !state.takeOver) {
        state.plainRects.clear(); // nothing of ours: leave the window to stock blur
    }

    // Sync shimmer & one-shot ripple requests from the active shapes onto WindowState.
    bool wantShimmer = false;
    for (const ResolvedShape &shape : state.shapes) {
        if (shape.material.shimmerActive) {
            wantShimmer = true;
            state.shimmerPeriodSeconds = static_cast<float>(shape.material.shimmerDurationMs) / 1000.0F;
            state.effects.shimmer_tint = LgColor{
                .r = static_cast<float>(shape.material.shimmerColor.redF()),
                .g = static_cast<float>(shape.material.shimmerColor.greenF()),
                .b = static_cast<float>(shape.material.shimmerColor.blueF()),
                .a = static_cast<float>(shape.material.shimmerColor.alphaF()),
            };
        }
        if (shape.material.rippleSeq > state.lastRippleSeq) {
            state.lastRippleSeq = shape.material.rippleSeq;
            state.rippleDurationSeconds = static_cast<float>(shape.material.rippleDurationMs) / 1000.0F;
            state.effects.ripple_origin_x = static_cast<float>(shape.material.rippleOriginX);
            state.effects.ripple_origin_y = static_cast<float>(shape.material.rippleOriginY);
            state.effects.ripple_tint = LgColor{
                .r = static_cast<float>(shape.material.rippleColor.redF()),
                .g = static_cast<float>(shape.material.rippleColor.greenF()),
                .b = static_cast<float>(shape.material.rippleColor.blueF()),
                .a = static_cast<float>(shape.material.rippleColor.alphaF()),
            };
            state.effects.ripple_progress = 0.002F;
            state.effectsAnimating = true;
        }
    }
    if (wantShimmer != state.shimmerActive) {
        state.shimmerActive = wantShimmer;
        state.effectsAnimating = true;
    }

    // Capture + draw extent, clamped to the window (KWin clamps the item to it anyway).
    QRectF bounds;
    const qreal plainExpand = expandForIterations(kawaseForStrength(m_plainStrength, 1.0).iterations);
    for (const ResolvedShape &shape : state.shapes) {
        const qreal frostExpand = expandForIterations(kawaseForStrength(strengthForFrost(shape.material.frost), 1.0).iterations);
        const qreal margin = std::max(shape.material.sampleMargin() + frostExpand, shape.material.drawMargin());
        const QRectF grown = shape.rect.adjusted(-margin, -margin, margin, margin);
        bounds = bounds.isNull() ? grown : bounds.united(grown);
    }
    for (const QRectF &rect : state.plainRects) {
        const QRectF grown = rect.adjusted(-plainExpand, -plainExpand, plainExpand, plainExpand);
        bounds = bounds.isNull() ? grown : bounds.united(grown);
    }
    QRectF sample;
    for (const ResolvedShape &shape : state.shapes) {
        const qreal frostExpand = expandForIterations(kawaseForStrength(strengthForFrost(shape.material.frost), 1.0).iterations);
        const qreal margin = shape.material.sampleMargin() + frostExpand;
        const QRectF grown = shape.rect.adjusted(-margin, -margin, margin, margin);
        sample = sample.isNull() ? grown : sample.united(grown);
    }
    state.sampleBounds = sample;
    const QSizeF size = toQRectF(w->frameGeometry()).size();
    state.effectBounds = bounds.intersected(QRectF(QPointF(0, 0), size));
    if (state.effectBounds != oldBounds && !oldBounds.isEmpty()) {
        effects->addRepaint(toRectF(oldBounds.translated(w->pos())));
    }
}

void GlassEffect::repaintShapes(EffectWindow *w, const WindowState &state) {
    if (!state.effectBounds.isEmpty()) {
        effects->addRepaint(toRectF(state.effectBounds.translated(w->pos())));
    }
}

// -----------------------------------------------------------------------------
// Registrations
// -----------------------------------------------------------------------------

int GlassEffect::scoreCandidate(const EffectWindow *w, const Registration &reg) const {
    namespace m = protocol::match;
    if (w->isDeleted()) {
        return -1;
    }
    const QString uuid = reg.match.value(QString(m::kWindowUuid)).toString();
    if (!uuid.isEmpty()) {
        // Even with a UUID the window must belong to the caller.
        return (w->internalId() == QUuid::fromString(uuid) && reg.pid && w->pid() == *reg.pid) ? 100 : -1;
    }
    if (!reg.pid || w->pid() != *reg.pid) {
        return -1;
    }
    int score = 0;
    if (hasBlurRequest(w)) {
        score += 4;
    }
    const auto width = reg.match.value(QString(m::kWidth));
    const auto height = reg.match.value(QString(m::kHeight));
    if (width.isValid() && height.isValid()) {
        const QSizeF frameSize = toQRectF(w->frameGeometry()).size();
        const QSizeF clientSize = toQRectF(w->contentsRect()).size();
        auto close = [&](const QSizeF &size) {
            return std::abs(size.width() - width.toDouble()) <= 1.5 && std::abs(size.height() - height.toDouble()) <= 1.5;
        };
        score += (close(frameSize) || close(clientSize)) ? 8 : -4;
    }
    if (isAtPosition(w, reg.match)) {
        score += 8;
    }
    const QString type = reg.match.value(QString(m::kWindowType)).toString();
    if (!type.isEmpty()) {
        score += matchesWindowType(w, type) ? 3 : -3;
    }
    const QString appId = reg.match.value(QString(m::kAppId)).toString();
    if (!appId.isEmpty() && sameClass(w, {appId})) {
        score += 2;
    }
    const QString tag = reg.match.value(QString(m::kTag)).toString();
    if (!tag.isEmpty()) {
        score += w->tag() == tag ? 3 : -3;
    }
    const QString title = reg.match.value(QString(m::kTitle)).toString();
    if (!title.isEmpty() && w->caption() == title) {
        score += 1;
    }
    return score;
}

bool GlassEffect::contested(const QUuid &id, const Registration &reg) const {
    return std::ranges::any_of(m_service.registrations(), [&](const auto &entry) {
        const Registration &other = entry.second;
        return other.serial != reg.serial && other.window == id && sameGlass(other.material, reg.material);
    });
}

void GlassEffect::resolveRegistrations() {
    QStringList handles;
    for (const auto &[handle, reg] : m_service.registrations()) {
        // Bound requests are looked at again only when they may be on the wrong window.
        if (reg.pid && (reg.window.isNull() || reg.match.contains(QString(protocol::match::kX)) || contested(reg.window, reg))) {
            handles.append(handle);
        }
    }
    if (handles.isEmpty()) {
        return;
    }
    const auto windows = effects->stackingOrder();
    for (const QString &handle : std::as_const(handles)) {
        const Registration *reg = m_service.find(handle);
        if (!reg) {
            continue;
        }
        std::vector<WindowCandidate> candidates;
        for (const EffectWindow *w : windows) {
            if (const int score = scoreCandidate(w, *reg); score >= 0) {
                candidates.push_back(WindowCandidate{
                    .window = w->internalId(),
                    .score = score,
                    .contested = contested(w->internalId(), *reg),
                    .atPosition = isAtPosition(w, reg->match),
                });
            }
        }
        const QUuid previous = reg->window;
        const QUuid picked = pickWindow(candidates, previous);
        if (picked.isNull() || picked == previous) {
            continue;
        }
        m_service.bind(handle, picked);
        for (const QUuid &id : {previous, picked}) {
            if (EffectWindow *w = id.isNull() ? nullptr : effects->findWindow(id)) {
                updateWindow(w);
            }
        }
    }
}

void GlassEffect::onRegistrationChanged(const QString &handle) {
    const Registration *reg = m_service.find(handle);
    if (reg && !reg->window.isNull()) {
        if (EffectWindow *w = effects->findWindow(reg->window)) {
            updateWindow(w);
            resolveRegistrations();
            return;
        }
        m_service.unbind(handle);
    }
    resolveRegistrations();
    // A removed registration may have been the reason a window was ours.
    std::vector<EffectWindow *> windows;
    windows.reserve(m_windows.size());
    for (const auto &[w, state] : m_windows) {
        windows.push_back(w);
    }
    for (EffectWindow *w : windows) {
        updateWindow(w);
    }
}

// -----------------------------------------------------------------------------
// Pointer
// -----------------------------------------------------------------------------

void GlassEffect::slotMouseChanged(const QPointF &pos) {
    for (auto &[w, state] : m_windows) {
        bool reactive = false;
        bool inside = false;
        const QPointF local = pos - w->pos();
        for (const ResolvedShape &shape : state.shapes) {
            if (!shape.material.reactsToPointer()) {
                continue;
            }
            reactive = true;
            if (shape.rect.adjusted(-kPointerHitMargin, -kPointerHitMargin, kPointerHitMargin, kPointerHitMargin).contains(local)) {
                inside = true;
            }
        }
        if (!reactive || w->isMinimized() || !w->isOnCurrentDesktop()) {
            continue;
        }
        const qreal target = inside ? 1.0 : 0.0;
        const bool moved = inside && local != state.pointer;
        if (inside) {
            state.pointer = local;
        }
        if (target != state.pointerTarget || moved) {
            state.pointerTarget = target;
            if (m_lastFrame == std::chrono::steady_clock::time_point{}) {
                m_lastFrame = std::chrono::steady_clock::now();
            }
            ++m_stats.pointer;
            repaintShapes(w, state);
        }
    }
}

// -----------------------------------------------------------------------------
// Painting
// -----------------------------------------------------------------------------

void GlassEffect::prePaintScreen(ScreenPrePaintData &data) {
    m_currentView = data.view;
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = m_lastFrame == std::chrono::steady_clock::time_point{}
        ? std::chrono::steady_clock::duration::zero()
        : std::min<std::chrono::steady_clock::duration>(now - m_lastFrame, std::chrono::milliseconds(100));
    m_lastFrame = now;
    const auto dtSeconds = static_cast<float>(std::chrono::duration<double>(elapsed).count());
    const qreal step = std::chrono::duration<qreal>(elapsed) / std::chrono::duration<qreal>(kPointerFade);
    for (auto &[w, state] : m_windows) {
        if (state.pointerStrength < state.pointerTarget) {
            state.pointerStrength = std::min(state.pointerTarget, state.pointerStrength + step);
        } else if (state.pointerStrength > state.pointerTarget) {
            state.pointerStrength = std::max(state.pointerTarget, state.pointerStrength - step);
        }
        const bool shimmerMore = lg_effects_step_shimmer(
            &state.effects, state.shimmerActive ? 1U : 0U, dtSeconds, state.shimmerPeriodSeconds) != 0U;
        const bool rippleMore = lg_effects_step_ripple(
            &state.effects, dtSeconds, state.rippleDurationSeconds) != 0U;
        state.effectsAnimating = shimmerMore || rippleMore;
    }
    effects->prePaintScreen(data);
}

bool GlassEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport, int mask, const Region &deviceRegion, LogicalOutput *screen) {
    m_frameDamage = deviceRegion;
    ++m_stats.frames;
    const bool painted = effects->paintScreen(renderTarget, viewport, mask, deviceRegion, screen);
    refreshBackdrops(viewport, deviceRegion);
    return painted;
}

void GlassEffect::refreshBackdrops(const RenderViewport &viewport, const Region &deviceRegion) {
    quint64 &seen = m_viewDamageSerial[m_currentView];
    const quint64 since = seen;
    seen = m_damageSerial;
    if (m_windows.empty() || m_damagedWindows.empty()) {
        m_damagedWindows.clear();
        return;
    }

    // What this output really repainted, in logical px. A window's damage signal says nothing about
    // where it changed, so a blinking cursor at the far end of a maximized window used to repaint
    // every glass surface whose margin the window overlaps. The glass is redrawn on the next frame:
    // one frame of lag on content seen only through the refraction margin.
    const Region damage = deviceRegion == Region::infinite()
        ? Region(viewport.renderRect().roundedOut())
        : viewport.mapFromDeviceCoordinatesAligned(deviceRegion);
    for (const auto &[other, serial] : m_damagedWindows) {
        if (serial <= since) {
            continue;
        }
        const Region changed = damage & other->expandedGeometry().roundedOut();
        if (changed.isEmpty()) {
            continue;
        }
        for (auto &[w, state] : m_windows) {
            if (w == other || state.sampleBounds.isEmpty()) {
                continue;
            }
            // Only the margin beyond our own window: inside it KWin repaints us anyway.
            const Rect sample = toRectF(state.sampleBounds.translated(w->pos())).roundedOut();
            const Region margin = Region(sample) - w->frameGeometry().roundedIn();
            if (changed.intersects(margin)) {
                ++m_stats.margin;
                repaintShapes(w, state);
            }
        }
    }

    // Forget damage every view has seen.
    quint64 oldest = m_damageSerial;
    for (const auto &[view, serial] : m_viewDamageSerial) {
        oldest = std::min(oldest, serial);
    }
    std::erase_if(m_damagedWindows, [oldest](const auto &entry) {
        return entry.second <= oldest;
    });
}

void GlassEffect::releaseIdleRenderData() {
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastIdleSweep < std::chrono::seconds(1)) {
        return;
    }
    m_lastIdleSweep = now;
    bool current = false;
    for (auto &[w, state] : m_windows) {
        std::erase_if(state.render, [&](auto &entry) {
            if (now - entry.second.lastUsed < kRenderDataIdle) {
                return false;
            }
            if (!current) {
                effects->makeOpenGLContextCurrent(); // the textures are deleted below
                current = true;
            }
            return true;
        });
    }
}

void GlassEffect::backdropChanged(EffectWindow *other, const QRectF &extraArea) {
    if (m_windows.empty() || !other) {
        return;
    }
    const QRectF area = toQRectF(other->expandedGeometry()).united(extraArea);
    for (auto &[w, state] : m_windows) {
        if (w == other || state.sampleBounds.isEmpty()) {
            continue;
        }
        const QRectF sample = state.sampleBounds.translated(w->pos());
        const QRectF window = toQRectF(w->frameGeometry());
        // Inside our own window KWin already repaints us (BackgroundEffectItem); only react to
        // changes in the margin the refraction reaches beyond it.
        if (area.intersects(sample) && !window.contains(area.intersected(sample))) {
            ++m_stats.backdrop;
            repaintShapes(w, state);
        }
    }
}

void GlassEffect::postPaintScreen() {
    bool animating = false;
    for (auto &[w, state] : m_windows) {
        if (state.pointerStrength != state.pointerTarget || state.effectsAnimating) {
            animating = true;
            ++m_stats.fade;
            repaintShapes(w, state);
        }
    }
    if (!animating) {
        // Idle: forget the clock so the next fade starts from a fresh timestamp.
        m_lastFrame = {};
    }
    releaseIdleRenderData();
    effects->postPaintScreen();
}

bool GlassEffect::shouldRender(const EffectWindow *w, int mask, const WindowPaintData &data) const {
    if (effects->activeFullScreenEffect() && !w->data(WindowForceBlurRole).toBool()) {
        return false;
    }
    if (w->isDesktop()) {
        return false;
    }
    const bool scaled = !qFuzzyCompare(data.xScale(), 1.0) || !qFuzzyCompare(data.yScale(), 1.0);
    const bool translated = data.xTranslation() != 0.0 || data.yTranslation() != 0.0;
    // Slides (pure translation) are rendered; any other transform falls back like stock blur.
    // KWin passes paint masks as int.
    if ((scaled || ((mask & PAINT_WINDOW_TRANSFORMED) && !translated)) && !w->data(WindowForceBlurRole).toBool()) { // NOLINT(bugprone-signed-bitwise)
        return false;
    }
    return w->opacity() * data.opacity() > 0.0;
}

namespace {

/// Clears the "force blur/contrast" roles of a window for its lifetime, then restores them.
class ForcedRolesHidden {
public:
    explicit ForcedRolesHidden(EffectWindow *w)
        : m_window(w)
        , m_blur(w->data(WindowForceBlurRole))
        , m_contrast(w->data(WindowForceBackgroundContrastRole)) {
        if (m_blur.isValid()) {
            m_window->setData(WindowForceBlurRole, QVariant());
        }
        if (m_contrast.isValid()) {
            m_window->setData(WindowForceBackgroundContrastRole, QVariant());
        }
    }
    ~ForcedRolesHidden() {
        if (m_blur.isValid()) {
            m_window->setData(WindowForceBlurRole, m_blur);
        }
        if (m_contrast.isValid()) {
            m_window->setData(WindowForceBackgroundContrastRole, m_contrast);
        }
    }
    ForcedRolesHidden(const ForcedRolesHidden &) = delete;
    ForcedRolesHidden &operator=(const ForcedRolesHidden &) = delete;
    ForcedRolesHidden(ForcedRolesHidden &&) = delete;
    ForcedRolesHidden &operator=(ForcedRolesHidden &&) = delete;

private:
    EffectWindow *m_window;
    QVariant m_blur;
    QVariant m_contrast;
};

} // namespace

bool GlassEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask, const Region &deviceRegion, WindowPaintData &data) {
    auto it = m_windows.find(w);
    if (it != m_windows.end() && shouldRender(w, mask, data)
        && render(renderTarget, viewport, w, it->second, deviceRegion, data)) {
        // We drew the backdrop for this window: make stock blur (and forks of it) skip it.
        // Sliding Popups sets WindowForceBlurRole and WindowForceBackgroundContrastRole for the
        // whole slide, and stock Blur/Contrast honour those over PAINT_WINDOW_TRANSFORMED, so
        // without this they paint over the glass until the slide ends. Hide the roles only for the
        // downstream call (Blur and Contrast run inside it) and put the exact values back.
        const ForcedRolesHidden hidden(w);
        return effects->drawWindow(renderTarget, viewport, w, mask | PAINT_WINDOW_TRANSFORMED, deviceRegion, data); // NOLINT(bugprone-signed-bitwise): KWin's int paint mask
    }
    return effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool GlassEffect::ensureCapture(RenderData &data, const Rect &rect, const Rect &scaledRect, unsigned int format, Region &uncached) {
    const QSize size(scaledRect.width(), scaledRect.height());
    if (data.capture && data.captureRect == rect && data.capture->size() == size && data.capture->internalFormat() == format) {
        uncached = Region();
        return true;
    }
    auto capture = GLTexture::allocate(format, size);
    if (!capture) {
        return false;
    }
    capture->setFilter(GL_LINEAR);
    capture->setWrapMode(GL_CLAMP_TO_EDGE);
    auto framebuffer = std::make_unique<GLFramebuffer>(capture.get());
    if (!framebuffer->valid()) {
        return false;
    }
    EglContext::currentContext()->pushFramebuffer(framebuffer.get());
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    EglContext::currentContext()->popFramebuffer();

    // The capture is registered to the screen, so whatever the old one held where the two overlap is
    // still the backdrop there: carry it over instead of starting from transparent black.
    uncached = Region(rect);
    if (data.captureFramebuffer && data.capture && data.capture->internalFormat() == format) {
        const Rect overlap = data.captureRect.intersected(rect);
        const qreal sx = static_cast<qreal>(data.capture->width()) / std::max(1, data.captureRect.width());
        const qreal sy = static_cast<qreal>(data.capture->height()) / std::max(1, data.captureRect.height());
        const qreal dx = static_cast<qreal>(size.width()) / std::max(1, rect.width());
        const qreal dy = static_cast<qreal>(size.height()) / std::max(1, rect.height());
        if (!overlap.isEmpty() && qFuzzyCompare(sx, dx) && qFuzzyCompare(sy, dy)) {
            const Rect source = RectF((overlap.x() - data.captureRect.x()) * sx, (overlap.y() - data.captureRect.y()) * sy,
                overlap.width() * sx, overlap.height() * sy).rounded();
            const Rect destination = RectF((overlap.x() - rect.x()) * dx, (overlap.y() - rect.y()) * dy,
                overlap.width() * dx, overlap.height() * dy).rounded();
            GLFramebuffer::pushFramebuffer(data.captureFramebuffer.get());
            framebuffer->blitFromFramebuffer(source, destination, GL_NEAREST);
            GLFramebuffer::popFramebuffer();
            uncached = uncached - overlap;
        }
    }

    data.plain = {};
    data.captureFramebuffer = std::move(framebuffer);
    data.capture = std::move(capture);
    data.captureRect = rect;
    return true;
}

bool GlassEffect::ensureChain(BlurChain &chain, const QSize &size, std::size_t iterations, unsigned int format) {
    if (chain.textures.size() == iterations
        && (iterations == 0 || (chain.textures[0]->size() == size / 2 && chain.textures[0]->internalFormat() == format))) {
        return true;
    }
    chain = {};
    for (std::size_t i = 1; i <= iterations; ++i) {
        const QSize levelSize = (size / static_cast<qreal>(std::size_t{1} << i)).expandedTo(QSize(1, 1));
        auto texture = GLTexture::allocate(format, levelSize);
        if (!texture) {
            chain = {};
            return false;
        }
        texture->setFilter(GL_LINEAR);
        texture->setWrapMode(GL_CLAMP_TO_EDGE);
        auto framebuffer = std::make_unique<GLFramebuffer>(texture.get());
        if (!framebuffer->valid()) {
            chain = {};
            return false;
        }
        chain.textures.push_back(std::move(texture));
        chain.framebuffers.push_back(std::move(framebuffer));
    }
    return true;
}

void GlassEffect::runDualKawase(RenderData &data, BlurChain &chain, GLVertexBuffer *vbo, float offset) {
    if (chain.framebuffers.empty()) {
        return;
    }
    std::vector<GLFramebuffer *> fbos;
    fbos.push_back(data.captureFramebuffer.get());
    for (const auto &fbo : chain.framebuffers) {
        fbos.push_back(fbo.get());
    }
    const QSize size = data.capture->size();
    QMatrix4x4 projection;
    projection.ortho(QRectF(0.0, 0.0, size.width(), size.height()));

    ShaderManager::instance()->pushShader(m_shaders->downsample.get());
    m_shaders->downsample->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, projection);
    m_shaders->downsample->setUniform("offset", offset);
    for (std::size_t i = 1; i < fbos.size(); ++i) {
        GLTexture *read = fbos[i - 1]->colorAttachment();
        m_shaders->downsample->setUniform("halfpixel", QVector2D(0.5F / static_cast<float>(read->width()), 0.5F / static_cast<float>(read->height())));
        read->bind();
        GLFramebuffer::pushFramebuffer(fbos[i]);
        vbo->draw(GL_TRIANGLES, 0, 6);
    }
    ShaderManager::instance()->popShader();

    ShaderManager::instance()->pushShader(m_shaders->upsample.get());
    m_shaders->upsample->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, projection);
    m_shaders->upsample->setUniform("offset", offset);
    for (std::size_t i = fbos.size() - 1; i > 1; --i) {
        GLFramebuffer::popFramebuffer();
        GLTexture *read = fbos[i]->colorAttachment();
        m_shaders->upsample->setUniform("halfpixel", QVector2D(0.5F / static_cast<float>(read->width()), 0.5F / static_cast<float>(read->height())));
        read->bind();
        vbo->draw(GL_TRIANGLES, 0, 6);
    }
    ShaderManager::instance()->popShader();
    GLFramebuffer::popFramebuffer(); // level 1 stays the result
}

bool GlassEffect::render(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, WindowState &state, const Region &deviceRegion, WindowPaintData &data) {
    const qreal scale = viewport.scale();
    const QPointF origin = w->pos() + QPointF(data.xTranslation(), data.yTranslation());
    const QRectF item = state.effectBounds.translated(origin).intersected(toQRectF(viewport.renderRect()));
    if (item.isEmpty()) {
        return false;
    }

    // Logical capture rect: everything the shaders may sample, clamped to what KWin keeps fresh.
    const std::size_t plainIterations = kawaseForStrength(m_plainStrength, scale).iterations;
    int glassStrength = 0;
    for (const ResolvedShape &shape : state.shapes) {
        glassStrength = std::max(glassStrength, strengthForFrost(shape.material.frost));
    }
    const KawaseStep glassStep = glassStrength > 0 ? kawaseForStrength(glassStrength, scale) : KawaseStep{.iterations = 0, .offset = 0.0F};
    const KawaseStep plainStep = kawaseForStrength(m_plainStrength, scale);
    QRectF wanted;
    for (const ResolvedShape &shape : state.shapes) {
        const qreal margin = shape.material.sampleMargin() + expandForIterations(glassStep.iterations) / scale;
        const QRectF grown = shape.rect.translated(origin).adjusted(-margin, -margin, margin, margin);
        wanted = wanted.isNull() ? grown : wanted.united(grown);
    }
    for (const QRectF &rect : state.plainRects) {
        const qreal margin = expandForIterations(plainIterations) / scale;
        const QRectF grown = rect.translated(origin).adjusted(-margin, -margin, margin, margin);
        wanted = wanted.isNull() ? grown : wanted.united(grown);
    }
    // Capture beyond our window too (deep refraction); refreshBackdrops() keeps that area fresh.
    const RectF renderRect = viewport.renderRect();
    const Rect needed = toRectF(wanted.intersected(toQRectF(renderRect))).roundedOut();
    if (needed.isEmpty()) {
        return false;
    }
    RenderData &rd = state.render[m_currentView];
    rd.lastUsed = std::chrono::steady_clock::now();
    // Keep the current capture while it still covers what the shaders need and is not much larger:
    // a growing dock pill or a moving window then reuses its textures instead of reallocating them
    // (and the Rust blur chain sized from them) on every frame.
    Rect captureRect = rd.captureRect;
    const auto area = [](const Rect &r) {
        return static_cast<qreal>(r.width()) * static_cast<qreal>(r.height());
    };
    if (!rd.capture || !captureRect.contains(needed) || !renderRect.contains(RectF(captureRect))
        || area(captureRect) > kCaptureMaxOversize * area(needed)) {
        const qreal mx = std::max(kCaptureSlackMin, needed.width() * kCaptureSlack);
        const qreal my = std::max(kCaptureSlackMin, needed.height() * kCaptureSlack);
        captureRect = RectF(needed.x() - mx, needed.y() - my, needed.width() + 2 * mx, needed.height() + 2 * my)
                          .intersected(renderRect)
                          .roundedIn();
        captureRect = captureRect.united(needed); // roundedIn() must never cut into what is needed
    }
    const Rect scaledCapture = captureRect.scaled(scale).rounded();
    const Rect deviceCapture = viewport.mapToDeviceCoordinates(RectF(captureRect)).rounded();
    const QSize texSize = scaledCapture.size();
    if (texSize.isEmpty()) {
        return false;
    }

    // Paint-region clip in capture-local device px (same convention as KWin's blur).
    const bool infinite = deviceRegion == Region::infinite();
    std::vector<RectF> &clips = m_scratchDeviceClips;
    clips.clear();
    if (!infinite) {
        for (const Rect &clip : deviceRegion.rects()) {
            const RectF local = RectF(clip).translated(-deviceCapture.x(), -deviceCapture.y());
            if (!local.intersected(RectF(0, 0, texSize.width(), texSize.height())).isEmpty()) {
                clips.push_back(local);
            }
        }
        if (clips.empty()) {
            return true; // nothing of ours is repainted, but keep stock blur off this window
        }
    }

    GLenum format = GL_RGBA8;
    if (renderTarget.texture()) {
        format = renderTarget.texture()->internalFormat();
    }
    Region uncached;
    if (!ensureCapture(rd, captureRect, scaledCapture, format, uncached)
        || !ensureChain(rd.plain, texSize, state.plainRects.empty() ? 0 : plainStep.iterations, format)) {
        qCWarning(FLUCTUS_GLASS) << "Failed to allocate offscreen textures";
        state.render.erase(m_currentView);
        return false;
    }

    // Fetch the backdrop behind us. Everything repainted this frame (not just our own paint
    // region) already holds the windows below us; the rest of the capture is the cache from
    // earlier frames, kept fresh by BackgroundEffectItem (inside the window) and refreshBackdrops().
    const Region frameDirty = viewport.mapFromDeviceCoordinatesContained(m_frameDamage);
    const Region dirty = frameDirty & captureRect;
    for (const Rect &dirtyRect : dirty.rects()) {
        const Rect destination = dirtyRect.scaled(scale).rounded().translated(-scaledCapture.x(), -scaledCapture.y());
        rd.captureFramebuffer->blitFromRenderTarget(renderTarget, viewport, dirtyRect, destination);
    }
    // Pixels the cache cannot vouch for: a fresh capture's area without carried-over pixels, and
    // spare capture area the shaders start sampling now (it was not kept fresh while unused).
    // Repaint them so the next frame captures them; this frame uses what the cache has.
    Region stale = uncached | (Region(needed) - rd.lastNeeded);
    stale = stale - frameDirty;
    rd.lastNeeded = needed;
    if (!stale.isEmpty()) {
        ++m_stats.stale;
        effects->addRepaint(stale);
    }

    ++m_stats.renders;
    const QSizeF texSizeF(texSize);
    const QPointF captureOrigin(scaledCapture.x(), scaledCapture.y());
    auto toLocal = [&](const QRectF &logical) {
        const QRectF device(logical.x() * scale - captureOrigin.x(), logical.y() * scale - captureOrigin.y(),
            logical.width() * scale, logical.height() * scale);
        return toRectF(device.intersected(QRectF(QPointF(0, 0), texSizeF)));
    };
    const QRectF itemClip = item;
    const auto opacity = static_cast<float>(w->opacity() * data.opacity());
    QMatrix4x4 projection = viewport.projectionMatrix();
    projection.translate(static_cast<float>(scaledCapture.x()), static_cast<float>(scaledCapture.y()));

    // Plain frosted blur (stock look) for the rest of the blur region.
    if (!state.plainRects.empty() && !rd.plain.textures.empty()) {
        std::vector<GLVertex2D> &vertices = m_scratchVertices;
        vertices.clear();
        appendQuad(vertices, RectF(0, 0, texSize.width(), texSize.height()), texSizeF);
        const int plainStart = static_cast<int>(vertices.size());
        for (const QRectF &rect : state.plainRects) {
            appendClipped(vertices, toLocal(rect.translated(origin).intersected(itemClip)), clips, infinite, texSizeF);
        }
        const int plainCount = static_cast<int>(vertices.size()) - plainStart;
        if (plainCount > 0) {
            GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
            vbo->reset();
            vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
            if (auto mapped = vbo->map<GLVertex2D>(vertices.size())) {
                std::ranges::copy(vertices, mapped->begin());
                vbo->unmap();
            } else {
                qCWarning(FLUCTUS_GLASS) << "Failed to map vertex buffer";
                return false;
            }
            vbo->bindArrays();

            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            runDualKawase(rd, rd.plain, vbo, plainStep.offset);
            GLShader *shader = m_shaders->plain.get();
            ShaderManager::instance()->pushShader(shader);
            GLTexture *read = rd.plain.textures[0].get();
            shader->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, projection);
            shader->setUniform("colorMatrix", saturationMatrix(m_plainSaturation));
            shader->setUniform("halfpixel", QVector2D(0.5F / static_cast<float>(read->width()), 0.5F / static_cast<float>(read->height())));
            shader->setUniform("offset", plainStep.offset);
            shader->setUniform("opacity", opacity);
            read->bind();
            vbo->draw(GL_TRIANGLES, plainStart, plainCount);
            ShaderManager::instance()->popShader();
            glDisable(GL_BLEND);
            vbo->unbindArrays();
        }
    }

    // Zero-copy Liquid Glass pass via standalone Rust `liquidglass` staticlib (`lg_gl_render`).
    if (!state.shapes.empty() && m_rustRenderer) {
        const ColorDescription &targetDesc = *renderTarget.colorDescription();
        const QVector3D white = mappedColor(Qt::white, targetDesc).toVector3D();
        const auto s = static_cast<float>(scale);

        // Color-space mapping of the material colors only changes with the shapes or the output.
        if (state.lgMaterials.size() != state.shapes.size() || !(state.lgSpace == renderTarget.colorDescription())) {
            state.lgMaterials.clear();
            state.lgMaterials.reserve(state.shapes.size());
            for (const ResolvedShape &shape : state.shapes) {
                state.lgMaterials.push_back(toLgMaterial(shape.material, targetDesc));
            }
            state.lgSpace = renderTarget.colorDescription();
        }

        m_scratchShapes.clear();
        m_scratchShapes.reserve(state.shapes.size());
        for (std::size_t i = 0; i < state.shapes.size(); ++i) {
            const ResolvedShape &shape = state.shapes[i];
            const QRectF global = shape.rect.translated(origin);
            const QRectF local(global.x() * scale - captureOrigin.x(), global.y() * scale - captureOrigin.y(),
                global.width() * scale, global.height() * scale);
            const QPointF pointer = (state.pointer - shape.rect.topLeft()) * scale;
            m_scratchShapes.push_back(LgShape{
                .rect = LgRect{
                    .x = static_cast<float>(local.x()),
                    .y = static_cast<float>(local.y()),
                    .width = static_cast<float>(local.width()),
                    .height = static_cast<float>(local.height()),
                },
                .radius = static_cast<float>(shape.radius) * s,
                .opacity = opacity,
                .scale = s,
                .material = state.lgMaterials[i],
                .pointer = LgPointerState{
                    .x = static_cast<float>(pointer.x()),
                    .y = static_cast<float>(pointer.y()),
                    .strength = static_cast<float>(state.pointerStrength),
                },
                .effects = state.effects,
            });
        }

        // Clip glass quads to the window's effect bounds intersected with KWin's damage region.
        const RectF itemLocal = toLocal(itemClip);
        m_scratchClips.clear();
        if (infinite) {
            if (!itemLocal.isEmpty()) {
                m_scratchClips.push_back(LgRect{
                    .x = static_cast<float>(itemLocal.x()),
                    .y = static_cast<float>(itemLocal.y()),
                    .width = static_cast<float>(itemLocal.width()),
                    .height = static_cast<float>(itemLocal.height()),
                });
            }
        } else {
            for (const RectF &clip : clips) {
                const RectF piece = clip.intersected(itemLocal);
                if (!piece.isEmpty()) {
                    m_scratchClips.push_back(LgRect{
                        .x = static_cast<float>(piece.x()),
                        .y = static_cast<float>(piece.y()),
                        .width = static_cast<float>(piece.width()),
                        .height = static_cast<float>(piece.height()),
                    });
                }
            }
        }

        if (!m_scratchClips.empty()) {
            GLint currentDrawFbo = 0;
            glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &currentDrawFbo);
            const uint32_t targetFbo = renderTarget.framebuffer()
                ? renderTarget.framebuffer()->handle()
                : static_cast<uint32_t>(currentDrawFbo);
            const LgPixelFormat lgFmt = toLgPixelFormat(format);

            LgRenderParams params{};
            params.backdrop = LgBackdropDesc{
                .texture_id = rd.capture->texture(),
                .width = static_cast<uint32_t>(texSize.width()),
                .height = static_cast<uint32_t>(texSize.height()),
                .uv_rect = {0.0F, 0.0F, 1.0F, 1.0F},
                .y_origin = LG_Y_ORIGIN_BOTTOM_LEFT,
                .format = lgFmt,
            };
            params.target = LgTargetDesc{
                .fbo_id = targetFbo,
                .viewport = LgRectI{.x = 0, .y = 0, .width = 0, .height = 0}, // preserve KWin's active GL viewport
                .projection = {},
                .use_custom_projection = 1,
                .premultiplied_output = 1,
                .y_origin = LG_Y_ORIGIN_BOTTOM_LEFT,
                .format = lgFmt,
                .reference_white = {white.x(), white.y(), white.z()},
                .clip_rects = m_scratchClips.data(),
                .clip_rect_count = static_cast<uint32_t>(m_scratchClips.size()),
            };
            std::copy_n(projection.constData(), 16, std::begin(params.target.projection));
            params.shapes = m_scratchShapes.data();
            params.shape_count = static_cast<uint32_t>(m_scratchShapes.size());

            if (const LgStatus st = lg_gl_render(m_rustRenderer, &params); st != LG_STATUS_OK) {
                qCWarning(FLUCTUS_GLASS) << "lg_gl_render failed with status" << static_cast<int>(st);
                return false;
            }
        }
    }

    return true;
}

QString GlassEffect::debug(const QString &parameter) const {
    // qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.debug fluctusglass "pointer 640 400"
    // simulates the pointer (for headless tests); "stats" reports what repainted the glass since the
    // last "stats" call (and resets it); "state" dumps the tracked windows.
    const QStringList args = parameter.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (args.size() == 1 && args[0] == QLatin1String("stats")) {
        const auto now = std::chrono::steady_clock::now();
        const double seconds = std::chrono::duration<double>(now - m_statsSince).count();
        const Stats s = std::exchange(m_stats, Stats{});
        m_statsSince = now;
        return QStringLiteral("seconds=%1 frames=%2 renders=%3 pointer=%4 fade=%5 margin=%6 backdrop=%7 stale=%8 update=%9")
            .arg(seconds, 0, 'f', 1)
            .arg(s.frames)
            .arg(s.renders)
            .arg(s.pointer)
            .arg(s.fade)
            .arg(s.margin)
            .arg(s.backdrop)
            .arg(s.stale)
            .arg(s.update);
    }
    if (args.size() == 3 && args[0] == QLatin1String("pointer")) {
        // Effect::debug() is const in KWin's API; this test hook drives the pointer state.
        auto *self = const_cast<GlassEffect *>(this); // NOLINT(cppcoreguidelines-pro-type-const-cast)
        self->slotMouseChanged(QPointF(args[1].toDouble(), args[2].toDouble()));
        return QStringLiteral("ok");
    }
    QString out;
    for (const auto &[w, state] : m_windows) {
        out += QStringLiteral("%1 type=%6 shapes=%2 plain=%3 global=%4 pointer=%5\n")
                   .arg(w->windowClass())
                   .arg(state.shapes.size())
                   .arg(state.plainRects.size())
                   .arg(state.global)
                   .arg(state.pointerStrength)
                   .arg(static_cast<int>(w->windowType()));
        // Where an automatic radius comes from: the region's islands, or KWin's border radius.
        const BorderRadius border = w->window()->borderRadius();
        out += QStringLiteral("  regionRects=%1 borderRadius=%2,%3,%4,%5\n")
                   .arg(blurRegion(w, state).rects().size())
                   .arg(border.topLeft()).arg(border.topRight()).arg(border.bottomLeft()).arg(border.bottomRight());
        std::vector<QRectF> rects;
        for (const RectF &rect : blurRegion(w, state).rects()) {
            rects.push_back(toQRectF(rect));
        }
        for (const Island &island : findIslands(rects)) {
            out += QStringLiteral("  island=%1,%2 %3x%4 corners=%5,%6,%7,%8 radius=%9\n")
                       .arg(island.rect.x()).arg(island.rect.y()).arg(island.rect.width()).arg(island.rect.height())
                       .arg(island.corners[0]).arg(island.corners[1]).arg(island.corners[2]).arg(island.corners[3])
                       .arg(island.radius);
        }
        for (const ResolvedShape &shape : state.shapes) {
            out += QStringLiteral("  rect=%1,%2 %3x%4 radius=%5 frost=%6\n")
                       .arg(shape.rect.x()).arg(shape.rect.y()).arg(shape.rect.width()).arg(shape.rect.height())
                       .arg(shape.radius).arg(shape.material.frost);
        }
    }
    return out.isEmpty() ? QStringLiteral("no glass windows") : out;
}

bool GlassEffect::isActive() const {
    return m_valid && !m_windows.empty() && !effects->isScreenLocked();
}

bool GlassEffect::blocksDirectScanout() const {
    return false;
}

bool GlassEffect::provides(Feature feature) {
    // In global mode we are the system blur: let fullscreen effects treat us as such.
    if (feature == Blur && m_globalMode) {
        return true;
    }
    return Effect::provides(feature);
}

} // namespace fluctus::glass
