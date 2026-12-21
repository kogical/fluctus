// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: GPL-3.0-or-later

#include "particlesservice.hpp"

#include "FluctusParticles/ParticlesProtocol.hpp"

#include <QDBusArgument>
#include <QSet>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusServiceWatcher>
#include <QLoggingCategory>

#include <algorithm>
#include <cmath>
#include <unordered_map>

Q_LOGGING_CATEGORY(FLUCTUS_PARTICLES_DBUS, "fluctus.particles.dbus", QtWarningMsg)

namespace fluctus::particles {

namespace {

struct ParsedContainment {
    int formFactor{-1};
    int location{-1};
    int lastScreen{-1};
    QString activityId;
    QMap<QString, QString> geometries; // key -> value (ItemGeometries-WxH / ItemGeometriesHorizontal)
    QMap<QString, QString> appletPlugins; // appletId -> plugin id
    QMap<QString, float> appletRadii;     // appletId -> cornerRadius
    QSet<QString> themedApplets;          // Fluctus cards set to the Plasma theme's surface
};

QString friendlyAppletLabel(const QString &pluginId, const QString &appletId) {
    if (pluginId == QLatin1String("com.kogical.fluctus.battery")) {
        return QStringLiteral("Fluctus Battery");
    }
    if (pluginId == QLatin1String("com.kogical.fluctus.updater")) {
        return QStringLiteral("Fluctus Updater");
    }
    if (pluginId == QLatin1String("com.kogical.fluctus.media")) {
        return QStringLiteral("Fluctus Media");
    }
    if (pluginId == QLatin1String("com.kogical.fluctus.dock")) {
        return QStringLiteral("Fluctus Dock");
    }
    if (!pluginId.isEmpty()) {
        QString tail = pluginId.section(QLatin1Char('.'), -1).trimmed();
        if (!tail.isEmpty()) {
            tail[0] = tail[0].toUpper();
            return tail;
        }
    }
    return QStringLiteral("Widget %1").arg(appletId);
}

/// Unwraps nested D-Bus `a{sv}` items that arrive inside `av` as `QDBusArgument`.
QVariantMap unpackVariantMap(const QVariant &value) {
    if (value.metaType().id() == QMetaType::QVariantMap) {
        return value.toMap();
    }
    if (value.metaType().id() == qMetaTypeId<QDBusArgument>()) {
        const auto arg = value.value<QDBusArgument>();
        if (arg.currentSignature() == QLatin1String("a{sv}")) {
            return qdbus_cast<QVariantMap>(arg);
        }
    }
    return {};
}

float clampFinite(const QVariant &v, float fallback, float lo, float hi) {
    bool ok = false;
    const double d = v.toDouble(&ok);
    if (!ok || !std::isfinite(d)) {
        return fallback;
    }
    return std::clamp(static_cast<float>(d), lo, hi);
}

uint8_t boolFlag(const QVariant &v, uint8_t fallback) {
    return v.isValid() ? static_cast<uint8_t>(v.toBool() ? 1 : 0) : fallback;
}

} // namespace

std::vector<PlasmoidCollider> parsePlasmaAppletsConfig(
    const QString &iniContent,
    const std::vector<OutputWorkArea> &outputs,
    const QString &activeActivityId) {
    QMap<QString, ParsedContainment> containments;
    QString currentContainment;
    QString currentApplet;
    bool inAppearance = false;

    const QStringList lines = iniContent.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            currentContainment.clear();
            currentApplet.clear();
            inAppearance = false;
            const QStringList parts = line.mid(1, line.size() - 2).split(QLatin1String("]["));
            if (parts.size() >= 2 && parts[0] == QLatin1String("Containments")) {
                currentContainment = parts[1];
                if (parts.size() >= 4 && parts[2] == QLatin1String("Applets")) {
                    currentApplet = parts[3];
                    inAppearance = parts.size() == 6
                        && parts[4] == QLatin1String("Configuration")
                        && parts[5] == QLatin1String("Appearance");
                }
            }
            continue;
        }
        if (currentContainment.isEmpty()) {
            continue;
        }
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) {
            continue;
        }
        const QString k = line.left(eq).trimmed();
        const QString v = line.mid(eq + 1).trimmed();
        ParsedContainment &c = containments[currentContainment];

        if (currentApplet.isEmpty()) {
            if (k == QLatin1String("formfactor")) {
                c.formFactor = v.toInt();
            } else if (k == QLatin1String("location")) {
                c.location = v.toInt();
            } else if (k == QLatin1String("lastScreen")) {
                c.lastScreen = v.toInt();
            } else if (k == QLatin1String("activityId")) {
                c.activityId = v;
            } else if (k.startsWith(QLatin1String("ItemGeometries"))) {
                c.geometries.insert(k, v);
            }
        } else if (!inAppearance && k == QLatin1String("plugin")) {
            c.appletPlugins.insert(currentApplet, v);
        } else if (inAppearance && k == QLatin1String("surfaceMaterial")) {
            if (v.toInt() == 2) {
                c.themedApplets.insert(currentApplet);
            }
        } else if (inAppearance && k == QLatin1String("cornerRadius")) {
            bool ok = false;
            const float rad = v.toFloat(&ok);
            if (ok && std::isfinite(rad)) {
                c.appletRadii.insert(currentApplet, std::clamp(rad, 0.0F, 64.0F));
            }
        }
    }

    std::vector<PlasmoidCollider> out;
    for (auto it = containments.cbegin(); it != containments.cend(); ++it) {
        const ParsedContainment &c = it.value();
        // Desktop containments have formfactor == 0 (Planar) and location == 0 (Floating/Desktop).
        if (c.formFactor != 0 || c.location != 0 || c.lastScreen < 0) {
            continue;
        }
        if (!activeActivityId.isEmpty() && !c.activityId.isEmpty() && c.activityId != activeActivityId) {
            continue;
        }

        const OutputWorkArea *matchedOutput = nullptr;
        for (const OutputWorkArea &o : outputs) {
            if (o.screenIndex == c.lastScreen) {
                matchedOutput = &o;
                break;
            }
        }
        if (!matchedOutput) {
            continue;
        }

        const QString exactKey = QStringLiteral("ItemGeometries-%1x%2")
                                     .arg(matchedOutput->screenSize.width())
                                     .arg(matchedOutput->screenSize.height());
        QString geoStr = c.geometries.value(exactKey);
        if (geoStr.isEmpty()) {
            geoStr = c.geometries.value(QStringLiteral("ItemGeometriesHorizontal"));
        }
        if (geoStr.isEmpty()) {
            continue;
        }

        const QStringList entries = geoStr.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (const QString &entry : entries) {
            const qsizetype colon = entry.indexOf(QLatin1Char(':'));
            if (colon <= 0) {
                continue;
            }
            const QString idToken = entry.left(colon).trimmed();
            const QString appletId = idToken.startsWith(QLatin1String("Applet-"))
                ? idToken.mid(7)
                : idToken;
            if (appletId.isEmpty()) {
                continue;
            }
            const QStringList nums = entry.mid(colon + 1).split(QLatin1Char(','));
            if (nums.size() < 4) {
                continue;
            }
            bool okX = false;
            bool okY = false;
            bool okW = false;
            bool okH = false;
            const float rx = nums[0].toFloat(&okX);
            const float ry = nums[1].toFloat(&okY);
            const float rw = nums[2].toFloat(&okW);
            const float rh = nums[3].toFloat(&okH);
            if (!okX || !okY || !okW || !okH || rw < 24.0F || rh < 24.0F) {
                continue;
            }

            const QString pluginId = c.appletPlugins.value(appletId);
            const bool isComicOrImage = pluginId.contains(QLatin1String("comic"), Qt::CaseInsensitive)
                || pluginId.contains(QLatin1String("frame"), Qt::CaseInsensitive);
            const bool isFluctusCard = pluginId.startsWith(QLatin1String("com.kogical.fluctus."));
            const float defaultRadius = isComicOrImage ? 0.0F : (isFluctusCard ? 22.0F : 10.0F);
            const float radius = c.appletRadii.contains(appletId)
                ? c.appletRadii.value(appletId)
                : defaultRadius;
            // Plasma's BasicAppletContainer fills the full ItemGeometries rect (and Fluctus glass
            // cards use NoBackground with anchors.fill: parent), so no extra inset is needed.
            const float x = static_cast<float>(matchedOutput->workAreaOrigin.x()) + rx;
            const float y = static_cast<float>(matchedOutput->workAreaOrigin.y()) + ry;
            const float w = std::max(16.0F, rw);
            const float h = std::max(16.0F, rh);

            const QString key = QStringLiteral("plasmoid:%1").arg(appletId);
            const QByteArray keyUtf8 = key.toUtf8();
            out.push_back(PlasmoidCollider{
                .key = key,
                .label = friendlyAppletLabel(pluginId, appletId),
                .id = protocol::stableColliderId(std::string_view(keyUtf8.constData(), static_cast<std::size_t>(keyUtf8.size()))),
                .x = x,
                .y = y,
                .width = w,
                .height = h,
                .radius = radius,
                .hasBackground = true,
                .glass = isFluctusCard && !c.themedApplets.contains(appletId),
            });
        }
    }
    return out;
}

