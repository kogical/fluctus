// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/Stack.hpp"

#include <QAbstractListModel>
#include <QList>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <vector>

namespace fluctus::quick {

/// List model over the user's stacks. Role names mirror what DockLayoutItem reads from
/// TasksModel (it looks them up by name), so the model can later sit next to, or be merged
/// with, the task rows. Stack rows look like pinned launchers without windows: `IsLauncher`
/// is true, every window/state role is false or empty, and `AppId`/`StorageId` carry the
/// synthetic identity "stack:<id>" so task-identity matching keeps stacks apart.
/// Stack-specific roles: `IsStack`, `StackId`, `StackIcon`, `StackApps`.
class StackListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)

public:
    // Unscoped on purpose: Qt item-model roles are plain ints (Qt::UserRole + n) in roleNames()/data().
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class)
        IsStackRole = Qt::UserRole + 1,
        StackIdRole,
        StackIconRole,
        StackAppsRole,
        IsLauncherRole,
        IsWindowRole,
        IsStartupRole,
        IsDemandingAttentionRole,
        IsActiveRole,
        IsGroupParentRole,
        ChildCountRole,
        AppIdRole,
        AppNameRole,
        GenericNameRole,
        StorageIdRole,
        LauncherUrlRole,
        LauncherUrlWithoutIconRole,
        WinIdListRole,
        VirtualDesktopsRole,
        ActivitiesRole,
        AppPidRole,
        // Window-state flags DockLayoutItem reads; always false for a stack.
        IsMinimizedRole,
        IsMaximizedRole,
        IsFullScreenRole,
        IsKeepAboveRole,
        IsKeepBelowRole,
        IsClosableRole,
        IsMinimizableRole,
        IsMaximizableRole,
        IsMovableRole,
        IsResizableRole,
        IsFullScreenableRole,
        IsOnAllVirtualDesktopsRole,
    };
    Q_ENUM(Role)

    explicit StackListModel(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Creates an empty stack with a fresh unique id and returns that id (never empty).
    QString addStack(const QString &name, const QString &iconName = {});
    bool removeStack(const QString &stackId);
    bool moveStack(int from, int to);
    bool renameStack(const QString &stackId, const QString &name);
    bool setStackIcon(const QString &stackId, const QString &iconName);

    /// App management. `addApp` rejects empty and duplicate (normalised) storage IDs.
    bool addApp(const QString &stackId, const QString &storageId, int position = -1);
    bool removeApp(const QString &stackId, const QString &storageId);
    bool moveApp(const QString &stackId, int from, int to);

    [[nodiscard]] int indexOfStack(const QString &stackId) const;
    /// For QML: the id of the stack at `row`, or an empty string when out of range.
    Q_INVOKABLE [[nodiscard]] QString stackIdAt(int row) const;
    /// For QML: the name of the stack with this id, or an empty string when unknown.
    Q_INVOKABLE [[nodiscard]] QString stackNameOf(const QString &stackId) const;
    [[nodiscard]] QStringList appsOf(const QString &stackId) const;

    /// Snapshot of every stack, in row order (what a `StackStore` saves).
    [[nodiscard]] std::vector<fluctus::core::Stack> stacks() const { return m_stacks; }
    /// Copy of the stack with this id, or `std::nullopt` when unknown. A copy, never a pointer:
    /// rows move and are erased under the caller.
    [[nodiscard]] std::optional<fluctus::core::Stack> stackById(const QString &stackId) const;
    /// Replaces the contents (model reset). Repeated stack ids keep the first entry.
    void setStacks(std::vector<fluctus::core::Stack> stacks);

    /// One string list per stack (`[id, name, icon, app...]`), ready for KConfig.
    [[nodiscard]] QList<QStringList> serialize() const;
    /// Replaces the contents. Records without an id and repeated stack ids are skipped.
    void deserialize(const QList<QStringList> &records);

Q_SIGNALS:
    void countChanged();

private:
    [[nodiscard]] static QString toQ(const std::string &s);
    [[nodiscard]] static std::string toStd(const QString &s);
    void notifyStackChanged(int row);

    std::vector<fluctus::core::Stack> m_stacks;
};

} // namespace fluctus::quick
