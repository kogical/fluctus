// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackAppsModel.hpp"

#include "quick/StackListModel.hpp"

#include <optional>
#include <utility>

namespace fluctus::quick {

StackAppsModel::StackAppsModel(StackListModel *stacks, QString stackId, StackAppResolverFn resolver, QObject *parent)
    : QAbstractListModel(parent)
    , m_stacks(stacks)
    , m_stackId(std::move(stackId))
    , m_resolver(std::move(resolver)) {
    reload();
    if (!stacks) {
        return;
    }
    // Any change to the stack list may touch this stack (rows move, the stack is removed, its
    // apps change). Re-reading is cheap (a handful of ids) and keeps the logic in one place.
    const auto onChange = [this] { refresh(); };
    connect(stacks, &QAbstractItemModel::dataChanged, this, onChange);
    connect(stacks, &QAbstractItemModel::rowsInserted, this, onChange);
    connect(stacks, &QAbstractItemModel::rowsRemoved, this, onChange);
    connect(stacks, &QAbstractItemModel::rowsMoved, this, onChange);
    connect(stacks, &QAbstractItemModel::modelReset, this, onChange);
}

int StackAppsModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_ids.size());
}

QHash<int, QByteArray> StackAppsModel::roleNames() const {
    return {
        {Qt::DisplayRole, "display"},
        {Qt::DecorationRole, "decoration"},
        {StorageIdRole, "storageId"},
        {DescriptionRole, "description"},
        {LauncherUrlRole, "launcherUrl"},
    };
}

QVariant StackAppsModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const auto row = static_cast<qsizetype>(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return m_entries[row].name;
    case Qt::DecorationRole:
        // The theme icon when the resolver supplied one, else the name (headless callers).
        return m_entries[row].themeIcon.isNull() ? QVariant(m_entries[row].icon)
                                                 : QVariant::fromValue(m_entries[row].themeIcon);
    case StorageIdRole:
        return m_ids[row];
    case DescriptionRole:
        return m_entries[row].description;
    case LauncherUrlRole:
        return m_entries[row].url;
    default:
        return {};
    }
}

QString StackAppsModel::storageIdAt(int row) const {
    return row >= 0 && row < m_ids.size() ? m_ids[row] : QString();
}

namespace {
/// `{from, to}` when `after` is `before` with exactly one entry moved, else nothing.
std::optional<std::pair<int, int>> singleMove(const QStringList &before, const QStringList &after) {
    if (before.size() != after.size() || before == after) {
        return std::nullopt;
    }
    qsizetype first = 0;
    while (before[first] == after[first]) {
        ++first;
    }
    qsizetype last = before.size() - 1;
    while (before[last] == after[last]) {
        --last;
    }
    QStringList moved = before;
    if (after[last] == before[first]) { // moved down: first -> last
        moved.move(first, last);
        if (moved == after) {
            return std::pair{static_cast<int>(first), static_cast<int>(last)};
        }
        moved = before;
    }
    if (after[first] == before[last]) { // moved up: last -> first
        moved.move(last, first);
        if (moved == after) {
            return std::pair{static_cast<int>(last), static_cast<int>(first)};
        }
    }
    return std::nullopt;
}
} // namespace

void StackAppsModel::refresh() {
    reload();
}

void StackAppsModel::reload() {
    QStringList ids;
    if (m_stacks) {
        ids = m_stacks->appsOf(m_stackId);
    }
    QList<StackAppEntry> entries;
    entries.reserve(ids.size());
    for (const QString &id : std::as_const(ids)) {
        StackAppEntry entry = m_resolver ? m_resolver(id) : StackAppEntry{};
        if (entry.name.isEmpty()) {
            entry.name = id;
        }
        entries.append(std::move(entry));
    }

    const bool sameLayout = ids == m_ids;
    const bool sameCount = ids.size() == m_ids.size();
    if (sameLayout) {
        // Same ids: only names/icons may differ. Skip the reset when nothing changed at all.
        bool identical = entries.size() == m_entries.size();
        for (qsizetype i = 0; identical && i < entries.size(); ++i) {
            identical = entries[i].name == m_entries[i].name && entries[i].icon == m_entries[i].icon
                && entries[i].themeIcon.isNull() == m_entries[i].themeIcon.isNull();
        }
        if (identical) {
            return;
        }
    }
    // One app moved (a reorder in the settings page): a move, not a reset, so a list view
    // keeps its delegates and an ongoing drag survives.
    if (const auto move = singleMove(m_ids, ids)) {
        const auto [from, to] = *move;
        if (beginMoveRows({}, from, from, {}, to > from ? to + 1 : to)) {
            m_ids = std::move(ids);
            m_entries = std::move(entries);
            endMoveRows();
            return;
        }
    }
    beginResetModel();
    m_ids = std::move(ids);
    m_entries = std::move(entries);
    endResetModel();
    if (!sameCount) {
        Q_EMIT countChanged();
    }
}

} // namespace fluctus::quick
