// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/Stack.hpp"
#include "quick/StackListModel.hpp"

#include <QSignalSpy>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;
using fluctus::core::normalizeStorageId;
using fluctus::core::Stack;
using fluctus::quick::StackListModel;

class StacksTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void normalizeStorageId_data() {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::newRow("plain") << "firefox" << "firefox";
        QTest::newRow("desktop suffix") << "firefox.desktop" << "firefox";
        QTest::newRow("case and space") << "  Firefox.Desktop \n" << "firefox";
        QTest::newRow("scheme") << "applications:org.kde.dolphin.desktop" << "org.kde.dolphin";
        QTest::newRow("flatpak") << "org.mozilla.firefox.desktop" << "org.mozilla.firefox";
        QTest::newRow("chromium web app")
            << "chrome-cadlkienfkclaiaibeoongdcgmdikeeg-Default.desktop"
            << "chrome-cadlkienfkclaiaibeoongdcgmdikeeg-default";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("only suffix") << ".desktop" << "";
    }
    void normalizeStorageId() {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QCOMPARE(QString::fromStdString(::normalizeStorageId(input.toStdString())), expected);
    }

    void stackAddRemove() {
        Stack s("id1", "Dev", "folder");
        QVERIFY(s.empty());
        QVERIFY(s.add("firefox.desktop"));
        QVERIFY(s.add("org.kde.konsole.desktop"));
        QVERIFY(s.add("code.desktop", 0)); // insert at front
        QCOMPARE(s.size(), std::size_t{3});
        QCOMPARE(s.apps().front(), std::string("code.desktop"));
        QCOMPARE(s.indexOf("applications:KONSOLE"), -1);
        QCOMPARE(s.indexOf("org.kde.konsole"), 2);
        QVERIFY(s.remove("Firefox"));
        QVERIFY(!s.remove("firefox"));
        QCOMPARE(s.size(), std::size_t{2});
    }

    void stackRejectsDuplicatesAndEmpty() {
        Stack s("id1", "Dev");
        QVERIFY(s.add("firefox.desktop"));
        QVERIFY(!s.add("firefox"));
        QVERIFY(!s.add("  Firefox.desktop "));
        QVERIFY(!s.add("applications:firefox.desktop"));
        QVERIFY(!s.add(""));
        QVERIFY(!s.add("   "));
        QVERIFY(!s.add(".desktop"));
        QCOMPARE(s.size(), std::size_t{1});
    }

    void stackStoresOriginalIdsNotNormalizedKeys() {
        Stack s("id1", "Dev");
        QVERIFY(s.add("  Firefox.Desktop \n"));
        QVERIFY(s.add("applications:Org.KDE.Konsole.desktop"));
        // Only surrounding whitespace is trimmed; case, scheme and suffix are kept as given.
        QCOMPARE(s.apps(), (std::vector<std::string>{"Firefox.Desktop", "applications:Org.KDE.Konsole.desktop"}));
        // The normalized key is used for comparison only.
        QCOMPARE(s.indexOf("firefox"), 0);
        QVERIFY(!s.add("FIREFOX"));
        QVERIFY(s.remove("org.kde.konsole"));
        QCOMPARE(s.apps(), (std::vector<std::string>{"Firefox.Desktop"}));
        // Survives serialization unchanged.
        Stack back;
        QVERIFY(Stack::deserialize(s.serialize(), back));
        QCOMPARE(back.apps(), s.apps());
    }

    void stackAddPositionClamped() {
        Stack s("id1", "Dev");
        QVERIFY(s.add("a"));
        QVERIFY(s.add("b", 99));
        QVERIFY(s.add("c", -5));
        QCOMPARE(s.apps(), (std::vector<std::string>{"a", "b", "c"}));
    }

    void stackMove() {
        Stack s("id1", "Dev");
        for (const char *app : {"a", "b", "c", "d"}) {
            QVERIFY(s.add(app));
        }
        QVERIFY(s.move(0, 2));
        QCOMPARE(s.apps(), (std::vector<std::string>{"b", "c", "a", "d"}));
        QVERIFY(s.move(3, 0));
        QCOMPARE(s.apps(), (std::vector<std::string>{"d", "b", "c", "a"}));
        QVERIFY(s.move(1, 1));
        QVERIFY(!s.move(-1, 0));
        QVERIFY(!s.move(0, 4));
        QCOMPARE(s.apps(), (std::vector<std::string>{"d", "b", "c", "a"}));
    }

    void stackSerializationRoundTrip() {
        Stack s("id-1", "Dev, tools; \"quoted\"", "folder-development");
        QVERIFY(s.add("firefox.desktop"));
        QVERIFY(s.add("org.mozilla.Thunderbird.desktop"));
        QVERIFY(s.add("chrome-abc-Default.desktop"));
        const std::vector<std::string> record = s.serialize();
        QCOMPARE(record.size(), std::size_t{6});
        Stack back;
        QVERIFY(Stack::deserialize(record, back));
        QVERIFY(back == s);
    }

    void stackDeserializeEdgeCases() {
        Stack out("keep", "keep");
        QVERIFY(!Stack::deserialize({}, out));
        QVERIFY(!Stack::deserialize({"  "}, out));
        QCOMPARE(out.id(), std::string("keep")); // untouched on failure

        QVERIFY(Stack::deserialize({"x"}, out)); // id only
        QCOMPARE(out.name(), std::string());
        QVERIFY(out.empty());

        QVERIFY(Stack::deserialize({"x", "N", "i", "a", "", "A.desktop", "b"}, out));
        QCOMPARE(out.apps(), (std::vector<std::string>{"a", "b"})); // empty + duplicate dropped
    }

    void modelRoleNamesCompatibleWithDockLayoutItem() {
        StackListModel model;
        const QHash<int, QByteArray> roles = model.roleNames();
        QSet<QByteArray> names;
        for (const QByteArray &n : roles) {
            names.insert(n);
        }
        // Every role DockLayoutItem reads by name (kUsedRoleNames + identity/launcher roles).
        
const QList<QByteArray> required{
            "IsActive", "IsLauncher", "IsWindow", "IsStartup", "IsDemandingAttention", "IsMinimized",
            "IsMaximized", "IsFullScreen", "IsKeepAbove", "IsKeepBelow", "IsClosable", "IsMinimizable",
            "IsMaximizable", "IsMovable", "IsResizable", "IsFullScreenable", "IsOnAllVirtualDesktops",
            "VirtualDesktops", "Activities", "WinIdList", "IsGroupParent", "ChildCount", "AppId",
            "AppName", "GenericName", "AppPid", "LauncherUrlWithoutIcon", "LauncherUrl", "StorageId",
            "display", "decoration", "IsStack", "StackId", "StackIcon", "StackApps"
};
        for (const QByteArray &n : required) {
            QVERIFY2(names.contains(n), n.constData());
        }
        QCOMPARE(names.size(), roles.size()); // no duplicate names
        QCOMPARE(roles.key("IsStack"), int(StackListModel::IsStackRole));
    }

    void modelRoleValues() {
        StackListModel model;
        const QString id = model.addStack(u"Dev"_s, u"folder"_s);
        QVERIFY(!id.isEmpty());
        QVERIFY(model.addApp(id, u"firefox.desktop"_s));
        const QModelIndex idx = model.index(0);
        auto role = [&](const char *name) { return model.data(idx, model.roleNames().key(name)); };

        QCOMPARE(role("IsStack").toBool(), true);
        QCOMPARE(role("IsLauncher").toBool(), true);
        QCOMPARE(role("IsWindow").toBool(), false);
        QCOMPARE(role("IsStartup").toBool(), false);
        QCOMPARE(role("IsDemandingAttention").toBool(), false);
        QCOMPARE(role("IsGroupParent").toBool(), false);
        QCOMPARE(role("ChildCount").toInt(), 0);
        QCOMPARE(role("display").toString(), u"Dev"_s);
        QCOMPARE(role("AppName").toString(), u"Dev"_s);
        QCOMPARE(role("decoration").toString(), u"folder"_s);
        QCOMPARE(role("StackId").toString(), id);
        QCOMPARE(role("StorageId").toString(), QString(u"stack:"_s + id));
        QCOMPARE(role("StackApps").toStringList(), QStringList{u"firefox.desktop"_s});
        QVERIFY(role("WinIdList").toList().isEmpty());
        QVERIFY(!model.data(model.index(5), Qt::DisplayRole).isValid());
    }

    void modelAddRemoveStacksAndSignals() {
        StackListModel model;
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        QSignalSpy count(&model, &StackListModel::countChanged);

        const QString a = model.addStack(u"A"_s);
        const QString b = model.addStack(u"B"_s);
        QVERIFY(a != b);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(inserted.count(), 2);
        QCOMPARE(count.count(), 2);

        QVERIFY(model.removeStack(a));
        QVERIFY(!model.removeStack(a));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(removed.count(), 1);
        QCOMPARE(model.indexOfStack(b), 0);
        QCOMPARE(model.indexOfStack(a), -1);
    }

    void modelAppsDuplicateRejectionAndMove() {
        StackListModel model;
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        const QString id = model.addStack(u"Dev"_s);
        QVERIFY(model.addApp(id, u"a.desktop"_s));
        QVERIFY(model.addApp(id, u"b.desktop"_s));
        QVERIFY(model.addApp(id, u"c.desktop"_s));
        QCOMPARE(changed.count(), 3);
        QVERIFY(!model.addApp(id, u"A"_s));
        QVERIFY(!model.addApp(id, u""_s));
        QVERIFY(!model.addApp(u"missing"_s, u"x"_s));
        QCOMPARE(changed.count(), 3); // rejections emit nothing

        QVERIFY(model.moveApp(id, 0, 2));
        QCOMPARE(model.appsOf(id), (QStringList{u"b.desktop"_s, u"c.desktop"_s, u"a.desktop"_s}));
        QVERIFY(model.removeApp(id, u"C"_s));
        QVERIFY(!model.removeApp(id, u"c"_s));
        QCOMPARE(model.appsOf(id), (QStringList{u"b.desktop"_s, u"a.desktop"_s}));
    }

    void modelMoveStack() {
        StackListModel model;
        const QString a = model.addStack(u"A"_s);
        const QString b = model.addStack(u"B"_s);
        const QString c = model.addStack(u"C"_s);
        QVERIFY(model.moveStack(0, 2));
        QCOMPARE(model.indexOfStack(b), 0);
        QCOMPARE(model.indexOfStack(c), 1);
        QCOMPARE(model.indexOfStack(a), 2);
        QVERIFY(model.moveStack(2, 0));
        QCOMPARE(model.indexOfStack(a), 0);
        QVERIFY(!model.moveStack(0, 3));
    }

    void modelRenameAndIcon() {
        StackListModel model;
        const QString id = model.addStack(u"Old"_s, u"folder"_s);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QVERIFY(model.renameStack(id, u"New"_s));
        QVERIFY(model.setStackIcon(id, u"star"_s));
        QCOMPARE(changed.count(), 2);
        QVERIFY(model.renameStack(id, u"New"_s)); // no-op, no signal
        QCOMPARE(changed.count(), 2);
        QCOMPARE(model.data(model.index(0), Qt::DisplayRole).toString(), u"New"_s);
        QCOMPARE(model.data(model.index(0), Qt::DecorationRole).toString(), u"star"_s);
        QVERIFY(!model.renameStack(u"nope"_s, u"x"_s));
    }

    void modelSerializationRoundTrip() {
        StackListModel src;
        const QString a = src.addStack(u"Dev, tools"_s, u"folder"_s);
        const QString b = src.addStack(u"Media"_s);
        QVERIFY(src.addApp(a, u"firefox.desktop"_s));
        QVERIFY(src.addApp(a, u"org.mozilla.Thunderbird.desktop"_s));
        QVERIFY(src.addApp(b, u"chrome-abc-Default.desktop"_s));

        const QList<QStringList> records = src.serialize();
        QCOMPARE(records.size(), 2);

        StackListModel dst;
        QSignalSpy reset(&dst, &QAbstractItemModel::modelReset);
        dst.deserialize(records);
        QCOMPARE(reset.count(), 1);
        QCOMPARE(dst.rowCount(), 2);
        QCOMPARE(dst.serialize(), records);
        QCOMPARE(dst.appsOf(a), src.appsOf(a));
        QCOMPARE(dst.data(dst.index(0), Qt::DisplayRole).toString(), u"Dev, tools"_s);
    }

    void modelSnapshotAndLookup() {
        StackListModel model;
        const QString a = model.addStack(u"Dev"_s, u"folder"_s);
        QVERIFY(model.addApp(a, u"firefox.desktop"_s));

        const auto found = model.stackById(a);
        QVERIFY(found.has_value());
        QCOMPARE(found->name(), std::string("Dev"));
        QCOMPARE(found->apps(), (std::vector<std::string>{"firefox.desktop"}));
        QVERIFY(!model.stackById(u"nope"_s).has_value());

        // Snapshots are copies: later mutations do not change them.
        const auto snapshot = model.stacks();
        QVERIFY(model.removeApp(a, u"firefox"_s));
        QCOMPARE(snapshot.front().size(), std::size_t{1});
        QCOMPARE(model.stacks().front().size(), std::size_t{0});
    }

    void modelStackIdAtAndNameOf() {
        StackListModel model;
        const QString a = model.addStack(u"Dev"_s);
        const QString b = model.addStack(u"Play"_s);
        QCOMPARE(model.stackIdAt(0), a);
        QCOMPARE(model.stackIdAt(1), b);
        QCOMPARE(model.stackIdAt(2), QString());
        QCOMPARE(model.stackIdAt(-1), QString());
        QCOMPARE(model.stackNameOf(b), u"Play"_s);
        QCOMPARE(model.stackNameOf(u"nope"_s), QString());
        QVERIFY(model.renameStack(a, u"Work"_s));
        QCOMPARE(model.stackNameOf(a), u"Work"_s);
        QVERIFY(model.removeStack(a));
        QCOMPARE(model.stackIdAt(0), b);
        QCOMPARE(model.stackNameOf(a), QString());
    }

    void modelSetStacksResetsAndSkipsRepeatedIds() {
        StackListModel model;
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        Stack s1("s1", "One");
        Stack dup("s1", "Dup");
        Stack s2("s2", "Two");
        Stack noId("", "Nameless");
        model.setStacks({s1, dup, s2, noId});
        QCOMPARE(reset.count(), 1);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.stackById(u"s1"_s)->name(), std::string("One"));
    }

    void modelSameIdBlockedPerStackOnlyAndRemoveKeepsOthers() {
        StackListModel model;
        const QString a = model.addStack(u"A"_s);
        const QString b = model.addStack(u"B"_s);
        QVERIFY(model.addApp(a, u"firefox.desktop"_s));
        QVERIFY(model.addApp(a, u"org.kde.kate.desktop"_s));
        // Same id, in any normalised form, is refused inside one stack...
        QVERIFY(!model.addApp(a, u"firefox.desktop"_s));
        QVERIFY(!model.addApp(a, u"applications:Firefox"_s));
        // ...but the same app may live in another stack.
        QVERIFY(model.addApp(b, u"firefox.desktop"_s));
        // Removal is per stack and keeps the other apps; a missing app returns false.
        QVERIFY(model.removeApp(a, u"FIREFOX"_s));
        QCOMPARE(model.appsOf(a), (QStringList{u"org.kde.kate.desktop"_s}));
        QCOMPARE(model.appsOf(b), (QStringList{u"firefox.desktop"_s}));
        QVERIFY(!model.removeApp(a, u"firefox"_s));
        QVERIFY(!model.removeApp(u"nope"_s, u"firefox"_s));
    }

    void modelDeserializeSkipsBadRecords() {
        StackListModel model;
        model.deserialize({
            {u"s1"_s, u"One"_s, u"i"_s, u"a"_s, u"A.desktop"_s, u"b"_s},
            {},                      // no id
            {u"s1"_s, u"Dup id"_s, u"i"_s},   // repeated stack id
            {u"s2"_s},                  // id only
        });
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.appsOf(u"s1"_s), (QStringList{u"a"_s, u"b"_s}));
        QCOMPARE(model.data(model.index(1), Qt::DisplayRole).toString(), QString());
    }
};

QTEST_GUILESS_MAIN(StacksTest)
#include "test_stacks.moc"
