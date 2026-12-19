// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/AudioStreams.hpp"

#include "backend/MediaSources.hpp"

#include "FluctusMpris/MprisMatching.hpp"
#include "FluctusMpris/MprisPlayer.hpp"

#include <PulseAudioQt/Context>
#include <PulseAudioQt/SinkInput>

#include <QTimer>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <map>

namespace fluctus::media::backend {

// A ping, a notification or a short sound effect plays for a second or two: only apps that keep
// making sound longer than this get a row under "Other apps making sound", so the list doesn't
// jump for every ping.
constexpr std::chrono::milliseconds kOtherAppDelay{3000};

namespace {

[[nodiscard]] QString streamProperty(const PulseAudioQt::SinkInput *stream, const char *key) {
    return stream->properties().value(QString::fromLatin1(key)).toString();
}

[[nodiscard]] uint streamPid(const PulseAudioQt::SinkInput *stream) {
    return streamProperty(stream, "application.process.id").toUInt();
}

/// One app per process, or per app name when the stream has no pid.
[[nodiscard]] QString groupKeyOf(const PulseAudioQt::SinkInput *stream) {
    const uint pid = streamPid(stream);
    return pid > 0 ? QStringLiteral("pid:%1").arg(pid) : QStringLiteral("name:") + streamProperty(stream, "application.name");
}

[[nodiscard]] QString lastPart(const QString &id) {
    return id.section(u'.', -1);
}

} // namespace

// -----------------------------------------------------------------------------
// AudioApp
// -----------------------------------------------------------------------------

AudioApp::AudioApp(QString groupKey, QObject *parent)
    : QObject(parent)
    , m_groupKey(std::move(groupKey)) {
    m_age.start();
}

void AudioApp::setStreams(const std::vector<PulseAudioQt::SinkInput *> &streams) {
    for (const auto &old : m_streams) {
        if (old) {
            disconnect(old, nullptr, this, nullptr);
        }
    }
    m_streams.clear();
    for (PulseAudioQt::SinkInput *stream : streams) {
        m_streams.emplace_back(stream);
        connect(stream, &PulseAudioQt::SinkInput::volumeChanged, this, &AudioApp::changed);
        connect(stream, &PulseAudioQt::SinkInput::mutedChanged, this, &AudioApp::changed);
        connect(stream, &PulseAudioQt::SinkInput::propertiesChanged, this, &AudioApp::changed);
    }
    Q_EMIT changed();
}

QString AudioApp::name() const {
    for (const auto &stream : m_streams) {
        if (stream) {
            const QString name = streamProperty(stream, "application.name");
            return name.isEmpty() ? stream->name() : name;
        }
    }
    return {};
}

QString AudioApp::iconName() const {
    for (const auto &stream : m_streams) {
        if (stream) {
            QString icon = streamProperty(stream, "application.icon_name");
            if (!icon.isEmpty()) {
                return icon;
            }
            const QString binary = streamProperty(stream, "application.process.binary");
            return binary.isEmpty() ? QStringLiteral("audio-volume-high") : binary;
        }
    }
    return QStringLiteral("audio-volume-high");
}

QString AudioApp::binary() const {
    for (const auto &stream : m_streams) {
        if (stream) {
            return streamProperty(stream, "application.process.binary");
        }
    }
    return {};
}

uint AudioApp::pid() const {
    for (const auto &stream : m_streams) {
        if (stream) {
            return streamPid(stream);
        }
    }
    return 0;
}

double AudioApp::volume() const {
    qint64 loudest = 0;
    for (const auto &stream : m_streams) {
        if (stream) {
            loudest = std::max(loudest, stream->volume());
        }
    }
    return static_cast<double>(loudest) / static_cast<double>(PulseAudioQt::normalVolume());
}

void AudioApp::setVolume(double volume) {
    const auto raw = static_cast<qint64>(std::lround(std::clamp(volume, 0.0, 1.0) * static_cast<double>(PulseAudioQt::normalVolume())));
    for (const auto &stream : m_streams) {
        if (stream && stream->isVolumeWritable()) {
            stream->setVolume(raw);
        }
    }
}

bool AudioApp::muted() const {
    return std::ranges::any_of(m_streams, [](const auto &stream) { return stream && stream->isMuted(); });
}

void AudioApp::setMuted(bool muted) {
    for (const auto &stream : m_streams) {
        if (stream) {
            stream->setMuted(muted);
        }
    }
}

// -----------------------------------------------------------------------------
// AudioStreams
// -----------------------------------------------------------------------------

AudioStreams::AudioStreams(MediaSources *sources, QObject *parent)
    : QObject(parent)
    , m_sources(sources) {
    if (m_sources) {
        connect(m_sources, &MediaSources::sourcesChanged, this, [this]() {
            if (m_enabled) {
                Q_EMIT appsChanged();
            }
        });
    }
}

AudioStreams::~AudioStreams() = default;

void AudioStreams::setEnabled(bool enabled) {
    if (m_enabled == enabled) {
        return;
    }
    m_enabled = enabled;
    if (m_enabled) {
        connectContext();
    }
    rebuild();
    Q_EMIT enabledChanged();
}

void AudioStreams::connectContext() {
    if (m_connected) {
        return;
    }
    m_connected = true;
    // Plasma's volume applet uses the same process-wide context, so this adds no connection.
    auto *context = PulseAudioQt::Context::instance();
    connect(context, &PulseAudioQt::Context::sinkInputAdded, this, [this](PulseAudioQt::SinkInput *stream) {
        connect(stream, &PulseAudioQt::SinkInput::propertiesChanged, this, &AudioStreams::rebuild, Qt::UniqueConnection);
        rebuild();
    });
    connect(context, &PulseAudioQt::Context::sinkInputRemoved, this, &AudioStreams::rebuild);
    for (PulseAudioQt::SinkInput *stream : context->sinkInputs()) {
        connect(stream, &PulseAudioQt::SinkInput::propertiesChanged, this, &AudioStreams::rebuild, Qt::UniqueConnection);
    }
}

void AudioStreams::rebuild() {
    std::map<QString, std::vector<PulseAudioQt::SinkInput *>> groups;
    if (m_enabled && m_connected) {
        for (PulseAudioQt::SinkInput *stream : PulseAudioQt::Context::instance()->sinkInputs()) {
            // Notification sounds come and go in a second; they are not an app to control.
            if (streamProperty(stream, "media.role") == QLatin1String("event")) {
                continue;
            }
            groups[groupKeyOf(stream)].push_back(stream);
        }
    }

    std::vector<AudioApp *> apps;
    for (const auto &[key, streams] : groups) {
        const auto it = std::ranges::find_if(m_apps, [&key](const AudioApp *a) { return a->groupKey() == key; });
        AudioApp *app = it != m_apps.end() ? *it : nullptr;
        if (!app) {
            app = new AudioApp(key, this);
            // It joins "other apps" only once it has kept playing past kOtherAppDelay.
            QTimer::singleShot(kOtherAppDelay, this, [this]() {
                ++m_revision;
                Q_EMIT appsChanged();
            });
        }
        app->setStreams(streams);
        apps.push_back(app);
    }
    for (AudioApp *old : m_apps) {
        if (std::ranges::find(apps, old) == apps.end()) {
            old->deleteLater();
        }
    }
    m_apps = std::move(apps);
    ++m_revision;
    Q_EMIT appsChanged();
}

bool AudioStreams::matches(const AudioApp *app, uint pid, const QString &key, const QString &identity) const {
    const uint appPid = app->pid();
    if (pid > 0 && appPid > 0
        && (appPid == pid || fluctus::mpris::isDescendantOf(appPid, pid, fluctus::mpris::parentPidFromProc))) {
        return true;
    }
    const QString keyName = lastPart(key).toLower();
    for (const QString &name : {app->binary().toLower(), app->name().toLower()}) {
        if (!name.isEmpty() && (name == keyName || name == key.toLower() || name == identity.toLower())) {
            return true;
        }
    }
    return false;
}

AudioApp *AudioStreams::appFor(fluctus::mpris::MprisPlayer *player) const {
    if (!player || !m_enabled) {
        return nullptr;
    }
    const QString key = MediaSources::keyFor(player);
    // Process matches first: two Firefox windows share a name but not a process.
    for (AudioApp *app : m_apps) {
        if (matches(app, player->pid(), {}, {})) {
            return app;
        }
    }
    for (AudioApp *app : m_apps) {
        if (matches(app, 0, key, player->identity())) {
            return app;
        }
    }
    return nullptr;
}

QVariantList AudioStreams::others() const {
    QVariantList list;
    if (!m_enabled) {
        return list;
    }
    const auto claims = m_sources ? m_sources->claims() : std::vector<MediaSources::Claim>{};
    for (AudioApp *app : m_apps) {
        const bool claimed = std::ranges::any_of(claims, [this, app](const MediaSources::Claim &c) {
            return matches(app, c.pid, c.key, c.identity);
        });
        if (!claimed && app->age() >= kOtherAppDelay.count()) {
            list.append(QVariant::fromValue(app));
        }
    }
    return list;
}

} // namespace fluctus::media::backend
