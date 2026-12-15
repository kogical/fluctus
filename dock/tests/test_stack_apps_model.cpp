// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackAppsModel.hpp"
#include "quick/StackListModel.hpp"

#include <QIcon>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;
using fluctus::quick::StackAppEntry;
using fluctus::quick::StackAppsModel;
using fluctus::quick::StackListModel;

namespace {
// Stand-in for KService: only "firefox.desktop" and "org.kde.kate.desktop" resolve.
StackAppEntry fakeResolve(const QString &id) {
    if (id == u"firefox.desktop"_s) {
        return {u"Firefox"_s, u"firefox"_s};
    }
    if (id == u"org.kde.kate.desktop"_s) {
        return {u"Kate"_s, u"kate"_s};
    }
    return {id, u"application-x-executable"_s};
}
} // namespace

class StackAppsModelTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void rolesAndValues() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"Dev"_s);
        stacks.addApp(id, u"firefox.desktop"_s);
        stacks.addApp(id, u"org.kde.kate.desktop"_s);
        StackAppsModel model(&stacks, id, fakeResolve);

        const auto names = model.roleNames();
        QCOMPARE(names.value(Qt::DisplayRole), QByteArray("display"));
        QCOMPARE(names.value(Qt::DecorationRole), QByteArray("decoration"));
        QCOMPARE(names.value(StackAppsModel::StorageIdRole), QByteArray("storageId"));

        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(0), Qt::DisplayRole).toString(), u"Firefox"_s);
        QCOMPARE(model.data(model.index(0), Qt::DecorationRole).toString(), u"firefox"_s);
        QCOMPARE(model.data(model.index(1), StackAppsModel::StorageIdRole).toString(), u"org.kde.kate.desktop"_s);
        QVERIFY(!model.data(model.index(5), Qt::DisplayRole).isValid());
        QCOMPARE(model.storageIdAt(1), u"org.kde.kate.desktop"_s);
        QCOMPARE(model.storageIdAt(2), QString());
        QCOMPARE(model.storageIdAt(-1), QString());
    }

    void unresolvedIdIsKeptWithPlaceholder() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"Web"_s);
        stacks.addApp(id, u"chrome-abc-Default.desktop"_s);
        StackAppsModel model(&stacks, id, fakeResolve);
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), Qt::DisplayRole).toString(), u"chrome-abc-Default.desktop"_s);
        QCOMPARE(model.data(model.index(0), Qt::DecorationRole).toString(), u"application-x-executable"_s);
        // The stored id is verbatim, never rewritten by resolution.
        QCOMPARE(model.data(model.index(0), StackAppsModel::StorageIdRole).toString(), u"chrome-abc-Default.desktop"_s);
    }

    void emptyNameFallsBackToId() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"X"_s);
        stacks.addApp(id, u"thing.desktop"_s);
        StackAppsModel model(&stacks, id, [](const QString &) { return StackAppEntry{}; });
        QCOMPARE(model.data(model.index(0), Qt::DisplayRole).toString(), u"thing.desktop"_s);
    }

    void followsAddAndRemove() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"Dev"_s);
        const QString other = stacks.addStack(u"Other"_s);
        StackAppsModel model(&stacks, id, fakeResolve);
        QSignalSpy count(&model, &StackAppsModel::countChanged);
        QCOMPARE(model.rowCount(), 0);

        stacks.addApp(id, u"firefox.desktop"_s);
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(count.count(), 1);

        stacks.addApp(other, u"org.kde.kate.desktop"_s); // another stack: no visible change
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(count.count(), 1);

        stacks.removeApp(id, u"Firefox"_s);
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(count.count(), 2);
    }

    void survivesRowChangesAndEmptiesWhenStackIsRemoved() {
        StackListModel stacks;
        const QString a = stacks.addStack(u"A"_s);
        const QString b = stacks.addStack(u"B"_s);
        stacks.addApp(b, u"firefox.desktop"_s);
        StackAppsModel model(&stacks, b, fakeResolve);
        QCOMPARE(model.rowCount(), 1);

        QVERIFY(stacks.removeStack(a)); // B changes row; its apps stay
        QCOMPARE(model.rowCount(), 1);

        QVERIFY(stacks.removeStack(b));
        QCOMPARE(model.rowCount(), 0);
    }

    void reorderIsAMoveNotAReset() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"A"_s);
        for (const auto &app : {u"a"_s, u"b"_s, u"c"_s, u"d"_s}) {
            stacks.addApp(id, app);
        }
        StackAppsModel model(&stacks, id, fakeResolve);
        QSignalSpy moved(&model, &QAbstractItemModel::rowsMoved);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);

        QVERIFY(stacks.moveApp(id, 0, 2)); // a b c d -> b c a d
        QVERIFY(stacks.moveApp(id, 3, 0)); // -> d b c a
        QCOMPARE(moved.count(), 2);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(model.storageIdAt(0), u"d"_s);
        QCOMPARE(model.storageIdAt(3), u"a"_s);

        QVERIFY(stacks.removeApp(id, u"b"_s)); // not a move: reset
        QCOMPARE(reset.count(), 1);
    }

    void refreshReResolvesWithoutResetWhenNothingChanged() {
        StackListModel stacks;
        const QString id = stacks.addStack(u"Dev"_s);
        stacks.addApp(id, u"firefox.desktop"_s);
        bool installed = false;
        StackAppsModel model(&stacks, id, [&](const QString &appId) {
            return installed ? StackAppEntry{u"Firefox"_s, u"firefox"_s} : StackAppEntry{appId, u"application-x-executable"_s};
        });
        QCOMPARE(model.data(model.index(0), Qt::DecorationRole).toString(), u"application-x-executable"_s);

        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        model.refresh();
        QCOMPARE(reset.count(), 0); // nothing changed

        installed = true; // the service database now knows the app
        model.refresh();
        QCOMPARE(reset.count(), 1);
        QCOMPARE(model.data(model.index(0), Qt::DecorationRole).toString(), u"firefox"_s);
    }

    void decorationIsTheThemeIconWhenTheResolverSuppliesOne() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(u"icon.png"_s);
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(file));

        StackListModel stacks;
        const QString id = stacks.addStack(u"Dev"_s);
        stacks.addApp(id, u"firefox.desktop"_s);
        stacks.addApp(id, u"org.kde.kate.desktop"_s);
        StackAppsModel model(&stacks, id, [&](const QString &appId) {
            // Only the first app has a theme icon; the other keeps its plain name.
            return appId == u"firefox.desktop"_s ? StackAppEntry{u"Firefox"_s, u"firefox"_s, QIcon(file)}
                                                 : StackAppEntry{u"Kate"_s, u"kate"_s};
        });

        const QVariant first = model.data(model.index(0), Qt::DecorationRole);
        QVERIFY(first.canConvert<QIcon>());
        QVERIFY(first.userType() == qMetaTypeId<QIcon>());
        QVERIFY(!first.value<QIcon>().isNull());
        QCOMPARE(model.data(model.index(1), Qt::DecorationRole).toString(), u"kate"_s);
    }

    void unknownStackIsEmpty() {
        StackListModel stacks;
        StackAppsModel model(&stacks, u"nope"_s, fakeResolve);
        QCOMPARE(model.rowCount(), 0);
    }
};

QTEST_GUILESS_MAIN(StackAppsModelTest)
#include "test_stack_apps_model.moc"
