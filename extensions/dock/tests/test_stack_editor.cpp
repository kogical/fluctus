// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/StackStore.hpp"
#include "quick/StackEditor.hpp"
#include "quick/StackListModel.hpp"

#include <QSignalSpy>
#include <QtTest>

#include <algorithm>

using fluctus::core::Stack;
using fluctus::quick::StackEditor;
using fluctus::quick::StackListModel;

namespace {

/// In-memory store with the upsert/remove contract of the real one, plus switches to make it fail.
class FakeStore : public fluctus::core::StackStore {
public:
    std::vector<Stack> data;
    bool failSave = false;
    bool failRemove = false;
    int saves = 0;
    int removes = 0;

    std::vector<Stack> load() override { return data; }

    bool save(const std::vector<Stack> &stacks) override {
        if (failSave) {
            return false;
        }
        ++saves;
        for (const Stack &incoming : stacks) {
            auto it = std::ranges::find(data, incoming.id(), &Stack::id);
            if (it == data.end()) {
                data.push_back(incoming);
            } else {
                *it = incoming;
            }
        }
        return true;
    }

    bool remove(const std::string &id) override {
        ++removes;
        if (failRemove) {
            return false;
        }
        std::erase_if(data, [&](const Stack &s) { return s.id() == id; });
        return true;
    }

    const Stack *find(const QString &id) const {
        auto it = std::ranges::find(data, id.toStdString(), &Stack::id);
        return it == data.end() ? nullptr : &*it;
    }
};

QStringList appsOf(const FakeStore &store, const QString &id) {
    QStringList out;
    if (const Stack *s = store.find(id)) {
        for (const std::string &a : s->apps()) {
            out.append(QString::fromStdString(a));
        }
    }
    return out;
}

} // namespace

class StackEditorTest : public QObject {
    Q_OBJECT

    StackListModel model;
    FakeStore store;
    StackEditor *editor = nullptr;

private Q_SLOTS:
    void init() {
        model.setStacks({});
        store = FakeStore{};
        delete editor;
        editor = new StackEditor(&model, &store, this);
    }

    void createTrimsSavesAndRequestsPin() {
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        const QString id = editor->createStack(QStringLiteral("  Work  "), QStringLiteral("folder"));
        QVERIFY(!id.isEmpty());
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(pin.count(), 1);
        QCOMPARE(pin.first().first().toString(), id);
        const Stack *saved = store.find(id);
        QVERIFY(saved);
        QCOMPARE(saved->name(), std::string("Work"));
        QCOMPARE(saved->iconName(), std::string("folder"));
    }

    void createRejectsBlankName() {
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        QVERIFY(editor->createStack(QStringLiteral("   ")).isEmpty());
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(store.saves, 0);
        QCOMPARE(pin.count(), 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void createRollsBackWhenSaveFails() {
        store.failSave = true;
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        QVERIFY(editor->createStack(QStringLiteral("Work")).isEmpty());
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(pin.count(), 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void renameAndIcon() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        QVERIFY(editor->renameStack(id, QStringLiteral(" Play ")));
        QVERIFY(editor->setStackIcon(id, QStringLiteral("applications-games")));
        QCOMPARE(store.find(id)->name(), std::string("Play"));
        QCOMPARE(store.find(id)->iconName(), std::string("applications-games"));
        QCOMPARE(model.stackById(id)->name(), std::string("Play"));
    }

    void renameRejectsBlankAndUnknown() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        QVERIFY(!editor->renameStack(id, QStringLiteral("  ")));
        QVERIFY(!editor->renameStack(QStringLiteral("nope"), QStringLiteral("x")));
        QCOMPARE(model.stackById(id)->name(), std::string("Work"));
    }

    void stackOptionsSetResetAndRejectUnknown() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        QVERIFY(editor->setStackOption(id, QStringLiteral("columns"), 4));
        QCOMPARE(store.find(id)->options().columns, 4);
        QVERIFY(editor->setStackOption(id, QStringLiteral("columns"), -1));
        QCOMPARE(store.find(id)->options().columns, -1);
        QVERIFY(!editor->setStackOption(id, QStringLiteral("bogus"), 1));
        QVERIFY(!editor->setStackOption(QStringLiteral("nope"), QStringLiteral("columns"), 1));
    }

    void stackOptionRollsBackWhenSaveFails() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        store.failSave = true;
        QVERIFY(!editor->setStackOption(id, QStringLiteral("iconSize"), 3));
        QCOMPARE(model.stackById(id)->options().iconSize, -1);
    }

    void renameAndIconRollBackWhenSaveFails() {
        const QString id = editor->createStack(QStringLiteral("Work"), QStringLiteral("a"));
        store.failSave = true;
        QVERIFY(!editor->renameStack(id, QStringLiteral("Play")));
        QVERIFY(!editor->setStackIcon(id, QStringLiteral("b")));
        QCOMPARE(model.stackById(id)->name(), std::string("Work"));
        QCOMPARE(model.stackById(id)->iconName(), std::string("a"));
    }

