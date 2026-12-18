// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "FluctusMpris/MprisPlayer.hpp"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

#include <algorithm>
#include <cmath>
#include <utility>

namespace fluctus::mpris {

namespace {

const QString objectPath = QStringLiteral("/org/mpris/MediaPlayer2");
const QString rootInterface = QStringLiteral("org.mpris.MediaPlayer2");
const QString playerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");
const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");

/// GetAll on both interfaces, and the pid lookup.
constexpr int initialReads = 3;

[[nodiscard]] MprisPlayer::PlaybackStatus parseStatus(const QString &status) {
    if (status == QLatin1String("Playing")) {
        return MprisPlayer::PlaybackStatus::Playing;
    }
    if (status == QLatin1String("Paused")) {
        return MprisPlayer::PlaybackStatus::Paused;
    }
    return MprisPlayer::PlaybackStatus::Stopped;
}

/// Sets `field` and reports whether it changed.
template<typename T>
bool assign(T &field, const T &value) {
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

} // namespace

MprisPlayer::MprisPlayer(QDBusConnection bus, QString busName, QObject *parent)
    : QObject(parent)
    , m_bus(std::move(bus))
    , m_hasBus(true)
    , m_busName(std::move(busName))
    , m_pending(initialReads) {
    m_bus.connect(m_busName, objectPath, propertiesInterface, QStringLiteral("PropertiesChanged"), this,
                  SLOT(onPropertiesChanged(QString, QVariantMap, QStringList)));
    m_bus.connect(m_busName, objectPath, playerInterface, QStringLiteral("Seeked"), this, SLOT(onSeeked(qlonglong)));
    fetchAll(rootInterface);
    fetchAll(playerInterface);
    fetchPid();
}

MprisPlayer::MprisPlayer(QString busName, QObject *parent)
    : QObject(parent)
    , m_bus(QString())
    , m_busName(std::move(busName)) {}

qint64 MprisPlayer::currentPosition() const {
    qint64 position = m_positionUs;
    if (m_status == PlaybackStatus::Playing && m_positionClock.isValid()) {
        const double advanced = static_cast<double>(m_positionClock.nsecsElapsed()) / 1000.0 * m_rate;
        position += static_cast<qint64>(std::llround(advanced));
    }
    position = std::max<qint64>(position, 0);
    if (m_metadata.lengthUs > 0) {
        position = std::min(position, m_metadata.lengthUs);
    }
    return position;
}

void MprisPlayer::play() { callPlayer(QStringLiteral("Play")); }
void MprisPlayer::pause() { callPlayer(QStringLiteral("Pause")); }
void MprisPlayer::playPause() { callPlayer(QStringLiteral("PlayPause")); }
void MprisPlayer::stop() { callPlayer(QStringLiteral("Stop")); }
void MprisPlayer::next() { callPlayer(QStringLiteral("Next")); }
void MprisPlayer::previous() { callPlayer(QStringLiteral("Previous")); }
void MprisPlayer::seek(qint64 offsetUs) { callPlayer(QStringLiteral("Seek"), {QVariant::fromValue<qlonglong>(offsetUs)}); }

void MprisPlayer::setPosition(qint64 positionUs) {
    // SetPosition needs a valid track id; without one, a relative seek gets to the same place.
    if (!m_metadata.trackId.startsWith(u'/')) {
        seek(positionUs - currentPosition());
        return;
    }
    const QDBusObjectPath trackId(m_metadata.trackId);
    if (trackId.path().isEmpty()) {
        seek(positionUs - currentPosition());
        return;
    }
    callPlayer(QStringLiteral("SetPosition"), {QVariant::fromValue(trackId), QVariant::fromValue<qlonglong>(positionUs)});
}

void MprisPlayer::setVolume(double volume) { setPlayerProperty(QStringLiteral("Volume"), std::max(volume, 0.0)); }
void MprisPlayer::raise() { callRoot(QStringLiteral("Raise")); }
void MprisPlayer::quit() { callRoot(QStringLiteral("Quit")); }
void MprisPlayer::refreshPosition() { fetchProperty(playerInterface, QStringLiteral("Position")); }

void MprisPlayer::applyProperties(const QVariantMap &properties) {
    bool identityDirty = false;
    bool capabilitiesDirty = false;
    bool positionStale = false;

    for (auto it = properties.cbegin(); it != properties.cend(); ++it) {
        const QString &name = it.key();
        const QVariant value = unwrapDBusValue(it.value());

        if (name == QLatin1String("Identity")) {
            identityDirty |= assign(m_identity, value.toString());
        } else if (name == QLatin1String("DesktopEntry")) {
            identityDirty |= assign(m_desktopEntry, value.toString());
        } else if (name == QLatin1String("PlaybackStatus")) {
            const PlaybackStatus status = parseStatus(value.toString());
            if (status != m_status) {
                // Re-anchor so currentPosition() stays continuous across the change.
                setPositionInternal(currentPosition());
                m_status = status;
                Q_EMIT playbackStatusChanged();
                positionStale = true;
            }
        } else if (name == QLatin1String("CanControl")) {
            capabilitiesDirty |= assign(m_canControl, value.toBool());
        } else if (name == QLatin1String("CanPlay")) {
            capabilitiesDirty |= assign(m_canPlay, value.toBool());
        } else if (name == QLatin1String("CanPause")) {
            capabilitiesDirty |= assign(m_canPause, value.toBool());
        } else if (name == QLatin1String("CanGoNext")) {
            capabilitiesDirty |= assign(m_canGoNext, value.toBool());
        } else if (name == QLatin1String("CanGoPrevious")) {
            capabilitiesDirty |= assign(m_canGoPrevious, value.toBool());
        } else if (name == QLatin1String("CanSeek")) {
            capabilitiesDirty |= assign(m_canSeek, value.toBool());
        } else if (name == QLatin1String("CanRaise")) {
            capabilitiesDirty |= assign(m_canRaise, value.toBool());
        } else if (name == QLatin1String("CanQuit")) {
            capabilitiesDirty |= assign(m_canQuit, value.toBool());
        } else if (name == QLatin1String("Metadata")) {
            if (assign(m_metadata, TrackMetadata::fromMap(value.toMap()))) {
                Q_EMIT metadataChanged();
                positionStale = true;
            }
        } else if (name == QLatin1String("Position")) {
            setPositionInternal(value.toLongLong());
        } else if (name == QLatin1String("Rate")) {
            const double rate = value.toDouble();
            if (rate != m_rate) {
                setPositionInternal(currentPosition());
                m_rate = rate;
                Q_EMIT rateChanged();
                positionStale = true;
            }
        } else if (name == QLatin1String("Volume")) {
            if (assign(m_volume, value.toDouble())) {
                Q_EMIT volumeChanged();
            }
        }
    }

    if (identityDirty) {
        Q_EMIT identityChanged();
    }
    if (capabilitiesDirty) {
        Q_EMIT capabilitiesChanged();
    }
    // Position is never signalled; a new track or status usually moves it, so ask again.
    if (positionStale && !properties.contains(QStringLiteral("Position")) && isReady()) {
        refreshPosition();
    }
}

void MprisPlayer::setPid(uint pid) {
    if (assign(m_pid, pid)) {
        Q_EMIT pidChanged();
    }
}

void MprisPlayer::onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated) {
    if (interface != rootInterface && interface != playerInterface) {
        return;
    }
    applyProperties(changed);
    for (const QString &name : invalidated) {
        fetchProperty(interface, name);
    }
}

void MprisPlayer::onSeeked(qlonglong positionUs) { setPositionInternal(positionUs); }

void MprisPlayer::fetchAll(const QString &interface) {
    QDBusMessage message = QDBusMessage::createMethodCall(m_busName, objectPath, propertiesInterface, QStringLiteral("GetAll"));
    message << interface;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QVariantMap> reply = *call;
        if (!reply.isError()) {
            applyProperties(reply.value());
        }
        call->deleteLater();
        finishPending();
    });
}

