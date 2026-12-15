// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/Stack.hpp"
#include "quick/StackListModel.hpp"
#include "storage/KConfigStackStore.hpp"

#include <KConfig>
#include <KConfigGroup>
#include <QDir>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using fluctus::core::Stack;
using fluctus::quick::StackListModel;
using fluctus::storage::KConfigStackStore;

class StackStoreTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() {
        // Safety net: anything that falls back to a default location lands in ~/.qttest, never
        // in the real config. The tests below pass explicit temp paths anyway.
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
    }

    void init() {
        m_path = m_dir.filePath(QStringLiteral("fluctus-stacksrc"));
        QFile::remove(m_path);
    }

    void defaultPathIsInTestLocation() {
        const QString path = KConfigStackStore::defaultFilePath();
        QVERIFY(path.endsWith(QStringLiteral("/fluctus-stacksrc")));
        QVERIFY2(path.contains(QStringLiteral(".qttest")), qPrintable(path));
        QCOMPARE(KConfigStackStore().filePath(), path);
    }

    void missingFileIsEmpty() {
        KConfigStackStore store(m_path);
        QVERIFY(store.load().empty());
    }

    void roundTripKeepsOrderAndApps() {
        Stack a("aaaa", "Dev", "folder");
        a.add("org.kde.kate.desktop");
        a.add("firefox.desktop");
        a.add("org.kde.dolphin");
        Stack b("bbbb", "Games", "applications-games");
        b.add("steam");

        KConfigStackStore store(m_path);
        QVERIFY(store.save({b, a}));

        KConfigStackStore reopened(m_path);
        const auto loaded = reopened.load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0], b);
        QCOMPARE(loaded[1], a);
        QCOMPARE(loaded[1].apps().at(2), std::string("org.kde.dolphin"));
    }

    void emptyStackRoundTrips() {
        KConfigStackStore store(m_path);
        QVERIFY(store.save({Stack("cccc", "Empty", "")}));
        const auto loaded = store.load();
        QCOMPARE(loaded.size(), std::size_t{1});
        QVERIFY(loaded[0].empty());
        QCOMPARE(loaded[0].name(), std::string("Empty"));
    }

    void duplicateAppsInFileAreDropped() {
        {
            KConfig raw(m_path, KConfig::SimpleConfig);
            KConfigGroup g = raw.group(QStringLiteral("Stack-dddd"));
            g.writeEntry("Name", QStringLiteral("Dup"));
            g.writeEntry("Apps", QStringList{QStringLiteral("Firefox.desktop"),
                                             QStringLiteral("firefox"),
                                             QStringLiteral("")});
            QVERIFY(raw.sync());
        }
        const auto loaded = KConfigStackStore(m_path).load();
        QCOMPARE(loaded.size(), std::size_t{1});
        QCOMPARE(loaded[0].size(), std::size_t{1});
    }

    void savingFewerStacksKeepsOrphans() {
        Stack a("aaaa", "A", "");
        a.add("one");
        Stack b("bbbb", "B", "");
        b.add("two");

        KConfigStackStore store(m_path);
        QVERIFY(store.save({a, b}));
        QVERIFY(store.save({a})); // b was unpinned

        const auto loaded = store.load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0], a);   // ordered stacks first
        QCOMPARE(loaded[1], b);   // orphan appended, data intact
    }

    void orderFollowsLastSave() {
        Stack a("aaaa", "A", "");
        Stack b("bbbb", "B", "");
        KConfigStackStore store(m_path);
        QVERIFY(store.save({a, b}));
        QVERIFY(store.save({b, a}));
        const auto loaded = store.load();
        QCOMPARE(loaded[0].id(), std::string("bbbb"));
        QCOMPARE(loaded[1].id(), std::string("aaaa"));
    }

    void unknownKeysArePreserved() {
        Stack a("aaaa", "A", "");
        KConfigStackStore store(m_path);
        QVERIFY(store.save({a}));
        {
            KConfig raw(m_path, KConfig::SimpleConfig);
            raw.group(QStringLiteral("Stack-aaaa")).writeEntry("FutureKey", QStringLiteral("keep"));
            QVERIFY(raw.sync());
        }
        a.setName("Renamed");
        QVERIFY(store.save({a}));
        KConfig raw(m_path, KConfig::SimpleConfig);
        QCOMPARE(raw.group(QStringLiteral("Stack-aaaa")).readEntry("FutureKey", QString()),
                 QStringLiteral("keep"));
        QCOMPARE(store.load().front().name(), std::string("Renamed"));
    }

    void modelMutationsPersistThroughStore() {
        KConfigStackStore store(m_path);
        StackListModel model;
        const QString id = model.addStack(QStringLiteral("Dev"), QStringLiteral("folder"));
        QVERIFY(model.addApp(id, QStringLiteral("firefox.desktop")));
        QVERIFY(model.addApp(id, QStringLiteral("org.kde.kate.desktop")));
        QVERIFY(store.save(model.stacks()));

        StackListModel reloaded;
        reloaded.setStacks(store.load());
        QCOMPARE(reloaded.appsOf(id),
                 (QStringList{QStringLiteral("firefox.desktop"), QStringLiteral("org.kde.kate.desktop")}));

        // Remove, save again, reload: the removal persists, the other app stays.
        QVERIFY(reloaded.removeApp(id, QStringLiteral("Firefox")));
        QVERIFY(store.save(reloaded.stacks()));
        reloaded.setStacks(store.load());
        QCOMPARE(reloaded.appsOf(id), (QStringList{QStringLiteral("org.kde.kate.desktop")}));

        // Add after reload persists too, and a refused duplicate changes nothing.
        QVERIFY(reloaded.addApp(id, QStringLiteral("org.kde.dolphin.desktop")));
        QVERIFY(!reloaded.addApp(id, QStringLiteral("org.kde.dolphin")));
        QVERIFY(store.save(reloaded.stacks()));
        reloaded.setStacks(store.load());
        QCOMPARE(reloaded.appsOf(id),
                 (QStringList{QStringLiteral("org.kde.kate.desktop"), QStringLiteral("org.kde.dolphin.desktop")}));
    }

    void orphanSurvivesWhenModelDropsStack() {
        KConfigStackStore store(m_path);
        StackListModel model;
        const QString keep = model.addStack(QStringLiteral("Keep"));
        const QString gone = model.addStack(QStringLiteral("Gone"));
        QVERIFY(model.addApp(gone, QStringLiteral("firefox.desktop")));
        QVERIFY(store.save(model.stacks()));

        // The model no longer lists "Gone" (unpinned): saving must not delete its entry.
        QVERIFY(model.removeStack(gone));
        QVERIFY(store.save(model.stacks()));

        StackListModel reloaded;
        reloaded.setStacks(store.load());
        QCOMPARE(reloaded.rowCount(), 2);
        QCOMPARE(reloaded.appsOf(gone), (QStringList{QStringLiteral("firefox.desktop")}));
        QVERIFY(reloaded.indexOfStack(keep) >= 0);
    }

    void writesOnlyToTheGivenFile() {
        KConfigStackStore store(m_path);
        QVERIFY(store.save({Stack("aaaa", "A", "")}));
        QVERIFY(QFile::exists(m_path));
        QVERIFY(!QFile::exists(KConfigStackStore::defaultFilePath()));
    }

private:
    QTemporaryDir m_dir;
    QString m_path;
};

QTEST_GUILESS_MAIN(StackStoreTest)
#include "test_stack_store.moc"
