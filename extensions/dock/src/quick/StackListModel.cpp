// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackListModel.hpp"

#include <unordered_set>
#include <QUuid>
#include <QVariantMap>

#include <algorithm>

namespace fluctus::quick {

using fluctus::core::Stack;

StackListModel::StackListModel(QObject *parent)
    : QAbstractListModel(parent) {}

QString StackListModel::toQ(const std::string &s) {
    return QString::fromStdString(s);
}

std::string StackListModel::toStd(const QString &s) {
    return s.toStdString();
}

int StackListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_stacks.size());
}

QHash<int, QByteArray> StackListModel::roleNames() const {
    return {
        {Qt::DisplayRole, "display"},
        {StackIdRole, "StackId"},
        {StackIconRole, "StackIcon"},
        {StackAppsRole, "StackApps"},
        {StackOptionsRole, "StackOptions"},
    };
}

QVariant StackListModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Stack &stack = m_stacks[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
        return toQ(stack.name());
    case StackIconRole:
        return toQ(stack.iconName());
    case StackIdRole:
        return toQ(stack.id());
    case StackAppsRole: {
        QStringList apps;
        apps.reserve(static_cast<qsizetype>(stack.size()));
        for (const std::string &app : stack.apps()) {
            apps.append(toQ(app));
        }
        return apps;
    }
    case StackOptionsRole: {
        QVariantMap options;
        for (const auto &[key, field] : core::kStackOptionFields) {
            if (stack.options().*field >= 0) {
                options.insert(QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())), stack.options().*field);
            }
        }
        return options;
    }
    default:
        return {};
    }
}

int StackListModel::indexOfStack(const QString &stackId) const {
    const std::string id = toStd(stackId);
    const auto it = std::ranges::find(m_stacks, id, &Stack::id);
    return it == m_stacks.end() ? -1 : static_cast<int>(it - m_stacks.begin());
}

QString StackListModel::stackIdAt(int row) const {
    return row < 0 || row >= rowCount() ? QString() : toQ(m_stacks[static_cast<std::size_t>(row)].id());
}

QString StackListModel::stackNameOf(const QString &stackId) const {
    const int row = indexOfStack(stackId);
    return row < 0 ? QString() : toQ(m_stacks[static_cast<std::size_t>(row)].name());
}

QStringList StackListModel::appsOf(const QString &stackId) const {
    const int row = indexOfStack(stackId);
    return row < 0 ? QStringList() : data(index(row), StackAppsRole).toStringList();
}

QString StackListModel::addStack(const QString &name, const QString &iconName) {
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const int row = static_cast<int>(m_stacks.size());
    beginInsertRows({}, row, row);
    m_stacks.emplace_back(toStd(id), toStd(name), toStd(iconName));
    endInsertRows();
    Q_EMIT countChanged();
    return id;
}

bool StackListModel::removeStack(const QString &stackId) {
    const int row = indexOfStack(stackId);
    if (row < 0) {
        return false;
    }
    beginRemoveRows({}, row, row);
    m_stacks.erase(m_stacks.begin() + row);
    endRemoveRows();
    Q_EMIT countChanged();
    return true;
}

bool StackListModel::renameStack(const QString &stackId, const QString &name) {
    const int row = indexOfStack(stackId);
    if (row < 0) {
        return false;
    }
    Stack &stack = m_stacks[static_cast<std::size_t>(row)];
    if (stack.name() != toStd(name)) {
        stack.setName(toStd(name));
        Q_EMIT dataChanged(index(row), index(row), {Qt::DisplayRole});
    }
    return true;
}

bool StackListModel::setStackIcon(const QString &stackId, const QString &iconName) {
    const int row = indexOfStack(stackId);
    if (row < 0) {
        return false;
    }
    Stack &stack = m_stacks[static_cast<std::size_t>(row)];
    if (stack.iconName() != toStd(iconName)) {
        stack.setIconName(toStd(iconName));
        Q_EMIT dataChanged(index(row), index(row), {StackIconRole});
    }
    return true;
}

bool StackListModel::setStackOptions(const QString &stackId, const core::StackOptions &options) {
    const int row = indexOfStack(stackId);
    if (row < 0) {
        return false;
    }
    Stack &stack = m_stacks[static_cast<std::size_t>(row)];
    if (!(stack.options() == options)) {
        stack.setOptions(options);
        Q_EMIT dataChanged(index(row), index(row), {StackOptionsRole});
    }
    return true;
}

bool StackListModel::addApp(const QString &stackId, const QString &storageId, int position) {
    const int row = indexOfStack(stackId);
    if (row < 0 || !m_stacks[static_cast<std::size_t>(row)].add(toStd(storageId), position)) {
        return false;
    }
    Q_EMIT dataChanged(index(row), index(row), {StackAppsRole});
    return true;
}

bool StackListModel::removeApp(const QString &stackId, const QString &storageId) {
    const int row = indexOfStack(stackId);
    if (row < 0 || !m_stacks[static_cast<std::size_t>(row)].remove(toStd(storageId))) {
        return false;
    }
    Q_EMIT dataChanged(index(row), index(row), {StackAppsRole});
    return true;
}

bool StackListModel::moveApp(const QString &stackId, int from, int to) {
    const int row = indexOfStack(stackId);
    if (row < 0 || !m_stacks[static_cast<std::size_t>(row)].move(from, to)) {
        return false;
    }
    if (from != to) {
        Q_EMIT dataChanged(index(row), index(row), {StackAppsRole});
    }
    return true;
}

std::optional<Stack> StackListModel::stackById(const QString &stackId) const {
    const int row = indexOfStack(stackId);
    if (row < 0) {
        return std::nullopt;
    }
    return m_stacks[static_cast<std::size_t>(row)];
}

void StackListModel::setStacks(std::vector<Stack> stacks) {
    std::vector<Stack> loaded;
    std::unordered_set<std::string> seen;
    for (Stack &stack : stacks) {
        if (stack.id().empty() || !seen.insert(stack.id()).second) {
            continue;
        }
        loaded.push_back(std::move(stack));
    }
    const bool countDiffers = loaded.size() != m_stacks.size();
    beginResetModel();
    m_stacks = std::move(loaded);
    endResetModel();
    if (countDiffers) {
        Q_EMIT countChanged();
    }
}

} // namespace fluctus::quick
