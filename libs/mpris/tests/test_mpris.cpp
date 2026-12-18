// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Tests for Fluctus::Mpris: metadata parsing and task matching headless, then MprisModel against a
// fake MPRIS player exported on its own connection to the session bus (dbus-run-session in CTest).

#include "FluctusMpris/MprisMatching.hpp"
#include "FluctusMpris/MprisModel.hpp"
#include "FluctusMpris/MprisPlayer.hpp"

#include <QCoreApplication>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QSignalSpy>
#include <QTest>

using namespace fluctus::mpris;

namespace {

const QString mprisPath = QStringLiteral("/org/mpris/MediaPlayer2");

} // namespace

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

class TestMpris : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void metadataReadsSpecAndSloppyTypes() {
        const TrackMetadata spec = TrackMetadata::fromMap({
            {QStringLiteral("mpris:trackid"), QStringLiteral("/track/7")},
            {QStringLiteral("xesam:title"), QStringLiteral("Song")},
            {QStringLiteral("xesam:artist"), QStringList{QStringLiteral("A"), QString(), QStringLiteral("B")}},
            {QStringLiteral("xesam:album"), QStringLiteral("Album")},
            {QStringLiteral("mpris:artUrl"), QStringLiteral("file:///tmp/cover.png")},
            {QStringLiteral("mpris:length"), qlonglong{1'000'000}},
        });
        QCOMPARE(spec.trackId, QStringLiteral("/track/7"));
        QCOMPARE(spec.title, QStringLiteral("Song"));
        QCOMPARE(spec.artist, QStringLiteral("A, B"));
        QCOMPARE(spec.album, QStringLiteral("Album"));
        QCOMPARE(spec.artUrl, QUrl(QStringLiteral("file:///tmp/cover.png")));
        QCOMPARE(spec.lengthUs, 1'000'000);

        const TrackMetadata sloppy = TrackMetadata::fromMap({
            {QStringLiteral("xesam:artist"), QStringLiteral("Solo")},
            {QStringLiteral("mpris:length"), 2'500'000.0},
            {QStringLiteral("xesam:url"), QStringLiteral("file:///music/My%20Song.flac")},
        });
        QCOMPARE(sloppy.artist, QStringLiteral("Solo"));
        QCOMPARE(sloppy.lengthUs, 2'500'000);
        QCOMPARE(sloppy.title, QStringLiteral("My Song.flac"));