ParticlesService::ParticlesService(QObject *parent)
    : QObject(parent)
    , m_ownerWatcher(std::make_unique<QDBusServiceWatcher>()) {
    m_ownerWatcher->setConnection(QDBusConnection::sessionBus());
    m_ownerWatcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_ownerWatcher.get(), &QDBusServiceWatcher::serviceUnregistered,
        this, &ParticlesService::dropPlasmoidOwner);
}

ParticlesService::~ParticlesService() {
    stop();
}

bool ParticlesService::start() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    m_exported = bus.registerObject(QString(protocol::kPath), QString(protocol::kInterface), this,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    if (!m_exported) {
        qCWarning(FLUCTUS_PARTICLES_DBUS) << "Failed to export" << protocol::kPath << bus.lastError().message();
        return false;
    }
    m_serviceRegistered = bus.registerService(QString(protocol::kService));
    if (!m_serviceRegistered) {
        qCWarning(FLUCTUS_PARTICLES_DBUS) << "Failed to claim" << protocol::kService << bus.lastError().message();
    }
    return m_serviceRegistered;
}

void ParticlesService::stop() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (m_serviceRegistered) {
        bus.unregisterService(QString(protocol::kService));
        m_serviceRegistered = false;
    }
    if (m_exported) {
        bus.unregisterObject(QString(protocol::kPath));
        m_exported = false;
    }
}

