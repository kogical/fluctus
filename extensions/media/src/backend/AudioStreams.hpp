// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Per-app volume through PulseAudio (PipeWire's pulse server), using KDE's PulseAudioQt: every
// playback stream grouped by app, matched to MPRIS players by process (or a child process, as
// browsers play from one) and then by name. Connects only while `enabled`, which the widget sets
// when a volume block or "Other apps making sound" is on.
#pragma once

#include "FluctusMpris/MprisPlayer.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace PulseAudioQt {
class SinkInput;
}

namespace fluctus::media::backend {

class MediaSources;

/// One app's playback streams, set together.
class AudioApp : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by AudioStreams")

    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString iconName READ iconName NOTIFY changed)
    /// 0..1 of the stream's normal (100%) volume.
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)

public:
    explicit AudioApp(QString groupKey, QObject *parent = nullptr);

    [[nodiscard]] QString groupKey() const { return m_groupKey; }
    /// How long this app has been making sound, in milliseconds.
    [[nodiscard]] qint64 age() const { return m_age.elapsed(); }
    [[nodiscard]] QString name() const;
    [[nodiscard]] QString iconName() const;
    [[nodiscard]] QString binary() const;
    [[nodiscard]] uint pid() const;
    [[nodiscard]] double volume() const;
    void setVolume(double volume);
    [[nodiscard]] bool muted() const;
    void setMuted(bool muted);

    void setStreams(const std::vector<PulseAudioQt::SinkInput *> &streams);

Q_SIGNALS:
    void changed();

private:
    QString m_groupKey;
    QElapsedTimer m_age;
    std::vector<QPointer<PulseAudioQt::SinkInput>> m_streams;
};

class AudioStreams : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the applet")

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    /// Bumped whenever streams come or go, so bindings calling appFor() run again.
    Q_PROPERTY(int revision READ revision NOTIFY appsChanged)
    /// Apps playing sound that no media source accounts for.
    Q_PROPERTY(QVariantList others READ others NOTIFY appsChanged)

public:
    explicit AudioStreams(MediaSources *sources, QObject *parent = nullptr);
    ~AudioStreams() override;

    AudioStreams(const AudioStreams &) = delete;
    AudioStreams &operator=(const AudioStreams &) = delete;
    AudioStreams(AudioStreams &&) = delete;
    AudioStreams &operator=(AudioStreams &&) = delete;

    [[nodiscard]] bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    [[nodiscard]] int revision() const { return m_revision; }
    [[nodiscard]] QVariantList others() const;

    /// The app behind a player's sound, or null (then the widget falls back to MPRIS volume).
    [[nodiscard]] Q_INVOKABLE fluctus::media::backend::AudioApp *appFor(fluctus::mpris::MprisPlayer *player) const;

Q_SIGNALS:
    void enabledChanged();
    void appsChanged();

private:
    void connectContext();
    void rebuild();
    [[nodiscard]] bool matches(const AudioApp *app, uint pid, const QString &key, const QString &identity) const;

    QPointer<MediaSources> m_sources;
    bool m_enabled{false};
    bool m_connected{false};
    int m_revision{0};
    std::vector<AudioApp *> m_apps;
};

} // namespace fluctus::media::backend
