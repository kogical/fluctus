// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// One MPRIS media player on the session bus. MprisModel creates and owns these; read them from QML
// or C++ and call play(), pause(), next() and friends. All D-Bus calls are asynchronous.
#pragma once

#include "FluctusMpris/MprisMatching.hpp"

#include <QDBusConnection>
#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVariantMap>

#include <cstdint>

namespace fluctus::mpris {

class MprisPlayer : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString busName READ busName CONSTANT)
    Q_PROPERTY(uint pid READ pid NOTIFY pidChanged)
    Q_PROPERTY(QString identity READ identity NOTIFY identityChanged)
    Q_PROPERTY(QString desktopEntry READ desktopEntry NOTIFY identityChanged)

    Q_PROPERTY(PlaybackStatus playbackStatus READ playbackStatus NOTIFY playbackStatusChanged)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playbackStatusChanged)

    Q_PROPERTY(bool canControl READ canControl NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canPause READ canPause NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canStop READ canStop NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canSeek READ canSeek NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canRaise READ canRaise NOTIFY capabilitiesChanged)
    Q_PROPERTY(bool canQuit READ canQuit NOTIFY capabilitiesChanged)

    Q_PROPERTY(QString track READ track NOTIFY metadataChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY metadataChanged)
    Q_PROPERTY(QString album READ album NOTIFY metadataChanged)
    Q_PROPERTY(QUrl artUrl READ artUrl NOTIFY metadataChanged)
    Q_PROPERTY(QUrl url READ url NOTIFY metadataChanged)
    /// Track length in microseconds; 0 when unknown.
    Q_PROPERTY(qint64 length READ length NOTIFY metadataChanged)

    /// Last position the player reported, in microseconds. MPRIS does not signal position while
    /// playing: use currentPosition() for the live value.
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(double rate READ rate NOTIFY rateChanged)
    Q_PROPERTY(double volume READ volume NOTIFY volumeChanged)

public:
    enum class PlaybackStatus : std::uint8_t { Stopped, Playing, Paused };
    Q_ENUM(PlaybackStatus)

    /// Starts reading the player's properties; ready() fires once they and its pid are known.
    MprisPlayer(QDBusConnection bus, QString busName, QObject *parent = nullptr);
    /// A player that talks to no bus, for tests: feed it with applyProperties().
    explicit MprisPlayer(QString busName, QObject *parent = nullptr);

    [[nodiscard]] QString busName() const { return m_busName; }
    [[nodiscard]] uint pid() const noexcept { return m_pid; }
    [[nodiscard]] QString identity() const { return m_identity; }
    [[nodiscard]] QString desktopEntry() const { return m_desktopEntry; }
    [[nodiscard]] bool isReady() const noexcept { return m_pending == 0; }

    [[nodiscard]] PlaybackStatus playbackStatus() const noexcept { return m_status; }
    [[nodiscard]] bool isPlaying() const noexcept { return m_status == PlaybackStatus::Playing; }

    // The spec makes every control capability false while CanControl is false.
    [[nodiscard]] bool canControl() const noexcept { return m_canControl; }
    [[nodiscard]] bool canPlay() const noexcept { return m_canControl && m_canPlay; }
    [[nodiscard]] bool canPause() const noexcept { return m_canControl && m_canPause; }
    [[nodiscard]] bool canStop() const noexcept { return m_canControl; }
    [[nodiscard]] bool canGoNext() const noexcept { return m_canControl && m_canGoNext; }
    [[nodiscard]] bool canGoPrevious() const noexcept { return m_canControl && m_canGoPrevious; }
    [[nodiscard]] bool canSeek() const noexcept { return m_canControl && m_canSeek; }
    [[nodiscard]] bool canRaise() const noexcept { return m_canRaise; }
    [[nodiscard]] bool canQuit() const noexcept { return m_canQuit; }

    [[nodiscard]] const TrackMetadata &metadata() const noexcept { return m_metadata; }
    [[nodiscard]] QString track() const { return m_metadata.title; }
    [[nodiscard]] QString artist() const { return m_metadata.artist; }
    [[nodiscard]] QString album() const { return m_metadata.album; }
    [[nodiscard]] QUrl artUrl() const { return m_metadata.artUrl; }
    [[nodiscard]] QUrl url() const { return m_metadata.url; }
    [[nodiscard]] qint64 length() const noexcept { return m_metadata.lengthUs; }

    [[nodiscard]] qint64 position() const noexcept { return m_positionUs; }
    [[nodiscard]] double rate() const noexcept { return m_rate; }
    [[nodiscard]] double volume() const noexcept { return m_volume; }

    /// Position now, in microseconds: the last reported one advanced by the time since, times the
    /// rate, while playing; clamped to the track length when known.
    [[nodiscard]] Q_INVOKABLE qint64 currentPosition() const;

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void playPause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    /// Moves the playhead by `offsetUs` microseconds (negative seeks back).
    Q_INVOKABLE void seek(qint64 offsetUs);
    /// Moves the playhead to `positionUs` in the current track.
    Q_INVOKABLE void setPosition(qint64 positionUs);
    Q_INVOKABLE void setVolume(double volume);
    Q_INVOKABLE void raise();
    Q_INVOKABLE void quit();
    /// Asks the player for its position again; positionChanged() follows.
    Q_INVOKABLE void refreshPosition();

    /// Applies properties of the org.mpris.MediaPlayer2 and org.mpris.MediaPlayer2.Player
    /// interfaces (their names do not overlap), as GetAll or PropertiesChanged deliver them.
    void applyProperties(const QVariantMap &properties);
    /// Records the pid of the process that owns the bus name.
    void setPid(uint pid);

Q_SIGNALS:
    /// The first property reads and the pid lookup have finished (successfully or not).
    void ready();
    void pidChanged();
    void identityChanged();
    void playbackStatusChanged();
    void capabilitiesChanged();
    void metadataChanged();
    void positionChanged();
    void rateChanged();
    void volumeChanged();

private Q_SLOTS:
    void onPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onSeeked(qlonglong positionUs);

private:
    void fetchAll(const QString &interface);
    void fetchPid();
    void fetchProperty(const QString &interface, const QString &name);
    void callPlayer(const QString &method, const QVariantList &arguments = {});
    void callRoot(const QString &method);
    void setPlayerProperty(const QString &name, const QVariant &value);
    void finishPending();
    void setPositionInternal(qint64 positionUs);

    QDBusConnection m_bus;
    bool m_hasBus{false};
    QString m_busName;
    int m_pending{0};

    uint m_pid{0};
    QString m_identity;
    QString m_desktopEntry;
    PlaybackStatus m_status{PlaybackStatus::Stopped};
    bool m_canControl{false};
    bool m_canPlay{false};
    bool m_canPause{false};
    bool m_canGoNext{false};
    bool m_canGoPrevious{false};
    bool m_canSeek{false};
    bool m_canRaise{false};
    bool m_canQuit{false};
    TrackMetadata m_metadata;
    qint64 m_positionUs{0};
    QElapsedTimer m_positionClock;
    double m_rate{1.0};
    double m_volume{1.0};
};

} // namespace fluctus::mpris
