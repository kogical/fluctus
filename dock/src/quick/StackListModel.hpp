// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/Stack.hpp"

#include <QAbstractListModel>
#include <QStringList>

#include <cstdint>
#include <optional>
#include <vector>

namespace fluctus::quick {

/// List model over the user's stacks, for the settings page and the applet. Roles: `display`
/// (name), `StackId`, `StackIcon`, `StackApps` (storage ids) and `StackOptions` (overrides that
/// are set, by name).
class StackListModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)

public:
    // Unscoped on purpose: Qt item-model roles are plain ints (Qt::UserRole + n) in roleNames()/data().
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class)
        StackIdRole = Qt::UserRole + 1,
        StackIconRole,
        StackAppsRole,
        StackOptionsRole,
    };
    Q_ENUM(Role)

    explicit StackListModel(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// Creates an empty stack with a fresh unique id and returns that id (never empty).
    QString addStack(const QString &name, const QString &iconName = {});
    bool removeStack(const QString &stackId);
    bool renameStack(const QString &stackId, const QString &name);
    bool setStackIcon(const QString &stackId, const QString &iconName);
    bool setStackOptions(const QString &stackId, const fluctus::core::StackOptions &options);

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


Q_SIGNALS:
    void countChanged();

private:
    [[nodiscard]] static QString toQ(const std::string &s);
    [[nodiscard]] static std::string toStd(const QString &s);

    std::vector<fluctus::core::Stack> m_stacks;
};

} // namespace fluctus::quick
