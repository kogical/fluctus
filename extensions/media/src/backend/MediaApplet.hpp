// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "backend/AudioStreams.hpp"
#include "backend/MediaSources.hpp"

#include <Plasma/Applet>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class QDBusServiceWatcher;

namespace fluctus::media::backend {

/// Compiled Plasma::Applet for Fluctus Media (`com.kogical.fluctus.media`): the media sources,
/// per-app volume, Fluctus Glass state, and the pure core's layout and block decisions for QML.
class MediaApplet final : public Plasma::Applet {
    Q_OBJECT

    Q_PROPERTY(fluctus::media::backend::MediaSources *sources READ sources CONSTANT)
    Q_PROPERTY(fluctus::media::backend::AudioStreams *audio READ audio CONSTANT)
    /// Fluctus Glass, the KWin effect behind real Liquid Glass:
    /// 0 = not installed, 1 = installed but turned off, 2 = running.
    Q_PROPERTY(int glassEffectState READ glassEffectState NOTIFY glassEffectStateChanged)

public:
    MediaApplet(QObject *parent, const KPluginMetaData &data, const QVariantList &args);
    ~MediaApplet() override;

    MediaApplet(const MediaApplet &) = delete;
    MediaApplet &operator=(const MediaApplet &) = delete;
    MediaApplet(MediaApplet &&) = delete;
    MediaApplet &operator=(MediaApplet &&) = delete;

    void init() override;

    [[nodiscard]] MediaSources *sources() const noexcept { return m_sources.get(); }
    [[nodiscard]] AudioStreams *audio() const noexcept { return m_audio.get(); }
    [[nodiscard]] int glassEffectState() const noexcept { return m_glassEffectState; }

    Q_INVOKABLE void refreshGlassEffectState();
    Q_INVOKABLE void setFluctusGlassEnabled(bool enabled);
    Q_INVOKABLE void copyToClipboard(const QString &text) const;
    /// Shows Plasma's own volume popup for one app, as Plasma's audio applet does for a player.
    /// Fire and forget: without plasmashell's OSD service nothing happens.
    Q_INVOKABLE void showVolumeOsd(double volume, const QString &name, const QString &iconName) const;

    /// "empty", "card" or "list" for mode 0 = Auto, 1 = Best, 2 = List.
    [[nodiscard]] Q_INVOKABLE QString viewKind(int mode, int sourceCount, int playingCount) const;

    /// Block lists; `set` is 0 = card, 1 = list row, 2 = panel strip.
    /// [{id, visible}] for a spec, normalised so every known block appears once.
    [[nodiscard]] Q_INVOKABLE QVariantList blocks(const QString &spec, int set) const;
    [[nodiscard]] Q_INVOKABLE QString formatBlocks(const QVariantList &blocks) const;
    [[nodiscard]] Q_INVOKABLE QString presetBlocks(int set, const QString &preset) const;
    /// "full", "compact", "text", or "" for a custom list.
    [[nodiscard]] Q_INVOKABLE QString matchingPreset(int set, const QString &spec) const;
    /// "kdeconnect", "browser" or "app", for a source key the Sources page lists.
    [[nodiscard]] Q_INVOKABLE QString sourceKind(const QString &key) const;

    /// Lays out a card: `blocks` are [{id, height}] for the visible text blocks; `layout` is
    /// 0 = Auto, 1 = single column, 2 = cover left. Returns {shape: "column"|"side"|"bar"|"tiny",
    /// coverSize, dropped: [ids]}.
    [[nodiscard]] Q_INVOKABLE QVariantMap fitCard(
        qreal width,
        qreal height,
        const QVariantList &blocks,
        bool coverEnabled,
        int layout,
        qreal padding,
        qreal spacing
    ) const;

Q_SIGNALS:
    void glassEffectStateChanged();

private:
    /// Deletes on the next event loop pass: Plasma destroys the applet before the QML items
    /// that still bind to these objects (see BatteryApplet for the same fix).
    struct DeleteLater {
        void operator()(QObject *object) const { object->deleteLater(); }
    };

    std::unique_ptr<MediaSources, DeleteLater> m_sources;
    std::unique_ptr<AudioStreams, DeleteLater> m_audio;
    std::unique_ptr<QDBusServiceWatcher> m_glassWatcher;
    int m_glassEffectState{0};
};

} // namespace fluctus::media::backend
