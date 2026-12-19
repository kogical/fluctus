// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/Stack.hpp"
#include "quick/StackListModel.hpp"
#include "storage/JsonStackStore.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest/QtTest>

using fluctus::core::Stack;
using fluctus::quick::StackListModel;
using fluctus::storage::JsonStackStore;

namespace {
/// Stands in for the applet's config entry.
struct Blob {
    QString text;
    int writes{0};
    bool failWrites{false};

    JsonStackStore store() {
        return JsonStackStore(
            [this] { return text; },
            [this](const QString &value) {
                if (failWrites) {
                    return false;
                }
                text = value;
                ++writes;
                return true;
            });
    }
};

QJsonArray parsed(const QString &text) {
    return QJsonDocument::fromJson(text.toUtf8()).array();
}
} // namespace

class StackStoreTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void emptyAndBlankAreEmptyLists() {
        Blob blob;
        auto store = blob.store();
        QVERIFY(store.load().empty());
        blob.text = QStringLiteral("  \n");
        QVERIFY(store.load().empty());
        blob.text = QStringLiteral("[]");
        QVERIFY(store.load().empty());
        // A blank blob is not malformed: saving works.
        blob.text.clear();
        QVERIFY(store.save({Stack("aaaa", "A", "")}));
        QCOMPARE(store.load().size(), std::size_t{1});
    }

    void roundTripKeepsOrderAndApps() {
        Stack a("aaaa", "Dev", "folder");
        a.add("org.kde.kate.desktop");
        a.add("firefox.desktop");
        a.add("org.kde.dolphin");
        Stack b("bbbb", "Games", "applications-games");
        b.add("steam");

        Blob blob;
        auto store = blob.store();
        QVERIFY(store.save({b, a}));

        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0], b);
        QCOMPARE(loaded[1], a);
        QCOMPARE(loaded[1].apps().at(0), std::string("org.kde.kate.desktop"));
        QCOMPARE(loaded[1].apps().at(1), std::string("firefox.desktop"));
        QCOMPARE(loaded[1].apps().at(2), std::string("org.kde.dolphin"));
    }

    void storedFormatIsAnArrayOfObjects() {
        Blob blob;
        Stack a("aaaa", "Dev", "folder");
        a.add("firefox.desktop");
        QVERIFY(blob.store().save({a}));
        const QJsonArray array = parsed(blob.text);
        QCOMPARE(array.size(), 1);
        const QJsonObject o = array.at(0).toObject();
        QCOMPARE(o.value(QLatin1StringView("id")).toString(), QStringLiteral("aaaa"));
        QCOMPARE(o.value(QLatin1StringView("name")).toString(), QStringLiteral("Dev"));
        QCOMPARE(o.value(QLatin1StringView("icon")).toString(), QStringLiteral("folder"));
        QCOMPARE(o.value(QLatin1StringView("apps")).toArray().at(0).toString(),
                 QStringLiteral("firefox.desktop"));
    }

    void emptyStackRoundTrips() {
        Blob blob;
        QVERIFY(blob.store().save({Stack("cccc", "Empty", "")}));
        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{1});
        QVERIFY(loaded[0].empty());
        QCOMPARE(loaded[0].name(), std::string("Empty"));
    }

    void optionsRoundTripAndOnlySetKeysAreStored() {
        Stack a("aaaa", "Dev", "folder");
        fluctus::core::StackOptions options;
        options.iconSize = 1;
        options.openDurationMs = 0;
        a.setOptions(options);
        Blob blob;
        QVERIFY(blob.store().save({a, Stack("bbbb", "Plain", "")}));

        const QJsonArray array = parsed(blob.text);
        const QJsonObject stored = array.at(0).toObject().value(QLatin1StringView("options")).toObject();
        QCOMPARE(stored.keys(), (QStringList{QStringLiteral("iconSize"), QStringLiteral("openDurationMs")}));
        QVERIFY(!array.at(1).toObject().contains(QLatin1StringView("options")));

        const auto loaded = blob.store().load();
        QCOMPARE(loaded.at(0).options(), options);
        QCOMPARE(loaded.at(1).options(), fluctus::core::StackOptions{});
    }

    void unicodeAndPunctuationSurvive() {
        Blob blob;
        Stack a("aaaa", QByteArray("Spiele \xC3\xA4\"\\\n'").toStdString(), "folder");
        a.add("app with spaces,and;commas.desktop");
        QVERIFY(blob.store().save({a}));
        QCOMPARE(blob.store().load().front(), a);
    }

    void duplicateAppsInStoredDataAreDropped() {
        Blob blob;
        blob.text = QStringLiteral(
            R"([{"id":"dddd","name":"Dup","apps":["Firefox.desktop","firefox","","  ","other"]}])");
        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{1});
        QCOMPARE(loaded[0].size(), std::size_t{2});
        QCOMPARE(loaded[0].apps().at(0), std::string("Firefox.desktop"));
    }

    void repeatedStackIdsKeepTheFirst() {
        Blob blob;
        blob.text = QStringLiteral(
            R"([{"id":"aaaa","name":"First","apps":["one"]},{"id":"bbbb","name":"B"},)"
            R"({"id":"aaaa","name":"Second","apps":["two"]}])");
        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0].name(), std::string("First"));
        QCOMPARE(loaded[0].apps().at(0), std::string("one"));
        QCOMPARE(loaded[1].id(), std::string("bbbb"));
    }

    void repeatedIdsInSaveKeepTheFirst() {
        Blob blob;
        QVERIFY(blob.store().save({Stack("aaaa", "First", ""), Stack("aaaa", "Second", "")}));
        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{1});
        QCOMPARE(loaded[0].name(), std::string("First"));
    }

    void savingFewerStacksKeepsOrphans() {
        Stack a("aaaa", "A", "");
        a.add("one");
        Stack b("bbbb", "B", "");
        b.add("two");

        Blob blob;
        auto store = blob.store();
        QVERIFY(store.save({a, b}));
        QVERIFY(store.save({a})); // b was unpinned

        const auto loaded = store.load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0], a); // listed stacks first
        QCOMPARE(loaded[1], b); // orphan after them, data intact
    }

    void orderFollowsLastSave() {
        Stack a("aaaa", "A", "");
        Stack b("bbbb", "B", "");
        Blob blob;
        auto store = blob.store();
        QVERIFY(store.save({a, b}));
        QVERIFY(store.save({b, a}));
        const auto loaded = store.load();
        QCOMPARE(loaded[0].id(), std::string("bbbb"));
        QCOMPARE(loaded[1].id(), std::string("aaaa"));
    }

    void unknownKeysArePreserved() {
        Blob blob;
        blob.text = QStringLiteral(R"([{"id":"aaaa","name":"A","future":{"x":1}},"stray",{"noid":true}])");
        Stack a("aaaa", "Renamed", "");
        QVERIFY(blob.store().save({a}));
        const QJsonArray array = parsed(blob.text);
        QCOMPARE(array.at(0).toObject().value(QLatin1StringView("name")).toString(), QStringLiteral("Renamed"));
        QCOMPARE(array.at(0).toObject()
                     .value(QLatin1StringView("future")).toObject()
                     .value(QLatin1StringView("x")).toInt(),
                 1);
        // Entries that are not ours stay too.
        QCOMPARE(array.size(), 3);
        QCOMPARE(array.at(1).toString(), QStringLiteral("stray"));
        QVERIFY(array.at(2).toObject().value(QLatin1StringView("noid")).toBool());
        QCOMPARE(blob.store().load().size(), std::size_t{1});
    }

    void malformedJsonLoadsEmptyWithoutCrashing() {
        const QStringList bad{
            QStringLiteral("not json"),
            QStringLiteral("{\"id\":\"aaaa\"}"),
            QStringLiteral("[{\"id\":\"aaaa\""),
            QStringLiteral("null"),
            QStringLiteral("42"),
            QStringLiteral("\"text\""),
        };
        for (const QString &text : bad) {
            Blob blob;
            blob.text = text;
            QVERIFY2(blob.store().load().empty(), qPrintable(text));
        }
    }

    void wellFormedArrayWithJunkElementsLoadsWhatItCan() {
        Blob blob;
        blob.text = QStringLiteral(
            R"([1,null,"x",[],{"id":5},{"id":""},{"name":"no id"},)"
            R"({"id":"aaaa","name":7,"icon":[],"apps":"nope"},)"
            R"({"id":"bbbb","apps":[1,null,"ok",{}]}])");
        const auto loaded = blob.store().load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0].id(), std::string("aaaa"));
        QCOMPARE(loaded[0].name(), std::string());
        QVERIFY(loaded[0].empty());
        QCOMPARE(loaded[1].size(), std::size_t{1});
        QCOMPARE(loaded[1].apps().at(0), std::string("ok"));
    }

    void saveNeverOverwritesAMalformedBlob() {
        Blob blob;
        blob.text = QStringLiteral("[{\"id\":\"aaaa\",\"name\":\"precious\"");
        const QString before = blob.text;
        auto store = blob.store();
        QVERIFY(!store.save({Stack("bbbb", "B", "")}));
        QVERIFY(!store.remove("aaaa"));
        QCOMPARE(blob.text, before);
        QCOMPARE(blob.writes, 0);
    }

    void failedWriteIsReported() {
        Blob blob;
        blob.failWrites = true;
        QVERIFY(!blob.store().save({Stack("aaaa", "A", "")}));
        QVERIFY(blob.text.isEmpty());
    }

    void unchangedSaveDoesNotWrite() {
        Blob blob;
        auto store = blob.store();
        const std::vector<Stack> stacks{Stack("aaaa", "A", "folder")};
        QVERIFY(store.save(stacks));
        QCOMPARE(blob.writes, 1);
        QVERIFY(store.save(stacks));
        QCOMPARE(blob.writes, 1);
    }

    void removeDeletesOnlyThatStack() {
        Blob blob;
        auto store = blob.store();
        QVERIFY(store.save({Stack("aaaa", "A", ""), Stack("bbbb", "B", ""), Stack("cccc", "C", "")}));
        QVERIFY(store.remove("bbbb"));
        const auto loaded = store.load();
        QCOMPARE(loaded.size(), std::size_t{2});
        QCOMPARE(loaded[0].id(), std::string("aaaa"));
        QCOMPARE(loaded[1].id(), std::string("cccc"));
        // An unknown id is already gone: success, nothing written.
        const int writes = blob.writes;
        QVERIFY(store.remove("zzzz"));
        QVERIFY(store.remove(""));
        QCOMPARE(blob.writes, writes);
    }

    void modelMutationsPersistThroughStore() {
        Blob blob;
        auto store = blob.store();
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
        Blob blob;
        auto store = blob.store();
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

    void twoDocksDoNotShareStacks() {
        Blob dockOne;
        Blob dockTwo;
        QVERIFY(dockOne.store().save({Stack("aaaa", "Only in one", "")}));
        QVERIFY(dockTwo.store().load().empty());
        QVERIFY(dockTwo.store().save({Stack("bbbb", "Only in two", "")}));
        QCOMPARE(dockOne.store().load().size(), std::size_t{1});
        QCOMPARE(dockOne.store().load()[0].id(), std::string("aaaa"));
    }
};

QTEST_GUILESS_MAIN(StackStoreTest)
#include "test_stack_store.moc"