void MprisPlayer::fetchPid() {
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                          QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetConnectionUnixProcessID"));
    message << m_busName;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<uint> reply = *call;
        if (!reply.isError()) {
            setPid(reply.value());
        }
        call->deleteLater();
        finishPending();
    });
}

void MprisPlayer::fetchProperty(const QString &interface, const QString &name) {
    if (!m_hasBus) {
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(m_busName, objectPath, propertiesInterface, QStringLiteral("Get"));
    message << interface << name;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, name](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        if (!reply.isError()) {
            applyProperties({{name, reply.value().variant()}});
        }
        call->deleteLater();
    });
}

void MprisPlayer::callPlayer(const QString &method, const QVariantList &arguments) {
    if (!m_hasBus) {
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(m_busName, objectPath, playerInterface, method);
    message.setArguments(arguments);
    m_bus.asyncCall(message);
}

void MprisPlayer::callRoot(const QString &method) {
    if (!m_hasBus) {
        return;
    }
    m_bus.asyncCall(QDBusMessage::createMethodCall(m_busName, objectPath, rootInterface, method));
}

void MprisPlayer::setPlayerProperty(const QString &name, const QVariant &value) {
    if (!m_hasBus) {
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(m_busName, objectPath, propertiesInterface, QStringLiteral("Set"));
    message << playerInterface << name << QVariant::fromValue(QDBusVariant(value));
    m_bus.asyncCall(message);
}

void MprisPlayer::finishPending() {
    if (m_pending == 0) {
        return;
    }
    --m_pending;
    if (m_pending == 0) {
        Q_EMIT ready();
    }
}

void MprisPlayer::setPositionInternal(qint64 positionUs) {
    m_positionClock.start();
    if (assign(m_positionUs, positionUs)) {
        Q_EMIT positionChanged();
    }
}

} // namespace fluctus::mpris