void ParticlesService::setConfig(const FpConfig &config, bool emitSignal) {
    m_config = config;
    m_config.intensity = std::clamp(m_config.intensity, 0.1F, 2.5F);
    m_config.wind = std::clamp(m_config.wind, -180.0F, 180.0F);
    m_config.max_snow_height = std::clamp(m_config.max_snow_height, 4.0F, 36.0F);
    m_config.accumulation_rate = std::clamp(m_config.accumulation_rate, 0.2F, 3.0F);
    m_config.opacity = std::clamp(m_config.opacity, 0.0F, 1.0F);
    m_config.spawn_top_fraction = std::clamp(m_config.spawn_top_fraction, 0.0F, 0.75F);
    m_config.min_flake_size = std::clamp(m_config.min_flake_size, 0.8F, 8.0F);
    m_config.max_flake_size = std::max(m_config.min_flake_size, std::clamp(m_config.max_flake_size, 1.5F, 14.0F));
    m_config.fall_speed = std::clamp(m_config.fall_speed, 0.25F, 2.5F);
    m_config.turbulence = std::clamp(m_config.turbulence, 0.0F, 2.5F);
    m_config.cursor_radius = std::clamp(m_config.cursor_radius, 6.0F, 48.0F);
    m_config.melt_speed = std::clamp(m_config.melt_speed, 0.0F, 2.0F);
    Q_EMIT configUpdated();
    if (emitSignal) {
        emitState();
    }
}

void ParticlesService::setPickMode(bool active) {
    if (m_pickMode == active) {
        return;
    }
    m_pickMode = active;
    Q_EMIT PickModeChanged(active);
    emitState();
}

bool ParticlesService::isIgnored(const QString &key) const {
    return !key.isEmpty() && m_ignored.contains(key);
}

void ParticlesService::loadIgnoredEntries(const QStringList &entries) {
    m_ignored.clear();
    for (const QString &entry : entries) {
        const qsizetype sep = entry.indexOf(QLatin1Char('\t'));
        const QString key = (sep >= 0 ? entry.left(sep) : entry).trimmed();
        if (key.isEmpty()) {
            continue;
        }
        const QString label = sep >= 0 ? entry.mid(sep + 1).trimmed() : key;
        m_ignored.insert(key, label.isEmpty() ? key : label);
    }
}

QStringList ParticlesService::serializeIgnoredEntries() const {
    QStringList out;
    out.reserve(m_ignored.size());
    for (auto it = m_ignored.cbegin(); it != m_ignored.cend(); ++it) {
        out.append(it.key() + QLatin1Char('\t') + it.value());
    }
    return out;
}

