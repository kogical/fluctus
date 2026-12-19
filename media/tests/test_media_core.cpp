// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Tests for Fluctus Media: the pure core headless, then the sources model against fake MPRIS
// players on the session bus (dbus-run-session in CTest).

#include "backend/MediaSources.hpp"
#include "core/MediaLogic.hpp"

#include "FakeMprisPlayer.hpp"

#include <QCoreApplication>
#include <QSignalSpy>
#include <QTest>

#include <memory>

using namespace fluctus::media;

namespace {

[[nodiscard]] std::unique_ptr<FakeService> fakePlayer(const QString &name, const QString &desktopEntry, const QString &status) {
    auto fake = std::make_unique<FakeService>(QStringLiteral("%1.instance%2").arg(name).arg(QCoreApplication::applicationPid()));
    fake->root->identity = name;
    fake->root->desktopEntry = desktopEntry;
    fake->player->playbackStatus = status;
    return fake;
}

void setStatus(FakeService &fake, const QString &status) {
    fake.player->playbackStatus = status;
    fake.announce(QStringLiteral("org.mpris.MediaPlayer2.Player"), {{QStringLiteral("PlaybackStatus"), status}});
}

} // namespace

class TestMediaCore : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void bestSourcePrefersPinnedThenNewestPlayingThenLastUsed() {
        using core::SourceState;
        QCOMPARE(core::bestSource({}), -1);

        const std::vector<SourceState> idle{
            {.playing = false, .playingSince = 0, .lastActive = 5, .pinned = false},
            {.playing = false, .playingSince = 0, .lastActive = 9, .pinned = false},
        };
        QCOMPARE(core::bestSource(idle), 1);

        const std::vector<SourceState> playing{
            {.playing = true, .playingSince = 10, .lastActive = 10, .pinned = false},
            {.playing = false, .playingSince = 0, .lastActive = 30, .pinned = false},
            {.playing = true, .playingSince = 20, .lastActive = 20, .pinned = false},
        };
        QCOMPARE(core::bestSource(playing), 2);

