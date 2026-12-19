// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/MediaApplet.hpp"

#include "core/MediaLogic.hpp"

#include "FluctusGlass/GlassProtocol.hpp"
#include "FluctusGlass/GlassRequest.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QGuiApplication>

#include <algorithm>
#include <cmath>

namespace fluctus::media::backend {

namespace {

const QString kFluctusGlassId = QStringLiteral("fluctusglass");

/// Whether a KWin effect plugin (`<plugin dir>/kwin/effects/plugins/<id>.so`) is installed.
[[nodiscard]] bool effectInstalled(const QString &id) {
    const QStringList pluginDirs = QCoreApplication::libraryPaths();
    return std::ranges::any_of(pluginDirs, [&id](const QString &dir) {
        const QDir effects(dir + QStringLiteral("/kwin/effects/plugins"));
        return !effects.entryList({id + QStringLiteral(".*")}, QDir::Files).isEmpty();
    });
}

[[nodiscard]] int detectGlassState() {
    if (fluctus::glass::GlassRequest::serviceRegistered()) {
        return 2;
    }
    return effectInstalled(kFluctusGlassId) ? 1 : 0;
}

[[nodiscard]] core::BlockSet blockSet(int set) {
    switch (set) {
    case 1:
        return core::BlockSet::Row;
    case 2:
        return core::BlockSet::Strip;
    default:
        return core::BlockSet::Card;
    }
}

[[nodiscard]] QString shapeName(core::CardShape shape) {
    switch (shape) {
    case core::CardShape::Side:
        return QStringLiteral("side");
    case core::CardShape::Bar:
        return QStringLiteral("bar");
    case core::CardShape::Tiny:
        return QStringLiteral("tiny");
    case core::CardShape::Column:
        break;
    }
    return QStringLiteral("column");
}

} // namespace

MediaApplet::MediaApplet(QObject *parent, const KPluginMetaData &data, const QVariantList &args)
    : Plasma::Applet(parent, data, args)
    , m_sources(new MediaSources)
    , m_audio(new AudioStreams(m_sources.get())) {
}

MediaApplet::~MediaApplet() = default;

void MediaApplet::init() {
    Plasma::Applet::init();

    // Fluctus Glass owns a D-Bus name while it is loaded: follow it so the widget switches
    // between Liquid Glass and the Frosted fallback as soon as the effect starts or stops.
    m_glassWatcher = std::make_unique<QDBusServiceWatcher>(
        QString(fluctus::glass::protocol::kService),
        QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForOwnerChange
    );
    connect(m_glassWatcher.get(), &QDBusServiceWatcher::serviceOwnerChanged,
            this, &MediaApplet::refreshGlassEffectState);
    m_glassEffectState = detectGlassState();
}

void MediaApplet::refreshGlassEffectState() {
    const int state = detectGlassState();
    if (state == m_glassEffectState) {
        return;
    }
    m_glassEffectState = state;
    Q_EMIT glassEffectStateChanged();
}

void MediaApplet::setFluctusGlassEnabled(bool enabled) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"),
        enabled ? QStringLiteral("loadEffect") : QStringLiteral("unloadEffect")
    );
    message << kFluctusGlassId;
    QDBusConnection::sessionBus().asyncCall(message);
}

void MediaApplet::showVolumeOsd(double volume, const QString &name, const QString &iconName) const {
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/org/kde/osdService"),
                                                  QStringLiteral("org.kde.osdService"), QStringLiteral("mediaPlayerVolumeChanged"));
    message << static_cast<int>(std::lround(std::clamp(volume, 0.0, 1.0) * 100.0)) << name << iconName;
    QDBusConnection::sessionBus().asyncCall(message);
}

void MediaApplet::copyToClipboard(const QString &text) const {
    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

QString MediaApplet::viewKind(int mode, int sourceCount, int playingCount) const {
    const auto m = mode == 1 ? core::Mode::Best : (mode == 2 ? core::Mode::List : core::Mode::Auto);
    switch (core::viewKind(m, sourceCount, playingCount)) {
    case core::ViewKind::Card:
        return QStringLiteral("card");
    case core::ViewKind::List:
        return QStringLiteral("list");
    case core::ViewKind::Empty:
        break;
    }
    return QStringLiteral("empty");
}

QVariantList MediaApplet::blocks(const QString &spec, int set) const {
    QVariantList list;
    for (const auto &block : core::parseBlocks(spec.toStdString(), blockSet(set))) {
        list.append(QVariantMap{
            {QStringLiteral("id"), QString::fromStdString(block.id)},
            {QStringLiteral("visible"), block.visible},
        });
    }
    return list;
}

QString MediaApplet::formatBlocks(const QVariantList &blocks) const {
    std::vector<core::Block> list;
    list.reserve(static_cast<std::size_t>(blocks.size()));
    for (const QVariant &value : blocks) {
        const QVariantMap map = value.toMap();
        list.push_back({
            .id = map.value(QStringLiteral("id")).toString().toStdString(),
            .visible = map.value(QStringLiteral("visible")).toBool(),
        });
    }
    return QString::fromStdString(core::formatBlocks(list));
}

QString MediaApplet::presetBlocks(int set, const QString &preset) const {
    return QString::fromStdString(core::presetBlocks(blockSet(set), preset.toStdString()));
}

QString MediaApplet::matchingPreset(int set, const QString &spec) const {
    return QString::fromStdString(core::matchingPreset(blockSet(set), spec.toStdString()));
}

QString MediaApplet::sourceKind(const QString &key) const {
    // Every KDE Connect device shares the KDE Connect app's desktop entry, so its key.
    if (key.contains(QLatin1String("kdeconnect"))) {
        return QStringLiteral("kdeconnect");
    }
    return core::isBrowser(key.toStdString(), {}) ? QStringLiteral("browser") : QStringLiteral("app");
}

QVariantMap MediaApplet::fitCard(
    qreal width,
    qreal height,
    const QVariantList &blocks,
    bool coverEnabled,
    int layout,
    qreal padding,
    qreal spacing
) const {
    std::vector<core::FitBlock> list;
    list.reserve(static_cast<std::size_t>(blocks.size()));
    for (const QVariant &value : blocks) {
        const QVariantMap map = value.toMap();
        list.push_back({
            .id = map.value(QStringLiteral("id")).toString().toStdString(),
            .height = map.value(QStringLiteral("height")).toDouble(),
        });
    }
    const auto cardLayout = layout == 1 ? core::CardLayout::Column
        : (layout == 2 ? core::CardLayout::Side : core::CardLayout::Auto);
    const core::FitMetrics metrics{.padding = padding, .spacing = spacing, .minCover = 56};
    const auto fit = core::fitCard(width, height, list, coverEnabled, cardLayout, metrics);

    QStringList dropped;
    for (const auto &id : fit.dropped) {
        dropped.append(QString::fromStdString(id));
    }
    return {
        {QStringLiteral("shape"), shapeName(fit.shape)},
        {QStringLiteral("coverSize"), fit.coverSize},
        {QStringLiteral("dropped"), dropped},
    };
}

K_PLUGIN_CLASS_WITH_JSON(MediaApplet, "../../package/metadata.json")

} // namespace fluctus::media::backend

#include "MediaApplet.moc"