bool ParticlesService::toggleIgnored(const QString &key, const QString &label) {
    if (key.isEmpty()) {
        return false;
    }
    if (m_ignored.contains(key)) {
        const QString prevLabel = m_ignored.take(key);
        Q_EMIT ignoredUpdated(key, false);
        Q_EMIT ElementIgnored(key, prevLabel, false);
        emitState();
        return false;
    }
    const QString cleanLabel = label.trimmed().isEmpty() ? key : label.trimmed();
    m_ignored.insert(key, cleanLabel);
    Q_EMIT ignoredUpdated(key, true);
    Q_EMIT ElementIgnored(key, cleanLabel, true);
    emitState();
    return true;
}

void ParticlesService::setPlasmoidsDirect(const QVariantList &colliders) {
    std::vector<PlasmoidCollider> parsed;
    const int limit = std::min<int>(static_cast<int>(colliders.size()), protocol::kMaxPlasmoidColliders);
    parsed.reserve(static_cast<std::size_t>(limit));

    for (int i = 0; i < limit; ++i) {
        const QVariantMap m = unpackVariantMap(colliders.at(i));
        const QString key = m.value(QString(protocol::collider::kKey)).toString().trimmed();
        if (key.isEmpty()) {
            continue;
        }
        const float w = clampFinite(m.value(QString(protocol::collider::kWidth)), 0.0F, 0.0F, 16384.0F);
        const float h = clampFinite(m.value(QString(protocol::collider::kHeight)), 0.0F, 0.0F, 16384.0F);
        if (w < 8.0F || h < 8.0F) {
            continue;
        }
        const QString label = m.value(QString(protocol::collider::kLabel)).toString().trimmed();
        const QByteArray keyUtf8 = key.toUtf8();
        parsed.push_back(PlasmoidCollider{
            .key = key,
            .label = label.isEmpty() ? key : label,
            .id = protocol::stableColliderId(std::string_view(keyUtf8.constData(), static_cast<std::size_t>(keyUtf8.size()))),
            .x = clampFinite(m.value(QString(protocol::collider::kX)), 0.0F, -32768.0F, 32768.0F),
            .y = clampFinite(m.value(QString(protocol::collider::kY)), 0.0F, -32768.0F, 32768.0F),
            .width = w,
            .height = h,
            .radius = clampFinite(m.value(QString(protocol::collider::kRadius)), 8.0F, 0.0F, 64.0F),
            .hasBackground = m.value(QString(protocol::collider::kHasBackground), true).toBool(),
            .glass = m.value(QString(protocol::collider::kGlass), false).toBool(),
        });
    }

    m_livePlasmoids = std::move(parsed);
    Q_EMIT plasmoidsUpdated();
    emitState();
}

void ParticlesService::setConfigPlasmoids(std::vector<PlasmoidCollider> colliders) {
    m_configPlasmoids = std::move(colliders);
    if (m_livePlasmoids.empty()) {
        Q_EMIT plasmoidsUpdated();
        emitState();
    }
}

QVariantMap ParticlesService::GetState() {
    QStringList keys;
    QStringList labels;
    keys.reserve(m_ignored.size());
    labels.reserve(m_ignored.size());
    for (auto it = m_ignored.cbegin(); it != m_ignored.cend(); ++it) {
        keys.append(it.key());
        labels.append(it.value());
    }
    return QVariantMap{
        {QString(protocol::key::kEnabled), m_config.enabled != 0},
        {QString(protocol::key::kPreset), QStringLiteral("snow")},
        {QString(protocol::key::kIntensity), static_cast<double>(m_config.intensity)},
        {QString(protocol::key::kWind), static_cast<double>(m_config.wind)},
        {QString(protocol::key::kMaxSnowHeight), static_cast<double>(m_config.max_snow_height)},
        {QString(protocol::key::kAccumulationRate), static_cast<double>(m_config.accumulation_rate)},
        {QString(protocol::key::kOpacity), static_cast<double>(m_config.opacity)},
        {QString(protocol::key::kSpawnTopFraction), static_cast<double>(m_config.spawn_top_fraction)},
        {QString(protocol::key::kMinFlakeSize), static_cast<double>(m_config.min_flake_size)},
        {QString(protocol::key::kMaxFlakeSize), static_cast<double>(m_config.max_flake_size)},
        {QString(protocol::key::kFallSpeed), static_cast<double>(m_config.fall_speed)},
        {QString(protocol::key::kTurbulence), static_cast<double>(m_config.turbulence)},
        {QString(protocol::key::kCursorRadius), static_cast<double>(m_config.cursor_radius)},
        {QString(protocol::key::kMeltSpeed), static_cast<double>(m_config.melt_speed)},
        {QString(protocol::key::kAccumulateWindows), m_config.accumulate_windows != 0},
        {QString(protocol::key::kAccumulatePanels), m_config.accumulate_panels != 0},
        {QString(protocol::key::kAccumulatePlasmoids), m_config.accumulate_plasmoids != 0},
        {QString(protocol::key::kAccumulateScreenBottom), m_config.accumulate_screen_bottom != 0},
        {QString(protocol::key::kScreenBottomInFront), m_config.screen_bottom_in_front != 0},
        {QString(protocol::key::kSlideOffWidgets), m_config.slide_off_widgets != 0},
        {QString(protocol::key::kCursorInteraction), m_config.cursor_interaction != 0},
        {QString(protocol::key::kBackgroundLayer), m_config.background_layer != 0},
        {QString(protocol::key::kForegroundLayer), m_config.foreground_layer != 0},
        {QString(protocol::key::kPickMode), m_pickMode},
        {QString(protocol::key::kIgnoredKeys), keys},
        {QString(protocol::key::kIgnoredLabels), labels},
        {QString(protocol::key::kPlasmoidCount), static_cast<int>(plasmoids().size())},
    };
}

