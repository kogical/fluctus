// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackAppsModel.hpp"

#include "quick/StackListModel.hpp"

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
    default:
        return {};
    }
}

QString StackAppsModel::storageIdAt(int row) const {
    return row >= 0 && row < m_ids.size() ? m_ids[row] : QString();
}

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
    beginResetModel();
    m_ids = std::move(ids);
    m_entries = std::move(entries);
    endResetModel();
    if (!sameCount) {
        Q_EMIT countChanged();
    }
}

} // namespace fluctus::quick
