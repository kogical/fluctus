// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackListModel.hpp"

#include <unordered_set>
#include <QUrl>
#include <QUuid>
#include <QVariantList>

#include <algorithm>

namespace fluctus::quick {

using fluctus::core::Stack;

namespace {
const QString kIdentityPrefix = QStringLiteral("stack:");
}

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
        {Qt::DecorationRole, "decoration"},
        {IsStackRole, "IsStack"},
        {StackIdRole, "StackId"},
        {StackIconRole, "StackIcon"},
        {StackAppsRole, "StackApps"},
        {IsLauncherRole, "IsLauncher"},
        {IsWindowRole, "IsWindow"},
        {IsStartupRole, "IsStartup"},
        {IsDemandingAttentionRole, "IsDemandingAttention"},
        {IsActiveRole, "IsActive"},
        {IsGroupParentRole, "IsGroupParent"},
        {ChildCountRole, "ChildCount"},
        {AppIdRole, "AppId"},
        {AppNameRole, "AppName"},
        {GenericNameRole, "GenericName"},
        {StorageIdRole, "StorageId"},
        {LauncherUrlRole, "LauncherUrl"},
        {LauncherUrlWithoutIconRole, "LauncherUrlWithoutIcon"},
        {WinIdListRole, "WinIdList"},
        {VirtualDesktopsRole, "VirtualDesktops"},
        {ActivitiesRole, "Activities"},
        {AppPidRole, "AppPid"},
        {IsMinimizedRole, "IsMinimized"},
        {IsMaximizedRole, "IsMaximized"},
        {IsFullScreenRole, "IsFullScreen"},
        {IsKeepAboveRole, "IsKeepAbove"},
        {IsKeepBelowRole, "IsKeepBelow"},
        {IsClosableRole, "IsClosable"},
        {IsMinimizableRole, "IsMinimizable"},
        {IsMaximizableRole, "IsMaximizable"},
        {IsMovableRole, "IsMovable"},
        {IsResizableRole, "IsResizable"},
        {IsFullScreenableRole, "IsFullScreenable"},
        {IsOnAllVirtualDesktopsRole, "IsOnAllVirtualDesktops"},
    };
}

QVariant StackListModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Stack &stack = m_stacks[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case AppNameRole:
        return toQ(stack.name());
    case Qt::DecorationRole:
    case StackIconRole:
        return toQ(stack.iconName());
    case IsStackRole:
    case IsLauncherRole:
        return true;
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
    case AppIdRole:
    case StorageIdRole:
        return QString(kIdentityPrefix + toQ(stack.id()));
    case LauncherUrlRole:
    case LauncherUrlWithoutIconRole:
        return QUrl(QString(QStringLiteral("fluctus-stack:") + toQ(stack.id())));
    case GenericNameRole:
        return QString();
    case WinIdListRole:
    case VirtualDesktopsRole:
    case ActivitiesRole:
        return QVariantList();
    case ChildCountRole:
    case AppPidRole:
        return 0;
    case IsWindowRole:
    case IsStartupRole:
    case IsDemandingAttentionRole:
    case IsActiveRole:
    case IsGroupParentRole:
    case IsMinimizedRole:
    case IsMaximizedRole:
    case IsFullScreenRole:
    case IsKeepAboveRole:
    case IsKeepBelowRole:
    case IsClosableRole:
    case IsMinimizableRole:
    case IsMaximizableRole:
    case IsMovableRole:
    case IsResizableRole:
    case IsFullScreenableRole:
    case IsOnAllVirtualDesktopsRole:
        return false;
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

void StackListModel::notifyStackChanged(int row) {
    Q_EMIT dataChanged(index(row), index(row));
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

bool StackListModel::moveStack(int from, int to) {
    const int count = rowCount();
    if (from < 0 || from >= count || to < 0 || to >= count) {
        return false;
    }
    if (from == to) {
        return true;
    }
    // beginMoveRows takes the destination as "insert before", which is `to + 1` when moving down.
    if (!beginMoveRows({}, from, from, {}, to > from ? to + 1 : to)) {
        return false;
    }
    Stack moved = std::move(m_stacks[static_cast<std::size_t>(from)]);
    m_stacks.erase(m_stacks.begin() + from);
    m_stacks.insert(m_stacks.begin() + to, std::move(moved));
    endMoveRows();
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
        Q_EMIT dataChanged(index(row), index(row), {Qt::DisplayRole, AppNameRole});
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
        Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole, StackIconRole});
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

QList<QStringList> StackListModel::serialize() const {
    QList<QStringList> records;
    records.reserve(static_cast<qsizetype>(m_stacks.size()));
    for (const Stack &stack : m_stacks) {
        QStringList record;
        for (const std::string &field : stack.serialize()) {
            record.append(toQ(field));
        }
        records.append(record);
    }
    return records;
}

void StackListModel::deserialize(const QList<QStringList> &records) {
    std::vector<Stack> loaded;
    for (const QStringList &record : records) {
        std::vector<std::string> fields;
        fields.reserve(static_cast<std::size_t>(record.size()));
        for (const QString &field : record) {
            fields.push_back(toStd(field));
        }
        Stack stack;
        if (Stack::deserialize(fields, stack)) {
            loaded.push_back(std::move(stack));
        }
    }
    setStacks(std::move(loaded));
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