void ParticlesService::SetConfig(const QVariantMap &params) {
    FpConfig next = m_config;
    if (params.contains(QString(protocol::key::kEnabled))) {
        next.enabled = boolFlag(params.value(QString(protocol::key::kEnabled)), next.enabled);
    }
    if (params.contains(QString(protocol::key::kIntensity))) {
        next.intensity = clampFinite(params.value(QString(protocol::key::kIntensity)), next.intensity, 0.1F, 2.5F);
    }
    if (params.contains(QString(protocol::key::kWind))) {
        next.wind = clampFinite(params.value(QString(protocol::key::kWind)), next.wind, -180.0F, 180.0F);
    }
    if (params.contains(QString(protocol::key::kMaxSnowHeight))) {
        next.max_snow_height = clampFinite(params.value(QString(protocol::key::kMaxSnowHeight)), next.max_snow_height, 4.0F, 36.0F);
    }
    if (params.contains(QString(protocol::key::kAccumulationRate))) {
        next.accumulation_rate = clampFinite(params.value(QString(protocol::key::kAccumulationRate)), next.accumulation_rate, 0.2F, 3.0F);
    }
    if (params.contains(QString(protocol::key::kOpacity))) {
        next.opacity = clampFinite(params.value(QString(protocol::key::kOpacity)), next.opacity, 0.0F, 1.0F);
    }
    if (params.contains(QString(protocol::key::kSpawnTopFraction))) {
        next.spawn_top_fraction = clampFinite(params.value(QString(protocol::key::kSpawnTopFraction)), next.spawn_top_fraction, 0.0F, 0.75F);
    }
    if (params.contains(QString(protocol::key::kMinFlakeSize))) {
        next.min_flake_size = clampFinite(params.value(QString(protocol::key::kMinFlakeSize)), next.min_flake_size, 0.8F, 8.0F);
    }
    if (params.contains(QString(protocol::key::kMaxFlakeSize))) {
        next.max_flake_size = clampFinite(params.value(QString(protocol::key::kMaxFlakeSize)), next.max_flake_size, 1.5F, 14.0F);
    }
    if (params.contains(QString(protocol::key::kFallSpeed))) {
        next.fall_speed = clampFinite(params.value(QString(protocol::key::kFallSpeed)), next.fall_speed, 0.25F, 2.5F);
    }
    if (params.contains(QString(protocol::key::kTurbulence))) {
        next.turbulence = clampFinite(params.value(QString(protocol::key::kTurbulence)), next.turbulence, 0.0F, 2.5F);
    }
    if (params.contains(QString(protocol::key::kCursorRadius))) {
        next.cursor_radius = clampFinite(params.value(QString(protocol::key::kCursorRadius)), next.cursor_radius, 6.0F, 48.0F);
    }
    if (params.contains(QString(protocol::key::kMeltSpeed))) {
        next.melt_speed = clampFinite(params.value(QString(protocol::key::kMeltSpeed)), next.melt_speed, 0.0F, 2.0F);
    }
    if (params.contains(QString(protocol::key::kAccumulateWindows))) {
        next.accumulate_windows = boolFlag(params.value(QString(protocol::key::kAccumulateWindows)), next.accumulate_windows);
    }
    if (params.contains(QString(protocol::key::kAccumulatePanels))) {
        next.accumulate_panels = boolFlag(params.value(QString(protocol::key::kAccumulatePanels)), next.accumulate_panels);
    }
    if (params.contains(QString(protocol::key::kAccumulatePlasmoids))) {
        next.accumulate_plasmoids = boolFlag(params.value(QString(protocol::key::kAccumulatePlasmoids)), next.accumulate_plasmoids);
    }
    if (params.contains(QString(protocol::key::kSlideOffWidgets))) {
        next.slide_off_widgets = boolFlag(params.value(QString(protocol::key::kSlideOffWidgets)), next.slide_off_widgets);
    }
    if (params.contains(QString(protocol::key::kScreenBottomInFront))) {
        next.screen_bottom_in_front = boolFlag(params.value(QString(protocol::key::kScreenBottomInFront)), next.screen_bottom_in_front);
    }
    if (params.contains(QString(protocol::key::kAccumulateScreenBottom))) {
        next.accumulate_screen_bottom = boolFlag(params.value(QString(protocol::key::kAccumulateScreenBottom)), next.accumulate_screen_bottom);
    }
    if (params.contains(QString(protocol::key::kCursorInteraction))) {
        next.cursor_interaction = boolFlag(params.value(QString(protocol::key::kCursorInteraction)), next.cursor_interaction);
    }
    if (params.contains(QString(protocol::key::kBackgroundLayer))) {
        next.background_layer = boolFlag(params.value(QString(protocol::key::kBackgroundLayer)), next.background_layer);
    }
    if (params.contains(QString(protocol::key::kForegroundLayer))) {
        next.foreground_layer = boolFlag(params.value(QString(protocol::key::kForegroundLayer)), next.foreground_layer);
    }
    setConfig(next, true);
}