        auto pinned = playing;
        pinned[1].pinned = true;
        QCOMPARE(core::bestSource(pinned), 1);
    }

    void viewKindFollowsMode() {
        using core::Mode;
        using core::ViewKind;
        QCOMPARE(core::viewKind(Mode::Auto, 0, 0), ViewKind::Empty);
        QCOMPARE(core::viewKind(Mode::List, 0, 0), ViewKind::Empty);
        QCOMPARE(core::viewKind(Mode::Auto, 1, 0), ViewKind::Card);
        QCOMPARE(core::viewKind(Mode::Auto, 3, 1), ViewKind::Card);
        QCOMPARE(core::viewKind(Mode::Auto, 3, 2), ViewKind::List);
        QCOMPARE(core::viewKind(Mode::Auto, 2, 0), ViewKind::List);
        QCOMPARE(core::viewKind(Mode::Best, 3, 2), ViewKind::Card);
        QCOMPARE(core::viewKind(Mode::List, 1, 1), ViewKind::List);
    }

    void sourceKeysAndKinds() {
        QCOMPARE(core::sourceKey("Spotify", "spotify"), std::string("spotify"));
        QCOMPARE(core::sourceKey("", "Chromium"), std::string("chromium"));

        QVERIFY(core::isKdeConnect("org.mpris.MediaPlayer2.kdeconnect.mpris_000001"));
        QVERIFY(!core::isKdeConnect("org.mpris.MediaPlayer2.spotify"));
        QVERIFY(core::isBrowserIntegration("org.mpris.MediaPlayer2.plasma-browser-integration"));
        QVERIFY(!core::isBrowserIntegration("org.mpris.MediaPlayer2.chromium.instance3"));

        QVERIFY(core::isBrowser("firefox", "org.mpris.MediaPlayer2.firefox.instance_1_42"));
        QVERIFY(core::isBrowser("com.brave.Browser", "org.mpris.MediaPlayer2.brave.instance7"));
        QVERIFY(core::isBrowser("", "org.mpris.MediaPlayer2.chromium.instance3"));
        QVERIFY(core::isBrowser("", "org.mpris.MediaPlayer2.plasma-browser-integration"));
        QVERIFY(!core::isBrowser("spotify", "org.mpris.MediaPlayer2.spotify"));
        QVERIFY(!core::isBrowser("org.kde.elisa", "org.mpris.MediaPlayer2.elisa"));
    }

    void blocksNormaliseAndRoundTrip() {
        using core::BlockSet;
        const auto blocks = core::parseBlocks(" title , -cover,bogus,title,controls", BlockSet::Card);
        QCOMPARE(blocks.size(), core::knownBlocks(BlockSet::Card).size());
        QCOMPARE(blocks[0], (core::Block{.id = "title", .visible = true}));
        QCOMPARE(blocks[1], (core::Block{.id = "cover", .visible = false}));
        QCOMPARE(blocks[2], (core::Block{.id = "controls", .visible = true}));
        QCOMPARE(blocks[3], (core::Block{.id = "artist", .visible = false}));
        QCOMPARE(core::formatBlocks(blocks), std::string("title,-cover,controls,-artist,-album,-scrubber,-times,-volume,-source,-chips"));
        QCOMPARE(core::parseBlocks("", BlockSet::Strip).size(), core::knownBlocks(BlockSet::Strip).size());

        // The defaults in main.xml are the first preset of each set.
        QCOMPARE(core::presetBlocks(BlockSet::Card, "full"), std::string("cover,title,artist,album,scrubber,times,controls,-volume,source,chips"));
        QCOMPARE(core::presetBlocks(BlockSet::Row, "full"), std::string("cover,badge,title,subtitle,-volume,prev,playpause,next"));
        QCOMPARE(core::presetBlocks(BlockSet::Strip, "compact"), std::string("cover,title,prev,playpause,next,-artist"));
        QCOMPARE(core::presetBlocks(BlockSet::Card, "nonsense"), core::presetBlocks(BlockSet::Card, "full"));

        QCOMPARE(core::matchingPreset(BlockSet::Card, "cover,title,artist,scrubber,controls,-volume"), std::string("compact"));
        QCOMPARE(core::matchingPreset(BlockSet::Row, core::presetBlocks(BlockSet::Row, "text")), std::string("text"));
        QCOMPARE(core::matchingPreset(BlockSet::Card, "title,cover"), std::string());
    }

    void cardFitPicksShapeAndDropsInOrder() {
        using core::CardLayout;
        using core::CardShape;
        const core::FitMetrics m{.padding = 16, .spacing = 8, .minCover = 56};
        const std::vector<core::FitBlock> text{
            {.id = "title", .height = 24}, {.id = "artist", .height = 18}, {.id = "album", .height = 16},
            {.id = "scrubber", .height = 12}, {.id = "times", .height = 14}, {.id = "controls", .height = 40},
            {.id = "source", .height = 18}, {.id = "chips", .height = 28},
        };

        const auto tiny = core::fitCard(140, 140, text, true, CardLayout::Auto, m);
        QCOMPARE(tiny.shape, CardShape::Tiny);
        QCOMPARE(tiny.coverSize, 108.0);

        const auto bar = core::fitCard(560, 96, text, true, CardLayout::Auto, m);
        QCOMPARE(bar.shape, CardShape::Bar);
        QCOMPARE(bar.coverSize, 64.0);
        QVERIFY(std::ranges::find(bar.dropped, "chips") != bar.dropped.end());
        QVERIFY(std::ranges::find(bar.dropped, "title") == bar.dropped.end());

        // Tall: a cover above everything.
        const auto tall = core::fitCard(270, 440, text, true, CardLayout::Auto, m);
        QCOMPARE(tall.shape, CardShape::Column);
        QVERIFY(tall.coverSize >= 56);

        // Wide: the cover moves left, costing only the chips (a column would lose three blocks).
        const auto wide = core::fitCard(480, 240, text, true, CardLayout::Auto, m);
        QCOMPARE(wide.shape, CardShape::Side);
        QVERIFY(qFuzzyCompare(wide.coverSize, 448 * 0.42));
        QCOMPARE(wide.dropped, std::vector<std::string>{"chips"});

        // Forcing a single column on a wide card drops blocks in the documented order.
        const auto forced = core::fitCard(480, 240, text, true, CardLayout::Column, m);
        QCOMPARE(forced.shape, CardShape::Column);
        QVERIFY(!forced.dropped.empty());
        const auto order = core::dropOrder();
        for (std::size_t i = 0; i < forced.dropped.size(); ++i) {
            QCOMPARE(std::string_view(forced.dropped[i]), order[i]);
        }

        // Without a cover the text just has to fit.
        const auto noCover = core::fitCard(300, 160, text, false, CardLayout::Auto, m);
        QCOMPARE(noCover.shape, CardShape::Column);
        QCOMPARE(noCover.coverSize, 0.0);
        QCOMPARE(noCover.dropped.front(), std::string("chips"));

        // Cover left on a card too narrow for it falls back to a column.
        QCOMPARE(core::fitCard(200, 400, text, true, CardLayout::Side, m).shape, CardShape::Column);
    }

    void dominantColorFindsTheVividHue() {
        QVERIFY(!core::dominantColor({}).has_value());

        std::vector<core::Rgb> mostlyGreyWithRed(100, core::Rgb{128, 128, 128});
        for (std::size_t i = 0; i < 20; ++i) {
            mostlyGreyWithRed[i] = core::Rgb{220, 30, 40};
        }
        QCOMPARE(core::dominantColor(mostlyGreyWithRed), (core::Rgb{220, 30, 40}));

        std::vector<core::Rgb> greyscale{{0, 0, 0}, {255, 255, 255}};
        QCOMPARE(core::dominantColor(greyscale), (core::Rgb{128, 128, 128}));
    }

    void sourcesOrderFilterAndPin() {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no D-Bus session bus");
        }
        auto paused = fakePlayer(QStringLiteral("fluctusmediaa"), QStringLiteral("org.example.Alpha"), QStringLiteral("Paused"));
        auto playing = fakePlayer(QStringLiteral("fluctusmediab"), QStringLiteral("org.example.Beta"), QStringLiteral("Playing"));
        QVERIFY(paused->registerOnBus());
        QVERIFY(playing->registerOnBus());

        backend::MediaSources sources;
        QTRY_COMPARE(sources.count(), 2);
        QCOMPARE(sources.playingCount(), 1);
        QVERIFY(sources.best() != nullptr);
        QCOMPARE(sources.best()->identity(), QStringLiteral("fluctusmediab"));
        QCOMPARE(sources.playerAt(0), sources.best());
        QCOMPARE(sources.data(sources.index(0), static_cast<int>(backend::MediaSources::Role::KeyRole)).toString(),
                 QStringLiteral("org.example.beta"));
        QCOMPARE(sources.others().size(), 1);

        // The source that starts playing last becomes best and moves to the top.
        QSignalSpy moved(&sources, &QAbstractItemModel::rowsMoved);
        setStatus(*paused, QStringLiteral("Playing"));
        QTRY_COMPARE(sources.best()->identity(), QStringLiteral("fluctusmediaa"));
        QCOMPARE(sources.playingCount(), 2);
        QCOMPARE(sources.playerAt(0)->identity(), QStringLiteral("fluctusmediaa"));
        QVERIFY(moved.count() >= 1);

        // A pin wins over playing.
        sources.togglePin(sources.playerAt(1));
        QCOMPARE(sources.pinnedKey(), QStringLiteral("org.example.beta"));
        QCOMPARE(sources.best()->identity(), QStringLiteral("fluctusmediab"));

        // Excluding the pinned source hides it and drops the pin.
        sources.setExcludedKeys({QStringLiteral("org.example.beta")});
        QCOMPARE(sources.count(), 1);
        QCOMPARE(sources.pinnedKey(), QString());
        QCOMPARE(sources.best()->identity(), QStringLiteral("fluctusmediaa"));
        QCOMPARE(sources.claims().size(), std::size_t{2});

        sources.setExcludedKeys({});
        QCOMPARE(sources.count(), 2);

        // Rows go with their players.
        playing.reset();
        QTRY_COMPARE(sources.count(), 1);
        paused.reset();
        QTRY_COMPARE(sources.count(), 0);
        QCOMPARE(sources.best(), nullptr);
    }

    void stoppedEmptyPlayersAreLeftOut() {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no D-Bus session bus");
        }
        auto idle = fakePlayer(QStringLiteral("fluctusmediaidle"), QStringLiteral("org.example.Idle"), QStringLiteral("Stopped"));
        idle->player->metadata = {};
        auto paused = fakePlayer(QStringLiteral("fluctusmediap"), QStringLiteral("org.example.Paused"), QStringLiteral("Paused"));
        QVERIFY(idle->registerOnBus());
        QVERIFY(paused->registerOnBus());

        backend::MediaSources sources;
        QTRY_COMPARE(sources.count(), 1);
        QCOMPARE(sources.playerAt(0)->identity(), QStringLiteral("fluctusmediap"));

        // Loading a track makes it a source.
        idle->player->metadata = {{QStringLiteral("xesam:title"), QStringLiteral("Song")}};
        idle->announce(QStringLiteral("org.mpris.MediaPlayer2.Player"), {{QStringLiteral("Metadata"), idle->player->metadata}});
        QTRY_COMPARE(sources.count(), 2);
    }

    void pausedSourcesLeaveAfterTheTimeout() {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no D-Bus session bus");
        }
        auto paused = fakePlayer(QStringLiteral("fluctusmediapt"), QStringLiteral("org.example.Pt"), QStringLiteral("Paused"));
        QVERIFY(paused->registerOnBus());

        backend::MediaSources sources;
        QTRY_COMPARE(sources.count(), 1);
        sources.setPausedTimeout(200);
        QTRY_COMPARE(sources.count(), 0);

        // Playing brings it back, and pausing starts the clock again.
        setStatus(*paused, QStringLiteral("Playing"));
        QTRY_COMPARE(sources.count(), 1);
        setStatus(*paused, QStringLiteral("Paused"));
        QCOMPARE(sources.count(), 1);
        QTRY_COMPARE(sources.count(), 0);

        sources.setPausedTimeout(0);
        QCOMPARE(sources.count(), 1);
    }

    void browserIntegrationHidesTheBrowsersOwnPlayer() {
        if (!QDBusConnection::sessionBus().isConnected()) {
            QSKIP("no D-Bus session bus");
        }
        auto native = fakePlayer(QStringLiteral("chromium"), QStringLiteral("helium"), QStringLiteral("Playing"));
        auto other = fakePlayer(QStringLiteral("fluctusmediac"), QStringLiteral("org.example.Gamma"), QStringLiteral("Paused"));
        QVERIFY(native->registerOnBus());
        QVERIFY(other->registerOnBus());

        backend::MediaSources sources;
        QTRY_COMPARE(sources.count(), 2);

        // The mirror of the same browser replaces its own player; other apps stay.
        FakeService mirror(QStringLiteral("plasma-browser-integration"));
        mirror.root->identity = QStringLiteral("Helium Browser");
        mirror.root->desktopEntry = QStringLiteral("helium");
        mirror.player->playbackStatus = QStringLiteral("Playing");
        QVERIFY(mirror.registerOnBus());
        QTRY_COMPARE(sources.count(), 2);
        QTRY_VERIFY(sources.playerAt(0) && sources.playerAt(0)->identity() == QStringLiteral("Helium Browser"));
        QCOMPARE(sources.playerAt(1)->identity(), QStringLiteral("fluctusmediac"));

        // Without the mirror the browser's own player comes back.
        mirror.unregister();
        QTRY_VERIFY(sources.playerAt(0) && sources.playerAt(0)->identity() == QStringLiteral("chromium"));
        QCOMPARE(sources.count(), 2);
    }
};

QTEST_GUILESS_MAIN(TestMediaCore)
#include "test_media_core.moc"