    void addAppsDedupesByNormalisedId() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        const QStringList added = editor->addApps(
            id, {QStringLiteral("firefox.desktop"), QStringLiteral("Firefox"), QString(), QStringLiteral("kate.desktop")});
        QCOMPARE(added, (QStringList{QStringLiteral("firefox.desktop"), QStringLiteral("kate.desktop")}));
        QCOMPARE(appsOf(store, id), added);
        QVERIFY(editor->addApps(id, {QStringLiteral("FIREFOX.desktop")}).isEmpty());
    }

    void addAppsToUnknownStackDoesNothing() {
        QVERIFY(editor->addApps(QStringLiteral("nope"), {QStringLiteral("a.desktop")}).isEmpty());
        QCOMPARE(store.saves, 0);
    }

    void addAppsRollsBackWhenSaveFails() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        store.failSave = true;
        QVERIFY(editor->addApps(id, {QStringLiteral("a.desktop")}).isEmpty());
        QVERIFY(model.appsOf(id).isEmpty());
    }

    void removeAppKeepsTheRest() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        editor->addApps(id, {QStringLiteral("a.desktop"), QStringLiteral("b.desktop"), QStringLiteral("c.desktop")});
        QVERIFY(editor->removeApp(id, QStringLiteral("B.desktop")));
        QCOMPARE(appsOf(store, id), (QStringList{QStringLiteral("a.desktop"), QStringLiteral("c.desktop")}));
        QVERIFY(!editor->removeApp(id, QStringLiteral("zzz.desktop")));
    }

    void removeAppRestoresPositionWhenSaveFails() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        editor->addApps(id, {QStringLiteral("a.desktop"), QStringLiteral("b.desktop"), QStringLiteral("c.desktop")});
        store.failSave = true;
        QVERIFY(!editor->removeApp(id, QStringLiteral("b.desktop")));
        QCOMPARE(model.appsOf(id),
                 (QStringList{QStringLiteral("a.desktop"), QStringLiteral("b.desktop"), QStringLiteral("c.desktop")}));
    }

    void moveAppByStorageId() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        editor->addApps(id, {QStringLiteral("a.desktop"), QStringLiteral("b.desktop"), QStringLiteral("c.desktop")});
        QVERIFY(editor->moveApp(id, QStringLiteral("c.desktop"), 0));
        QCOMPARE(appsOf(store, id),
                 (QStringList{QStringLiteral("c.desktop"), QStringLiteral("a.desktop"), QStringLiteral("b.desktop")}));
        QVERIFY(editor->moveApp(id, QStringLiteral("c.desktop"), 99)); // clamped to the end
        QCOMPARE(appsOf(store, id).last(), QStringLiteral("c.desktop"));
        QVERIFY(editor->moveApp(id, QStringLiteral("a.desktop"), -5)); // clamped to the start
        QCOMPARE(appsOf(store, id).first(), QStringLiteral("a.desktop"));
        QVERIFY(!editor->moveApp(id, QStringLiteral("zzz.desktop"), 0));
    }

    void moveAppFollowsTheAppAfterAConcurrentChange() {
        // The page decided to move "c" when it was at row 2; a drag-in then removed "a" ahead of it.
        const QString id = editor->createStack(QStringLiteral("Work"));
        editor->addApps(id, {QStringLiteral("a.desktop"), QStringLiteral("b.desktop"), QStringLiteral("c.desktop")});
        model.removeApp(id, QStringLiteral("a.desktop")); // a change made behind the editor's back
        QVERIFY(editor->moveApp(id, QStringLiteral("c.desktop"), 0));
        QCOMPARE(model.appsOf(id), (QStringList{QStringLiteral("c.desktop"), QStringLiteral("b.desktop")}));
    }

    void moveAppRestoresOrderWhenSaveFails() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        editor->addApps(id, {QStringLiteral("a.desktop"), QStringLiteral("b.desktop")});
        store.failSave = true;
        QVERIFY(!editor->moveApp(id, QStringLiteral("b.desktop"), 0));
        QCOMPARE(model.appsOf(id), (QStringList{QStringLiteral("a.desktop"), QStringLiteral("b.desktop")}));
    }

    void deleteRemovesFromStoreThenUnpins() {
        const QString keep = editor->createStack(QStringLiteral("Keep"));
        const QString id = editor->createStack(QStringLiteral("Drop"));
        QSignalSpy unpin(editor, &StackEditor::unpinRequested);
        QVERIFY(editor->deleteStack(id));
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(!store.find(id));
        QVERIFY(store.find(keep));
        QCOMPARE(unpin.count(), 1);
        QCOMPARE(unpin.first().first().toString(), id);
    }

    void deleteKeepsOrphansOfOtherStacks() {
        Stack orphan("11111111-1111-4111-8111-111111111111", "Orphan");
        store.data.push_back(orphan);
        const QString id = editor->createStack(QStringLiteral("Drop"));
        QVERIFY(editor->deleteStack(id));
        QVERIFY(store.find(QString::fromStdString(orphan.id())));
    }

    void deleteFailureChangesNothing() {
        const QString id = editor->createStack(QStringLiteral("Drop"));
        editor->addApps(id, {QStringLiteral("a.desktop")});
        store.failRemove = true;
        QSignalSpy unpin(editor, &StackEditor::unpinRequested);
        QVERIFY(!editor->deleteStack(id));
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(store.find(id));
        QCOMPARE(unpin.count(), 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void requestPinEmitsForKnownStacksOnly() {
        const QString id = editor->createStack(QStringLiteral("Work"));
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        QVERIFY(editor->requestPin(id));
        QCOMPARE(pin.count(), 1);
        QCOMPARE(pin.first().first().toString(), id);
        QVERIFY(!editor->requestPin(QStringLiteral("nope")));
        QCOMPARE(pin.count(), 1);
        QCOMPARE(store.saves, 1); // pinning never rewrites the stacks
    }

    void deleteUnknownStackFails() {
        QSignalSpy unpin(editor, &StackEditor::unpinRequested);
        QVERIFY(!editor->deleteStack(QStringLiteral("nope")));
        QCOMPARE(store.removes, 0);
        QCOMPARE(unpin.count(), 0);
    }

    // ---- Reviewer-written tests for createStackFromApps (Dan + Claude). The code must make
    // these pass; do not edit them to match the code. ----

    void createFromAppsMakesOneStackInOrder() {
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        const QString id = editor->createStackFromApps(QStringLiteral(" firefox.desktop "), QStringLiteral("kate.desktop"),
                                                       QStringLiteral("  Web  "), QStringLiteral(" folder "));
        QVERIFY(!id.isEmpty());
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(appsOf(store, id), (QStringList{QStringLiteral("firefox.desktop"), QStringLiteral("kate.desktop")}));
        const auto stack = model.stackById(id);
        QVERIFY(stack);
        QCOMPARE(QString::fromStdString(stack->name()), QStringLiteral("Web"));
        QCOMPARE(QString::fromStdString(stack->iconName()), QStringLiteral("folder"));
        QCOMPARE(store.saves, 1);
        // The caller places the pin where the drop happened, so nothing is requested here.
        QCOMPARE(pin.count(), 0);
        QVERIFY(editor->lastError().isEmpty());
    }

    void createFromAppsDefaultsTheName() {
        const QString id = editor->createStackFromApps(QStringLiteral("a.desktop"), QStringLiteral("b.desktop"));
        QVERIFY(!id.isEmpty());
        QCOMPARE(QString::fromStdString(model.stackById(id)->name()), QStringLiteral("Stack"));
        const QString blank = editor->createStackFromApps(QStringLiteral("c.desktop"), QStringLiteral("d.desktop"),
                                                          QStringLiteral("   "));
        QVERIFY(!blank.isEmpty());
        QCOMPARE(QString::fromStdString(model.stackById(blank)->name()), QStringLiteral("Stack"));
    }

    void createFromAppsRejectsTheSameAppTwice() {
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        QVERIFY(editor->createStackFromApps(QStringLiteral("firefox.desktop"), QStringLiteral("Firefox")).isEmpty());
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(store.saves, 0);
        QCOMPARE(pin.count(), 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void createFromAppsRejectsAnEmptyId() {
        QVERIFY(editor->createStackFromApps(QStringLiteral("a.desktop"), QStringLiteral("   ")).isEmpty());
        QVERIFY(editor->createStackFromApps(QString(), QStringLiteral("a.desktop")).isEmpty());
        QCOMPARE(model.rowCount(), 0);
        QCOMPARE(store.saves, 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void createFromAppsRollsBackWhenSaveFails() {
        store.failSave = true;
        QSignalSpy pin(editor, &StackEditor::pinRequested);
        QVERIFY(editor->createStackFromApps(QStringLiteral("a.desktop"), QStringLiteral("b.desktop")).isEmpty());
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(store.data.empty());
        QCOMPARE(pin.count(), 0);
        QVERIFY(!editor->lastError().isEmpty());
    }

    void createFromAppsLeavesOtherStacksAlone() {
        const QString keep = editor->createStack(QStringLiteral("Keep"));
        QCOMPARE(editor->addApps(keep, {QStringLiteral("firefox.desktop")}).size(), 1);
        // Two stacks may both hold the same app; only duplicates inside one stack are refused.
        const QString id = editor->createStackFromApps(QStringLiteral("firefox.desktop"), QStringLiteral("kate.desktop"));
        QVERIFY(!id.isEmpty());
        QVERIFY(id != keep);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(appsOf(store, keep), (QStringList{QStringLiteral("firefox.desktop")}));
    }

    void createFromAppsClearsAnOldError() {
        QVERIFY(editor->createStack(QStringLiteral("   ")).isEmpty());
        QVERIFY(!editor->lastError().isEmpty());
        QVERIFY(!editor->createStackFromApps(QStringLiteral("a.desktop"), QStringLiteral("b.desktop")).isEmpty());
        QVERIFY(editor->lastError().isEmpty());
    }
};

QTEST_GUILESS_MAIN(StackEditorTest)
#include "test_stack_editor.moc"
