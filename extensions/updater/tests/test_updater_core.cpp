// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/PackManager.hpp"
#include "backend/SystemWatchers.hpp"
#include "backend/UpdateChecker.hpp"
#include "backend/UpdateListModel.hpp"
#include "core/ArchVersion.hpp"
#include "core/MascotPack.hpp"
#include "core/MoodEngine.hpp"
#include "core/PackageFilter.hpp"
#include "core/PacmanLogParser.hpp"

#include <KZip>

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace core = fluctus::updater::core;
namespace backend = fluctus::updater::backend;

class TestUpdaterCore final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void testArchVersionCompare() {
        QVERIFY(core::compareArchVersions("1.0-1", "1.0-1") == 0);
        QVERIFY(core::compareArchVersions("1.0-1", "1.0-2") < 0);
        QVERIFY(core::compareArchVersions("1.0-1.1", "1.0-1.2") < 0);
        QVERIFY(core::compareArchVersions("1.9-1", "1.10-1") < 0);
        QVERIFY(core::compareArchVersions("1:1.0-1", "99.0-1") > 0);
        QVERIFY(core::compareArchVersions("2.0a-1", "2.0-1") < 0);
        QVERIFY(core::compareArchVersions("2.0-1", "2.0.1-1") < 0);
        QVERIFY(core::compareArchVersions("9.0.1224-1", "9.0.1225-1") < 0);

