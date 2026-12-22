// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

namespace fluctus::core {
class StackStore;
}

namespace fluctus::quick {

class StackListModel;

/// The editing operations of the stacks settings page, free of Plasma and KDE so a future desktop
/// widget can reuse them. It edits a live `StackListModel` and saves through a `StackStore`; it
/// keeps no copy of its own, so an edit can never write stale data over a change made elsewhere
/// (for example a drag-in on the dock).
///
/// Every operation addresses stacks by id and apps by storage id, never by row, and commits at
/// once: the model changes, then the whole current model is saved. When the save fails the change
/// is undone and `lastError` says why. Nothing here touches an app, an anchor file or the pinned
/// launchers: pinning is requested through signals and carried out by whoever owns the launchers.
class StackEditor : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged FINAL)

public:
    /// Neither pointer is owned. Both must outlive the editor.
    StackEditor(StackListModel *stacks, core::StackStore *store, QObject *parent = nullptr);

    [[nodiscard]] QString lastError() const { return m_lastError; }

    /// Creates an empty stack and returns its id, or an empty string when the name is blank or
    /// the save failed (nothing is created then). Emits `pinRequested` on success.
    Q_INVOKABLE QString createStack(const QString &name, const QString &iconName = {});

    /// Creates a stack holding `firstId` then `secondId` and returns its id, or an empty string when
    /// an id is blank, both ids are the same app, or the save failed (nothing is created then).
    /// Unlike `createStack` it does NOT emit `pinRequested`: the caller places the pin.
    Q_INVOKABLE QString createStackFromApps(const QString &firstId, const QString &secondId,
                                            const QString &name = {},
                                            const QString &iconName = {});
    Q_INVOKABLE bool renameStack(const QString &stackId, const QString &name);
    Q_INVOKABLE bool setStackIcon(const QString &stackId, const QString &iconName);
    /// Sets one per-stack override (`iconSize`, `columns`, `openAnimation`, `openDurationMs`);
    /// -1 goes back to the dock's default. False for an unknown stack or option.
    Q_INVOKABLE bool setStackOption(const QString &stackId, const QString &option, int value);
    /// Deletes the stack from the store first and from the model after that; when the store
    /// refuses, nothing changes. Emits `unpinRequested` on success. Never touches an app.
    Q_INVOKABLE bool deleteStack(const QString &stackId);
    /// Asks for an existing stack to be pinned again (same `pinRequested` as `createStack`), for
    /// a stack the user unpinned. False for an unknown stack. Whether it is already pinned is for
    /// the caller to know; pinning twice is harmless (TasksModel refuses a duplicate).
    Q_INVOKABLE bool requestPin(const QString &stackId);

    /// Adds the apps that are not in the stack yet (duplicates by normalised id and empty ids are
    /// skipped). Returns the ids that were added; empty when none was or the save failed.
    Q_INVOKABLE QStringList addApps(const QString &stackId, const QStringList &storageIds);
    Q_INVOKABLE bool removeApp(const QString &stackId, const QString &storageId);
    /// Moves the app so it ends up at `toIndex` (clamped to the list). The current position of
    /// the app is looked up now, so a concurrent add or remove cannot make it move another one.
    Q_INVOKABLE bool moveApp(const QString &stackId, const QString &storageId, int toIndex);

Q_SIGNALS:
    void lastErrorChanged();
    /// A stack was created: it should be pinned to the dock.
    void pinRequested(const QString &stackId);
    /// A stack was deleted: its pin should be removed from the dock.
    void unpinRequested(const QString &stackId);

private:
    bool fail(const QString &message);
    bool saveAll();
    void clearError();

    QPointer<StackListModel> m_stacks;
    core::StackStore *m_store;
    QString m_lastError;
};

} // namespace fluctus::quick