void ParticlesService::SetPlasmoidColliders(const QVariantList &colliders) {
    const QString owner = caller();
    if (!owner.isEmpty() && owner != m_plasmoidOwner) {
        if (!m_plasmoidOwner.isEmpty()) {
            m_ownerWatcher->removeWatchedService(m_plasmoidOwner);
        }
        m_plasmoidOwner = owner;
        m_ownerWatcher->addWatchedService(owner);
    }
    setPlasmoidsDirect(colliders);
}

void ParticlesService::StartIgnorePicker() {
    Q_EMIT pickModeRequested(true);
}

void ParticlesService::CancelIgnorePicker() {
    Q_EMIT pickModeRequested(false);
}

void ParticlesService::AddIgnored(const QString &key, const QString &label) {
    const QString trimmed = key.trimmed();
    if (trimmed.isEmpty() || m_ignored.contains(trimmed)) {
        return;
    }
    const QString cleanLabel = label.trimmed().isEmpty() ? trimmed : label.trimmed();
    m_ignored.insert(trimmed, cleanLabel);
    Q_EMIT ignoredUpdated(trimmed, true);
    Q_EMIT ElementIgnored(trimmed, cleanLabel, true);
    emitState();
}

void ParticlesService::RemoveIgnored(const QString &key) {
    const QString trimmed = key.trimmed();
    if (!m_ignored.contains(trimmed)) {
        return;
    }
    const QString prevLabel = m_ignored.take(trimmed);
    Q_EMIT ignoredUpdated(trimmed, false);
    Q_EMIT ElementIgnored(trimmed, prevLabel, false);
    emitState();
}

void ParticlesService::ClearIgnored() {
    if (m_ignored.isEmpty()) {
        return;
    }
    const QStringList keys = m_ignored.keys();
    m_ignored.clear();
    for (const QString &key : keys) {
        Q_EMIT ignoredUpdated(key, false);
    }
    emitState();
}

void ParticlesService::ClearSnow() {
    Q_EMIT clearSnowRequested();
}

void ParticlesService::emitState() {
    Q_EMIT StateChanged(GetState());
}

void ParticlesService::dropPlasmoidOwner(const QString &owner) {
    if (owner != m_plasmoidOwner) {
        return;
    }
    m_ownerWatcher->removeWatchedService(owner);
    m_plasmoidOwner.clear();
    if (!m_livePlasmoids.empty()) {
        m_livePlasmoids.clear();
        Q_EMIT plasmoidsUpdated();
        emitState();
    }
}

QString ParticlesService::caller() const {
    return calledFromDBus() ? message().service() : QString();
}

} // namespace fluctus::particles