        QVERIFY(!core::isUpstreamVersionBump("1.7.0-1", "1.7.0-2"));
        QVERIFY(core::isUpstreamVersionBump("1.7.0-1", "1.7.1-1"));
        QVERIFY(core::isUpstreamVersionBump("1.7.0-1", "1:1.7.0-1"));
    }

    void testPacmanTimestampAndIncrementalLogParsing() {
        const auto ts = core::parsePacmanTimestampUtc("2026-12-13T09:19:36+0100");
        QVERIFY(ts.has_value());
        const auto tsUtc = core::parsePacmanTimestampUtc("2026-12-13T08:19:36Z");
        QVERIFY(tsUtc.has_value());
        QCOMPARE(*ts, *tsUtc);

        const auto tsColon = core::parsePacmanTimestampUtc("2026-12-13T09:19:36+01:00");
        QVERIFY(tsColon.has_value());
        QCOMPARE(*tsColon, *tsUtc);
        QVERIFY(!core::parsePacmanTimestampUtc("not-a-timestamp").has_value());

        core::PacmanLogState state;
        const std::string chunk1 =
            "[2026-12-10T10:00:00+0100] [PACMAN] Running 'pacman -Syu'\n"
            "[2026-12-10T10:00:01+0100] [PACMAN] starting full system upgrade\n"
            "[2026-12-10T10:00:10+0100] [ALPM] transaction started\n"
            "[2026-12-10T10:00:11+0100] [ALPM] upgraded firefox (133.0-1 -> 134.0-1)\n";
        const auto r1 = core::parsePacmanLogChunk(chunk1, state);
        QVERIFY(r1.sawFullUpgradeStart);
        QVERIFY(!r1.sawTransactionCompleted);
        QCOMPARE(r1.upgradedInChunk, 1);

        const std::string chunk2 =
            "[2026-12-10T10:00:12+0100] [ALPM] upgraded mesa (24.2-1 -> 24.3-1)\n"
            "[2026-12-10T10:00:13+0100] [ALPM] transaction completed\n"
            "[2026-12-11T12:00:00+0100] [PACMAN] Running 'pacman --upgrade -- /home/user/.cache/paru/clone/foo/foo-1.0-1-x86_64.pkg.tar.zst'\n";
        const auto r2 = core::parsePacmanLogChunk(chunk2, state);
        QVERIFY(r2.sawTransactionCompleted);
        QVERIFY(r2.sawAurUpgrade);
        QCOMPARE(state.lastUpgradedCount, 2);
        QVERIFY(state.lastCompletedFullUpgradeUtc > state.lastFullUpgradeStartUtc);
        QVERIFY(state.lastAurUpgradeUtc > state.lastCompletedFullUpgradeUtc);
    }

    void testFilterGroupCollapseAndCvePromotion() {
        auto pacmanPkgs = core::parseArchUpdateLines(
            "libfoo 1.0-1 -> 1.1-1\n"
            "libbar 2.0-1 -> 2.0-2\n"
            "libssl-vuln 3.0.1-1 -> 3.0.2-1\n"
            "firefox 134.0-1 -> 135.0-1\n"
            "firefox-rebuild 134.0-1 -> 134.0-2\n"
            "plasma-desktop 6.8.1-1 -> 6.8.2-1\n"
            "plasma-workspace 6.8.1-1 -> 6.8.2-1\n"
            "plasma-nm 6.8.1-1 -> 6.8.2-1\n"
            "linux-cachyos 6.12.1-1 -> 6.13.0-1\n",
            core::PackageSource::Pacman
        );
        auto aurPkgs = core::parseArchUpdateLines(
            "cool-aur-app 0.9-1 -> 1.0-1\n",
            core::PackageSource::Aur
        );
        auto flatpakPkgs = core::parseFlatpakUpdateLines(
            "org.gimp.GIMP\t3.0.2\tstable\n"
            "org.gimp.GIMP\t3.0.2\tstable\n"
        );

        std::vector<core::PendingPackage> all;
        all.insert(all.end(), pacmanPkgs.begin(), pacmanPkgs.end());
        all.insert(all.end(), aurPkgs.begin(), aurPkgs.end());
        all.insert(all.end(), flatpakPkgs.begin(), flatpakPkgs.end());

        core::enrichPendingPackages(
            all,
            {"firefox", "firefox-rebuild", "linux-cachyos"},
            {"firefox"}
        );

        const std::vector<core::SecurityAdvisory> advisories = {
            // Matches libssl-vuln 3.0.1-1 -> 3.0.2-1 (even though it's a non-explicit library!)
            core::SecurityAdvisory{
                .name = "AVG-9001",
                .packages = {"libssl-vuln"},
                .cveIds = {"CVE-2026-9999"},
                .severity = core::Severity::Critical,
                .status = "Fixed",
                .affectedVersion = "3.0.1-1",
                .fixedVersion = "3.0.2-1",
                .type = "remote code execution",
            },
            // Already fixed in an ancient version — must NOT match firefox 134.0-1 -> 135.0-1
            core::SecurityAdvisory{
                .name = "AVG-1000",
                .packages = {"firefox"},
                .cveIds = {"CVE-2020-0001"},
                .severity = core::Severity::Critical,
                .status = "Fixed",
                .affectedVersion = "70.0-1",
                .fixedVersion = "71.0-1",
                .type = "old bug",
            },
        };

        const auto res = core::filterAndRankUpdates(std::move(all), advisories);
        QCOMPARE(res.totalPending, 11);
        QCOMPARE(res.pacmanCount, 9);
        QCOMPARE(res.aurCount, 1);
        QCOMPARE(res.flatpakCount, 1);
        QCOMPARE(res.criticalCveCount, 1);
        QCOMPARE(res.hiddenLibraryCount, 3); // libfoo, libbar, firefox-rebuild (pkgrel only)

        // Critical CVE library must be ranked #1!
        QVERIFY(!res.notableEntries.empty());
        QCOMPARE(res.notableEntries.front().title, std::string("libssl-vuln"));
        QVERIFY(res.notableEntries.front().isSecurityFix);
        QCOMPARE(res.notableEntries.front().cveSeverity, core::Severity::Critical);

        // 3 plasma-* packages collapsed into a single "KDE Plasma" entry
        bool sawPlasmaGroup = false;
        for (const auto &entry : res.notableEntries) {
            if (entry.title == "KDE Plasma") {
                sawPlasmaGroup = true;
                QCOMPARE(entry.collapsedCount, 3);
            }
        }
        QVERIFY(sawPlasmaGroup);
    }

    void testFlatpakIdFromRef() {
        QCOMPARE(core::flatpakIdFromRef("app/org.gimp.GIMP/x86_64/stable"), std::string_view("org.gimp.GIMP"));
        QCOMPARE(
            core::flatpakIdFromRef("runtime/org.freedesktop.Platform.GL.default/x86_64/25.08-extra"),
            std::string_view("org.freedesktop.Platform.GL.default")
        );
        QCOMPARE(core::flatpakIdFromRef("app/org.example.Partial"), std::string_view("org.example.Partial"));
        QVERIFY(core::flatpakIdFromRef("appstream2").empty());
        QVERIFY(core::flatpakIdFromRef("").empty());
    }

    void testMoodStateMachineAndCircuitBreaker() {
        core::MoodThresholds t;
        const std::int64_t now = 1'800'000'000;

        // Updating takes top priority
        auto s = core::evaluateMood({.isUpdatingNow = true, .nowUtc = now, .totalPending = 50}, t);
        QCOMPARE(s.mood, core::Mood::Updating);

        // Freshly updated with 0 pending -> Celebrating
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 3600, .totalPending = 0}, t);
        QCOMPARE(s.mood, core::Mood::Celebrating);

        // Older than celebration window with 0 pending -> Happy
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 8 * 3600, .totalPending = 0}, t);
        QCOMPARE(s.mood, core::Mood::Happy);

        // 6 days stale with 10 pending -> Bored
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 6 * 86400, .totalPending = 10}, t);
        QCOMPARE(s.mood, core::Mood::Bored);
        QCOMPARE(s.daysSinceLastUpdate, 6);

        // 12 days stale -> Sad
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 12 * 86400, .totalPending = 10}, t);
        QCOMPARE(s.mood, core::Mood::Sad);

        // Critical CVE -> Dramatic immediately
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 86400, .totalPending = 2, .criticalCveCount = 1}, t);
        QCOMPARE(s.mood, core::Mood::Dramatic);
        QVERIFY(!s.circuitBreakerTripped);

        // Circuit breaker trips at >= 200 total pending
        s = core::evaluateMood({.nowUtc = now, .lastUpdateUtc = now - 3 * 86400, .totalPending = 247, .notablePending = 15}, t);
        QCOMPARE(s.mood, core::Mood::Dramatic);
        QVERIFY(s.circuitBreakerTripped);
    }

    void testMascotFallbackAndPathSafety() {
        core::MascotPack minimal;
        minimal.id = "two-sprite";
        minimal.sprites[core::Mood::Happy] = "sprites/happy.webp";
        minimal.sprites[core::Mood::Sad] = "sprites/sad.gif";

        QCOMPARE(core::resolveSpritePath(minimal, core::Mood::Celebrating), std::string("sprites/happy.webp"));
        QCOMPARE(core::resolveSpritePath(minimal, core::Mood::Dramatic), std::string("sprites/sad.gif"));
        QVERIFY(core::isAnimatedSpritePath("sprites/happy.webp"));
        QVERIFY(core::isAnimatedSpritePath("sprites/sad.GIF"));
        QVERIFY(!core::isAnimatedSpritePath("sprites/happy.svg"));

        QVERIFY(core::isSafeRelativePackPath("sprites/happy.svg"));
        QVERIFY(!core::isSafeRelativePackPath("../escape.svg"));
        QVERIFY(!core::isSafeRelativePackPath("/etc/passwd"));
        QVERIFY(!core::isSafeRelativePackPath("sprites/../../escape.svg"));

        minimal.headlines[core::Mood::Sad] = {"Feed me!"};
        QCOMPARE(core::resolveHeadline(minimal, core::Mood::Sad), std::string("Feed me!"));
        QVERIFY(core::resolveHeadline(minimal, core::Mood::Happy).empty());

        QCOMPARE(core::extractUpdateRunnerLabel("paru -Syu && flatpak update"), std::string("paru & flatpak"));
        QCOMPARE(core::extractUpdateRunnerLabel("sudo pacman -Syu"), std::string("pacman"));
        QCOMPARE(core::extractUpdateRunnerLabel("/usr/bin/topgrade"), std::string("topgrade"));
        QCOMPARE(core::extractUpdateRunnerLabel(""), std::string("terminal"));
    }

    void testSecurityTrackerJsonParsing() {
        const QByteArray sample = R"json([
            {
                "name": "AVG-9999",
                "packages": ["openssl"],
                "status": "Fixed",
                "severity": "Critical",
                "type": "arbitrary code execution",
                "affected": "3.4.0-1",
                "fixed": "3.4.1-1",
                "issues": ["CVE-2026-1111"]
            },
            {
                "name": "AVG-9998",
                "packages": ["unfixed-pkg"],
                "status": "Vulnerable",
                "severity": "Low",
                "affected": "1.0-1",
                "fixed": null,
                "issues": ["CVE-2026-2222"]
            }
        ])json";
        const auto parsed = backend::UpdateChecker::parseSecurityTrackerJson(sample);
        QCOMPARE(parsed.size(), static_cast<std::size_t>(1));
        QCOMPARE(parsed.front().name, std::string("AVG-9999"));
        QCOMPARE(parsed.front().severity, core::Severity::Critical);
        QCOMPARE(parsed.front().fixedVersion, std::string("3.4.1-1"));
    }

    void testInotifySystemWatchersLive() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString pacmanDir = tmp.filePath(QStringLiteral("pacman"));
        QVERIFY(QDir().mkpath(pacmanDir));
        const QString logPath = tmp.filePath(QStringLiteral("pacman.log"));

        {
            QFile log(logPath);
            QVERIFY(log.open(QIODevice::WriteOnly));
            log.write("[2026-12-01T10:00:00+0000] [PACMAN] starting full system upgrade\n");
        }

        backend::SystemWatchers watchers(backend::SystemWatchers::Paths{
            .pacmanDir = pacmanDir,
            .pacmanLogPath = logPath,
            .pacmanCacheDir = {},
            .modulesDir = {},
            .runningReleaseOverride = {},
            .bootUtcOverride = 0,
            .enableJournal = false,
        });
        QSignalSpy lockSpy(&watchers, &backend::SystemWatchers::pacmanLockChanged);
        QSignalSpy upgradeSpy(&watchers, &backend::SystemWatchers::pacmanUpgradeDetected);

        watchers.start();
        QVERIFY(!watchers.isPacmanLocked());
        QVERIFY(watchers.lastPacmanUpdateUtc() > 0);

        // Simulate pacman creating db.lck
        const QString lockPath = QDir(pacmanDir).filePath(QStringLiteral("db.lck"));
        {
            QFile lockFile(lockPath);
            QVERIFY(lockFile.open(QIODevice::WriteOnly));
            lockFile.write("12345\n");
        }
        QVERIFY(lockSpy.wait(2000));
        QCOMPARE(lockSpy.last().at(0).toBool(), true);
        QVERIFY(watchers.isPacmanLocked());

        // Simulate pacman appending an upgrade and releasing db.lck
        {
            QFile log(logPath);
            QVERIFY(log.open(QIODevice::Append));
            log.write("[2026-12-13T09:00:00+0000] [PACMAN] starting full system upgrade\n");
            log.write("[2026-12-13T09:00:05+0000] [ALPM] upgraded firefox (134.0-1 -> 135.0-1)\n");
            log.write("[2026-12-13T09:00:06+0000] [ALPM] transaction completed\n");
        }
        QVERIFY(QFile::remove(lockPath));

        QVERIFY(upgradeSpy.wait(2000));
        QVERIFY(!watchers.isPacmanLocked());
        QCOMPARE(upgradeSpy.last().at(1).toInt(), 1);
    }

    void testPackManagerBuiltInsAndZipImport() {
        QTemporaryDir userPacksDir;
        QTemporaryDir stagingDir;
        QVERIFY(userPacksDir.isValid());
        QVERIFY(stagingDir.isValid());

        backend::PackManager manager(userPacksDir.path());
        QVERIFY(manager.packs().size() >= 4);
        const auto catPack = manager.findPack(QStringLiteral("cat"));
        QVERIFY(catPack.has_value());
        QVERIFY(catPack->isBuiltIn);
        QVERIFY(backend::PackManager::spriteUrlForMood(*catPack, core::Mood::Happy).toString().startsWith(QStringLiteral("qrc:/")));

        const auto edekPack = manager.findPack(QStringLiteral("edek"));
        QVERIFY(edekPack.has_value());
        QVERIFY(edekPack->isBuiltIn);
        QCOMPARE(edekPack->sprites.size(), static_cast<std::size_t>(7));
        QVERIFY(!edekPack->rebootSprite.empty());
        QVERIFY(backend::PackManager::isAnimatedSpriteUrl(
            backend::PackManager::spriteUrlForMood(*edekPack, core::Mood::Happy)
        ));
        QVERIFY(backend::PackManager::isAnimatedSpriteUrl(
            backend::PackManager::spriteUrlForReboot(*edekPack)
        ));

        // Build a valid custom .zip mascot pack with a single top-level folder
        const QString zipPath = stagingDir.filePath(QStringLiteral("doggo.zip"));
        {
            KZip zip(zipPath);
            QVERIFY(zip.open(QIODevice::WriteOnly));
            const QByteArray manifest = R"json({
                "id": "doggo",
                "name": "Good Boy",
                "author": "Tester",
                "pixelArt": true,
                "sprites": {
                    "happy": "happy.svg",
                    "sad": "sad.svg",
                    "reboot": "happy.svg"
                },
                "headlines": {
                    "sad": ["Woof... stale treats!"],
                    "reboot": ["Nap time (restart)!"]
                },
                "quips": {
                    "happy": ["Good human!"],
                    "sad": ["Please run updates..."],
                    "reboot": ["Restart to activate fresh treats."]
                },
                "colors": {
                    "reboot": "#ffe066",
                    "shimmer": "#ff9900",
                    "ripple": "#33dd88"
                },
                "labels": {
                    "title": "Doggo Bowl",
                    "rebootButton": "Take a Nap"
                }
            })json";
            const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\"/>";
            QVERIFY(zip.writeFile(QStringLiteral("doggo/pack.json"), manifest));
            QVERIFY(zip.writeFile(QStringLiteral("doggo/happy.svg"), svg));
            QVERIFY(zip.writeFile(QStringLiteral("doggo/sad.svg"), svg));
            QVERIFY(zip.close());
        }

        const auto imported = manager.importPack(QUrl::fromLocalFile(zipPath));
        QVERIFY2(imported.ok, qPrintable(imported.error));
        QCOMPARE(imported.packId, QStringLiteral("doggo"));

        const auto doggo = manager.findPack(QStringLiteral("doggo"));
        QVERIFY(doggo.has_value());
        QVERIFY(!doggo->isBuiltIn);
        QVERIFY(doggo->pixelArt);
        QCOMPARE(core::resolveHeadline(*doggo, core::Mood::Sad), std::string("Woof... stale treats!"));
        QCOMPARE(core::resolveQuip(*doggo, core::Mood::Sad), std::string("Please run updates..."));
        QCOMPARE(core::resolveRebootHeadline(*doggo), std::string("Nap time (restart)!"));
        QCOMPARE(core::resolveRebootQuip(*doggo), std::string("Restart to activate fresh treats."));
        QCOMPARE(core::resolvePackColor(*doggo, "reboot"), std::string("#ffe066"));
        QCOMPARE(core::resolvePackColor(*doggo, "shimmer"), std::string("#ff9900"));
        QCOMPARE(core::resolvePackLabel(*doggo, "title"), std::string("Doggo Bowl"));
        QCOMPARE(core::resolvePackLabel(*doggo, "rebootButton"), std::string("Take a Nap"));

        // Built-in packs cannot be removed; user packs can
        QVERIFY(!manager.removePack(QStringLiteral("cat")));
        QVERIFY(manager.removePack(QStringLiteral("doggo")));
        QCOMPARE(manager.findPack(QStringLiteral("doggo"))->id, std::string("cat"));

        // Mix-and-match formats with an unsupported format: still installs, but alerts via warnings
        const QString mixedZip = stagingDir.filePath(QStringLiteral("mixed.zip"));
        {
            KZip zip(mixedZip);
            QVERIFY(zip.open(QIODevice::WriteOnly));
            const QByteArray manifest = R"json({
                "id": "mixed-cat",
                "name": "Mixed Format Cat",
                "sprites": {
                    "happy": "happy.svg",
                    "sad": { "file": "sad.png" },
                    "dramatic": "dramatic.exoticfmt"
                }
            })json";
            const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\"/>";
            // Minimal valid 1x1 RGBA PNG
            const QByteArray png = QByteArray::fromBase64(
                "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DwHwAFAAH/iZk9HQAAAABJRU5ErkJggg=="
            );
            QVERIFY(zip.writeFile(QStringLiteral("pack.json"), manifest));
            QVERIFY(zip.writeFile(QStringLiteral("happy.svg"), svg));
            QVERIFY(zip.writeFile(QStringLiteral("sad.png"), png));
            QVERIFY(zip.writeFile(QStringLiteral("dramatic.exoticfmt"), "not a real image"));
            QVERIFY(zip.close());
        }

        const auto mixedImport = manager.importPack(QUrl::fromLocalFile(mixedZip));
        QVERIFY2(mixedImport.ok, qPrintable(mixedImport.error));
        QCOMPARE(mixedImport.packId, QStringLiteral("mixed-cat"));
        QCOMPARE(mixedImport.packName, QStringLiteral("Mixed Format Cat"));
        QCOMPARE(mixedImport.warnings.size(), 1);
        QVERIFY(mixedImport.warnings.first().contains(QStringLiteral("dramatic")));
        QVERIFY(mixedImport.warnings.first().contains(QStringLiteral(".exoticfmt")));
        QVERIFY(mixedImport.warnings.first().contains(QStringLiteral("won't show")));

        const auto mixedPack = manager.findPack(QStringLiteral("mixed-cat"));
        QVERIFY(mixedPack.has_value());
        QCOMPARE(mixedPack->sprites.size(), static_cast<std::size_t>(3));
        QCOMPARE(mixedPack->unsupportedSpriteWarnings.size(), static_cast<std::size_t>(1));
        QVERIFY(!backend::PackManager::isAnimatedSpriteUrl(
            backend::PackManager::spriteUrlForMood(*mixedPack, core::Mood::Sad)
        ));
    }

    void testUpdateListModel() {
        backend::UpdateListModel model;
        QCOMPARE(model.count(), 0);
        core::UpdateEntry entry;
        entry.title = "firefox";
        entry.oldVersion = "134.0-1";
        entry.newVersion = "135.0-1";
        entry.source = core::PackageSource::Pacman;
        model.setEntries({entry});
        QCOMPARE(model.count(), 1);
        const QModelIndex idx = model.index(0, 0);
        QCOMPARE(model.data(idx, static_cast<int>(backend::UpdateListModel::Role::Title)).toString(), QStringLiteral("firefox"));
        QCOMPARE(model.data(idx, static_cast<int>(backend::UpdateListModel::Role::VersionDelta)).toString(), QStringLiteral("134.0-1 → 135.0-1"));

        QSignalSpy changedSpy(&model, &QAbstractItemModel::dataChanged);
        model.applyLiveInstallStates({"firefox"}, {}, {}, true);
        QCOMPARE(changedSpy.count(), 1);
        QCOMPARE(model.data(idx, static_cast<int>(backend::UpdateListModel::Role::InstallState)).toInt(),
                 static_cast<int>(core::PackageInstallState::Downloading));
        model.applyLiveInstallStates({}, {"firefox"}, {}, true);
        QCOMPARE(model.data(idx, static_cast<int>(backend::UpdateListModel::Role::InstallState)).toInt(),
                 static_cast<int>(core::PackageInstallState::Installing));
        model.applyLiveInstallStates({}, {}, {"firefox"}, true);
        QCOMPARE(model.data(idx, static_cast<int>(backend::UpdateListModel::Role::InstallState)).toInt(),
                 static_cast<int>(core::PackageInstallState::Installed));
    }

    void testRebootDetectionAndCacheFilenames() {
        bool isPart = false;
        QCOMPARE(core::parsePacmanCachePackageName("linux-cachyos-eac-7.3.8-1-x86_64.pkg.tar.zst.part", isPart),
                 std::string("linux-cachyos-eac"));
        QVERIFY(isPart);
        QCOMPARE(core::parsePacmanCachePackageName("firefox-135.0-1-x86_64.pkg.tar.zst", isPart),
                 std::string("firefox"));
        QVERIFY(!isPart);
        QVERIFY(core::parsePacmanCachePackageName("firefox-135.0-1-x86_64.pkg.tar.zst.sig", isPart).empty());

        core::PacmanLogState logState;
        const auto chunk = core::parsePacmanLogChunk(
            "[2026-12-13T08:00:00+0000] [ALPM] upgraded linux-cachyos-lts (6.18.66-1 -> 6.18.67-1)\n"
            "[2026-12-13T10:00:00+0000] [ALPM] upgraded systemd (257.1-1 -> 257.2-1)\n"
            "[2026-12-13T10:00:02+0000] [ALPM] upgraded nvidia-open (570.1-1 -> 570.2-1)\n",
            logState
        );
        QCOMPARE(chunk.upgradedPackages.size(), static_cast<std::size_t>(3));

        const std::int64_t bootBeforeUpdate = *core::parsePacmanTimestampUtc("2026-12-13T09:00:00+0000");
        const std::int64_t bootAfterUpdate = *core::parsePacmanTimestampUtc("2026-12-13T11:00:00+0000");

        // Another kernel (lts) updated before boot, running eac modules present -> no reboot if booted after systemd
        const auto clean = core::detectRebootRequired(
            "7.3.8-1-cachyos-eac", true, "linux-cachyos-eac", bootAfterUpdate, logState
        );
        QVERIFY(!clean.required);

        // Running kernel modules missing on disk -> reboot required for Kernel
        const auto missingModules = core::detectRebootRequired(
            "7.3.8-1-cachyos-eac", false, "linux-cachyos-eac", bootAfterUpdate, logState
        );
        QVERIFY(missingModules.required);
        QCOMPARE(missingModules.summary, std::string("Kernel updated"));

        // systemd + nvidia-open upgraded after boot -> reboot required with clear summary
        const auto coreUpdated = core::detectRebootRequired(
            "7.3.8-1-cachyos-eac", true, "linux-cachyos-eac", bootBeforeUpdate, logState
        );
        QVERIFY(coreUpdated.required);
        QCOMPARE(coreUpdated.summary, std::string("systemd & NVIDIA driver updated"));
    }
};

QTEST_GUILESS_MAIN(TestUpdaterCore)
#include "test_updater_core.moc"