        QCOMPARE(TrackMetadata::fromMap({{QStringLiteral("mpris:length"), -5}}).lengthUs, 0);
    }

    void launcherUrlsGiveDesktopEntries() {
        QCOMPARE(desktopEntryFromLauncherUrl(QUrl(QStringLiteral("applications:org.kde.elisa.desktop"))), QStringLiteral("org.kde.elisa"));
        QCOMPARE(desktopEntryFromLauncherUrl(QUrl(QStringLiteral("file:///usr/share/applications/firefox.desktop?wmClass=x"))),
                 QStringLiteral("firefox"));
        QCOMPARE(desktopEntryFromLauncherUrl(QUrl(QStringLiteral("applications:vlc"))), QStringLiteral("vlc"));
        QCOMPARE(desktopEntryFromLauncherUrl(QUrl()), QString());
    }

    void busNamesGivePlayerNames() {
        QCOMPARE(playerNameFromBusName(u"org.mpris.MediaPlayer2.vlc.instance4711"), QStringLiteral("vlc"));
        QCOMPARE(playerNameFromBusName(u"org.mpris.MediaPlayer2.firefox.instance_1_23"), QStringLiteral("firefox"));
        QCOMPARE(playerNameFromBusName(u"org.mpris.MediaPlayer2.spotify"), QStringLiteral("spotify"));
        QCOMPARE(playerNameFromBusName(u"org.kde.StatusNotifierWatcher"), QString());
    }

    void desktopEntriesMatchByNameOrLastComponent() {
        QVERIFY(desktopEntriesMatch(u"org.kde.elisa", u"org.kde.elisa"));
        QVERIFY(desktopEntriesMatch(u"firefox", u"org.mozilla.firefox"));
        QVERIFY(desktopEntriesMatch(u"vlc", u"org.videolan.VLC"));
        QVERIFY(desktopEntriesMatch(u"org.mozilla.firefox", u"firefox"));
        QVERIFY(!desktopEntriesMatch(u"vlc", u"org.kde.elisa"));
        QVERIFY(!desktopEntriesMatch(u"org.kde.kdeconnect.app", u"com.example.app"));
        QVERIFY(!desktopEntriesMatch(u"", u"org.kde.elisa"));
    }

    void descendantWalkStopsAtRootAndLoops() {
        const QHash<uint, uint> parents{{300, 200}, {200, 100}, {100, 1}, {50, 51}, {51, 50}};
        const ParentPidLookup lookup = [&](uint pid) { return parents.value(pid, 0); };
        QVERIFY(isDescendantOf(300, 100, lookup));
        QVERIFY(isDescendantOf(300, 200, lookup));
        QVERIFY(!isDescendantOf(100, 300, lookup));
        QVERIFY(!isDescendantOf(300, 300, lookup));
        QVERIFY(!isDescendantOf(50, 999, lookup)); // loop, bounded by maxDepth
        QVERIFY(isDescendantOf(static_cast<uint>(QCoreApplication::applicationPid()),
                               parentPidFromProc(static_cast<uint>(QCoreApplication::applicationPid())), parentPidFromProc));
    }

    void capabilitiesNeedCanControl() {
        MprisPlayer player(QStringLiteral("org.mpris.MediaPlayer2.test"));
        player.applyProperties({{QStringLiteral("CanPlay"), true}, {QStringLiteral("CanGoNext"), true}});
        QVERIFY(!player.canPlay());
        QVERIFY(!player.canGoNext());
        QVERIFY(!player.canStop());

        QSignalSpy spy(&player, &MprisPlayer::capabilitiesChanged);
        player.applyProperties({{QStringLiteral("CanControl"), true}});
        QCOMPARE(spy.count(), 1);
        QVERIFY(player.canPlay());
        QVERIFY(player.canGoNext());
        QVERIFY(player.canStop());
        QVERIFY(!player.canPause());
    }

    void positionAdvancesOnlyWhilePlaying() {
        MprisPlayer player(QStringLiteral("org.mpris.MediaPlayer2.test"));
        player.applyProperties({
            {QStringLiteral("Metadata"), QVariantMap{{QStringLiteral("mpris:length"), qlonglong{10'000'000}}}},
            {QStringLiteral("PlaybackStatus"), QStringLiteral("Paused")},
            {QStringLiteral("Position"), qlonglong{1'000'000}},
        });
        QTest::qWait(20);
        QCOMPARE(player.currentPosition(), 1'000'000);

        player.applyProperties({{QStringLiteral("PlaybackStatus"), QStringLiteral("Playing")}});
        QVERIFY(player.isPlaying());
        QTest::qWait(20);
        QVERIFY(player.currentPosition() > 1'000'000);

        player.applyProperties({{QStringLiteral("Position"), qlonglong{99'000'000}}});
        QCOMPARE(player.currentPosition(), 10'000'000); // clamped to the track length
    }

    void modelFindsAndDrivesAPlayerOnTheBus() {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no D-Bus session bus");
        }
        const QString name = QStringLiteral("fluctustest.instance%1").arg(QCoreApplication::applicationPid());
        auto fake = std::make_unique<FakeService>(name);
        QVERIFY(fake->registerOnBus());

        MprisModel model;
        model.setParentPidLookup([](uint) { return 0U; });
        QTRY_COMPARE(model.count(), 1);
        MprisPlayer *player = model.playerAt(0);
        QVERIFY(player != nullptr);

        // Everything is known by the time the row appears.
        QCOMPARE(player->busName(), fake->busName);
        QCOMPARE(player->pid(), static_cast<uint>(QCoreApplication::applicationPid()));
        QCOMPARE(player->identity(), QStringLiteral("Fake Player"));
        QCOMPARE(player->track(), QStringLiteral("First Song"));
        QCOMPARE(player->artist(), QStringLiteral("Ada, Grace"));
        QCOMPARE(player->length(), 180'000'000);
        QCOMPARE(player->position(), 42'000'000);
        QCOMPARE(player->playbackStatus(), MprisPlayer::PlaybackStatus::Paused);
        QVERIFY(player->canGoNext());
        QVERIFY(!player->canGoPrevious());
        QCOMPARE(model.data(model.index(0), static_cast<int>(MprisModel::Role::TrackRole)).toString(), QStringLiteral("First Song"));

        // Matching: by pid, by desktop entry, and not at all.
        QCOMPARE(model.playerForLauncherUrl(QUrl(), static_cast<uint>(QCoreApplication::applicationPid())), player);
        QCOMPARE(model.playerForLauncherUrl(QUrl(QStringLiteral("applications:org.example.FakePlayer.desktop")), 0), player);
        QCOMPARE(model.playerForLauncherUrl(QUrl(QStringLiteral("applications:org.kde.dolphin.desktop")), 1), nullptr);

        // Calls reach the player.
        player->play();
        player->next();
        player->seek(-5);
        player->setPosition(7);
        player->raise();
        player->setVolume(0.25);
        QTRY_COMPARE(fake->player->calls,
                     (QStringList{QStringLiteral("Play"), QStringLiteral("Next"), QStringLiteral("Seek:-5"),
                                  QStringLiteral("SetPosition:/org/example/track/1")}));
        QCOMPARE(fake->player->lastPosition, 7);
        QTRY_COMPARE(fake->root->raises, 1);
        QTRY_COMPARE(fake->player->volume, 0.25);

        // Changes arrive through PropertiesChanged, invalidation and Seeked.
        QSignalSpy rowChanges(&model, &MprisModel::dataChanged);
        fake->player->playbackStatus = QStringLiteral("Playing");
        fake->announce(QStringLiteral("org.mpris.MediaPlayer2.Player"),
                       {{QStringLiteral("Metadata"), QVariantMap{{QStringLiteral("xesam:title"), QStringLiteral("Second Song")}}}},
                       {QStringLiteral("PlaybackStatus")});
        QTRY_COMPARE(player->track(), QStringLiteral("Second Song"));
        QTRY_COMPARE(player->playbackStatus(), MprisPlayer::PlaybackStatus::Playing);
        QVERIFY(rowChanges.count() >= 2);

        Q_EMIT fake->player->Seeked(9'000'000);
        QTRY_COMPARE(player->position(), 9'000'000);

        // The row goes when the name does, and comes back with a new player.
        QSignalSpy removed(&model, &MprisModel::rowsRemoved);
        fake->unregister();
        QTRY_COMPARE(model.count(), 0);
        QCOMPARE(removed.count(), 1);

        QVERIFY(fake->registerOnBus());
        QTRY_COMPARE(model.count(), 1);
        QCOMPARE(model.playerAt(0)->track(), QStringLiteral("First Song"));
        fake.reset();
        QTRY_COMPARE(model.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestMpris)
#include "test_mpris.moc"
