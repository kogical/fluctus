// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// A fake MPRIS player for tests: it owns `org.mpris.MediaPlayer2.<name>` on its own connection to
// the session bus (dbus-run-session in CTest) and records the calls it receives. Shared by the
// libs/mpris tests and every applet that tests code built on Fluctus::Mpris.
#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QStringList>
#include <QVariantMap>

inline const QString mprisPath = QStringLiteral("/org/mpris/MediaPlayer2");

/// org.mpris.MediaPlayer2 of the fake player.
class FakeRoot : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(QString Identity MEMBER identity)
    Q_PROPERTY(QString DesktopEntry MEMBER desktopEntry)
    Q_PROPERTY(bool CanRaise MEMBER canRaise)
    Q_PROPERTY(bool CanQuit MEMBER canQuit)

public:
    explicit FakeRoot(QObject *parent)
        : QDBusAbstractAdaptor(parent) {}

    QString identity{QStringLiteral("Fake Player")};
    QString desktopEntry{QStringLiteral("org.example.FakePlayer")};
    bool canRaise{true};
    bool canQuit{false};
    int raises{0};

public Q_SLOTS:
    void Raise() { ++raises; }
    void Quit() {}
};

/// org.mpris.MediaPlayer2.Player of the fake player.
class FakePlayer : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus MEMBER playbackStatus)
    Q_PROPERTY(QVariantMap Metadata MEMBER metadata)
    Q_PROPERTY(qlonglong Position MEMBER position)
    Q_PROPERTY(double Rate MEMBER rate)
    Q_PROPERTY(double Volume MEMBER volume)
    Q_PROPERTY(bool CanControl MEMBER canControl)
    Q_PROPERTY(bool CanPlay MEMBER canPlay)
    Q_PROPERTY(bool CanPause MEMBER canPause)
    Q_PROPERTY(bool CanGoNext MEMBER canGoNext)
    Q_PROPERTY(bool CanGoPrevious MEMBER canGoPrevious)
    Q_PROPERTY(bool CanSeek MEMBER canSeek)

public:
    explicit FakePlayer(QObject *parent)
        : QDBusAbstractAdaptor(parent) {}

    QString playbackStatus{QStringLiteral("Paused")};
    QVariantMap metadata{
        {QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/example/track/1")))},
        {QStringLiteral("xesam:title"), QStringLiteral("First Song")},
        {QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Ada"), QStringLiteral("Grace")}},
        {QStringLiteral("mpris:length"), qlonglong{180'000'000}},
    };
    qlonglong position{42'000'000};
    double rate{1.0};
    double volume{0.5};
    bool canControl{true};
    bool canPlay{true};
    bool canPause{true};
    bool canGoNext{true};
    bool canGoPrevious{false};
    bool canSeek{true};
    QStringList calls;
    qlonglong lastPosition{-1};

public Q_SLOTS:
    void Play() { calls << QStringLiteral("Play"); }
    void Pause() { calls << QStringLiteral("Pause"); }
    void PlayPause() { calls << QStringLiteral("PlayPause"); }
    void Stop() { calls << QStringLiteral("Stop"); }
    void Next() { calls << QStringLiteral("Next"); }
    void Previous() { calls << QStringLiteral("Previous"); }
    void Seek(qlonglong offset) { calls << QStringLiteral("Seek:%1").arg(offset); }
    void SetPosition(const QDBusObjectPath &track, qlonglong to) {
        calls << QStringLiteral("SetPosition:%1").arg(track.path());
        lastPosition = to;
    }

Q_SIGNALS:
    void Seeked(qlonglong position);
};

/// A fake player that owns `org.mpris.MediaPlayer2.<name>` on its own bus connection.
class FakeService : public QObject {
    Q_OBJECT

public:
    explicit FakeService(const QString &name)
        : busName(QStringLiteral("org.mpris.MediaPlayer2.") + name)
        , connection(QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("fake-") + name))
        , root(new FakeRoot(this))
        , player(new FakePlayer(this)) {}

    ~FakeService() override {
        unregister();
        QDBusConnection::disconnectFromBus(connection.name());
    }

    FakeService(const FakeService &) = delete;
    FakeService &operator=(const FakeService &) = delete;
    FakeService(FakeService &&) = delete;
    FakeService &operator=(FakeService &&) = delete;

    bool registerOnBus() {
        return connection.registerObject(mprisPath, this, QDBusConnection::ExportAdaptors) && connection.registerService(busName);
    }

    void unregister() {
        connection.unregisterService(busName);
        connection.unregisterObject(mprisPath);
    }

    void announce(const QString &interface, const QVariantMap &changed, const QStringList &invalidated = {}) {
        QDBusMessage signal = QDBusMessage::createSignal(mprisPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                         QStringLiteral("PropertiesChanged"));
        signal << interface << changed << invalidated;
        connection.send(signal);
    }

    QString busName;
    QDBusConnection connection;
    FakeRoot *root;
    FakePlayer *player;
};
