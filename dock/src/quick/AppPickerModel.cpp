// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/AppPickerModel.hpp"

#include "core/Stack.hpp"

#include <QSet>

#include <algorithm>

namespace fluctus::quick {

namespace {
QString normalised(const QString &storageId) {
    return QString::fromStdString(core::normalizeStorageId(storageId.toStdString()));
}

constexpr auto kCase = Qt::CaseInsensitive;
} // namespace

AppPickerModel::AppPickerModel(AppSourceFn source, QObject *parent)
    : QAbstractListModel(parent)
    , m_source(std::move(source)) {
    refresh();
}

int AppPickerModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_visible.size());
}

QHash<int, QByteArray> AppPickerModel::roleNames() const {
    return {
        {Qt::DisplayRole, "display"},
        {Qt::DecorationRole, "decoration"},
        {StorageIdRole, "storageId"},
        {SubtitleRole, "subtitle"},
        {AlreadyAddedRole, "alreadyAdded"},
    };
}

QVariant AppPickerModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const Item &item = m_all[static_cast<std::size_t>(m_visible[static_cast<std::size_t>(index.row())])];
    switch (role) {
    case Qt::DisplayRole:
        return item.entry.name;
    case Qt::DecorationRole:
        return item.entry.iconName;
    case StorageIdRole:
        return item.entry.storageId;
    case SubtitleRole:
        return item.entry.genericName.isEmpty() ? item.entry.comment : item.entry.genericName;
    case AlreadyAddedRole:
        return isExcluded(item.key);
    default:
        return {};
    }
}

QString AppPickerModel::storageIdAt(int row) const {
    return data(index(row, 0), StorageIdRole).toString();
}

void AppPickerModel::setFilterText(const QString &text) {
    if (m_filter == text) {
        return;
    }
    m_filter = text;
    rebuild();
    Q_EMIT filterTextChanged();
}

void AppPickerModel::setExcludedIds(const QStringList &ids) {
    if (m_excluded == ids) {
        return;
    }
    m_excluded = ids;
    m_excludedKeys.clear();
    for (const QString &id : ids) {
        m_excludedKeys.insert(normalised(id));
    }
    if (!m_visible.empty()) {
        Q_EMIT dataChanged(index(0), index(rowCount() - 1), {AlreadyAddedRole});
    }
    Q_EMIT excludedIdsChanged();
}

void AppPickerModel::refresh() {
    std::vector<Item> items;
    QSet<QString> seen;
    if (m_source) {
        for (const AppEntry &entry : m_source()) {
            if (entry.storageId.trimmed().isEmpty()) {
                continue;
            }
            const QString key = normalised(entry.storageId);
            if (key.isEmpty() || seen.contains(key)) {
                continue;
            }
            seen.insert(key);
            items.push_back({entry, key});
        }
    }
    std::ranges::stable_sort(items, [](const Item &a, const Item &b) {
        const int byName = a.entry.name.localeAwareCompare(b.entry.name);
        return byName != 0 ? byName < 0 : a.key < b.key;
    });
    beginResetModel();
    m_all = std::move(items);
    m_visible.clear(); // stale indices into the old list must never be readable
    endResetModel();
    rebuild();
}

void AppPickerModel::rebuild() {
    const QString needle = m_filter.trimmed();
    std::vector<std::pair<int, int>> ranked; // (rank, index into m_all)
    for (std::size_t i = 0; i < m_all.size(); ++i) {
        const AppEntry &e = m_all[i].entry;
        int rank = -1;
        if (needle.isEmpty()) {
            rank = 0;
        } else if (e.name.startsWith(needle, kCase)) {
            rank = 0;
        } else if (e.name.contains(needle, kCase)) {
            rank = 1;
        } else if (e.genericName.contains(needle, kCase) || e.storageId.contains(needle, kCase)
                   || std::ranges::any_of(e.keywords, [&](const QString &k) { return k.contains(needle, kCase); })) {
            rank = 2;
        }
        if (rank >= 0) {
            ranked.emplace_back(rank, static_cast<int>(i));
        }
    }
    // m_all is already in name order; a stable sort on the rank keeps that order inside a group.
    std::ranges::stable_sort(ranked, [](const auto &a, const auto &b) { return a.first < b.first; });

    const int before = rowCount();
    beginResetModel();
    m_visible.clear();
    for (const auto &[rank, idx] : ranked) {
        m_visible.push_back(idx);
    }
    endResetModel();
    if (before != rowCount()) {
        Q_EMIT countChanged();
    }
}

} // namespace fluctus::quick
