// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackEditor.hpp"

#include "core/StackStore.hpp"
#include "quick/StackListModel.hpp"

#include <algorithm>
#include <string>
#include <string_view>

namespace fluctus::quick {

StackEditor::StackEditor(StackListModel *stacks, core::StackStore *store, QObject *parent)
    : QObject(parent)
    , m_stacks(stacks)
    , m_store(store) {}

void StackEditor::clearError() {
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        Q_EMIT lastErrorChanged();
    }
}

bool StackEditor::fail(const QString &message) {
    m_lastError = message;
    Q_EMIT lastErrorChanged();
    return false;
}

bool StackEditor::saveAll() {
    return m_stacks && m_store && m_store->save(m_stacks->stacks());
}

QString StackEditor::createStack(const QString &name, const QString &iconName) {
    const QString trimmed = name.trimmed();
    if (!m_stacks || !m_store) {
        fail(QStringLiteral("No stack storage"));
        return {};
    }
    if (trimmed.isEmpty()) {
        fail(QStringLiteral("A stack needs a name"));
        return {};
    }
    QString id = m_stacks->addStack(trimmed, iconName.trimmed());
    if (!saveAll()) {
        m_stacks->removeStack(id);
        fail(QStringLiteral("Could not save the new stack"));
        return {};
    }
    clearError();
    Q_EMIT pinRequested(id);
    return id;
}

QString StackEditor::createStackFromApps(const QString &firstId, const QString &secondId,
                                         const QString &name, const QString &iconName) {
    if (!m_stacks || !m_store) {
        fail(QStringLiteral("No stack storage"));
        return {};
    }
    const QString first = firstId.trimmed();
    const QString second = secondId.trimmed();
    if (first.isEmpty() || second.isEmpty()) {
        fail(QStringLiteral("A stack needs two apps"));
        return {};
    }
    const QString trimmedName = name.trimmed();
    const QString label = trimmedName.isEmpty() ? QStringLiteral("Stack") : trimmedName;
    QString id = m_stacks->addStack(label, iconName.trimmed());
    if (!m_stacks->addApp(id, first) || !m_stacks->addApp(id, second)) {
        m_stacks->removeStack(id);
        fail(QStringLiteral("The stack needs two different apps"));
        return {};
    }
    if (!saveAll()) {
        m_stacks->removeStack(id);
        fail(QStringLiteral("Could not save the new stack"));
        return {};
    }
    clearError();
    return id;
}

bool StackEditor::renameStack(const QString &stackId, const QString &name) {
    const QString trimmed = name.trimmed();
    const auto stack = m_stacks ? m_stacks->stackById(stackId) : std::nullopt;
    if (!stack) {
        return fail(QStringLiteral("Unknown stack"));
    }
    if (trimmed.isEmpty()) {
        return fail(QStringLiteral("A stack needs a name"));
    }
    const QString previous = QString::fromStdString(stack->name());
    if (previous == trimmed) {
        clearError();
        return true;
    }
    m_stacks->renameStack(stackId, trimmed);
    if (!saveAll()) {
        m_stacks->renameStack(stackId, previous);
        return fail(QStringLiteral("Could not save the new name"));
    }
    clearError();
    return true;
}

bool StackEditor::setStackIcon(const QString &stackId, const QString &iconName) {
    const auto stack = m_stacks ? m_stacks->stackById(stackId) : std::nullopt;
    if (!stack) {
        return fail(QStringLiteral("Unknown stack"));
    }
    const QString previous = QString::fromStdString(stack->iconName());
    const QString icon = iconName.trimmed();
    if (previous == icon) {
        clearError();
        return true;
    }
    m_stacks->setStackIcon(stackId, icon);
    if (!saveAll()) {
        m_stacks->setStackIcon(stackId, previous);
        return fail(QStringLiteral("Could not save the new icon"));
    }
    clearError();
    return true;
}

bool StackEditor::setStackOption(const QString &stackId, const QString &option, int value) {
    const auto stack = m_stacks ? m_stacks->stackById(stackId) : std::nullopt;
    if (!stack) {
        return fail(QStringLiteral("Unknown stack"));
    }
    const std::string key = option.toStdString();
    const auto *entry = std::ranges::find(core::kStackOptionFields, std::string_view(key),
                                          &decltype(core::kStackOptionFields)::value_type::first);
    if (entry == core::kStackOptionFields.end()) {
        return fail(QStringLiteral("Unknown stack option"));
    }
    const core::StackOptions previous = stack->options();
    core::StackOptions next = previous;
    next.*(entry->second) = std::max(-1, value);
    if (next == previous) {
        clearError();
        return true;
    }
    m_stacks->setStackOptions(stackId, next);
    if (!saveAll()) {
        m_stacks->setStackOptions(stackId, previous);
        return fail(QStringLiteral("Could not save the stack"));
    }
    clearError();
    return true;
}

bool StackEditor::deleteStack(const QString &stackId) {
    if (!m_stacks || !m_store || m_stacks->indexOfStack(stackId) < 0) {
        return fail(QStringLiteral("Unknown stack"));
    }
    // The store goes first: when it refuses (unreadable or unwritable data) nothing has changed
    // and the stack keeps its pin.
    if (!m_store->remove(stackId.toStdString())) {
        return fail(QStringLiteral("Could not delete the stack from storage"));
    }
    m_stacks->removeStack(stackId);
    clearError();
    Q_EMIT unpinRequested(stackId);
    return true;
}

bool StackEditor::requestPin(const QString &stackId) {
    if (!m_stacks || m_stacks->indexOfStack(stackId) < 0) {
        return fail(QStringLiteral("Unknown stack"));
    }
    clearError();
    Q_EMIT pinRequested(stackId);
    return true;
}

QStringList StackEditor::addApps(const QString &stackId, const QStringList &storageIds) {
    if (!m_stacks || m_stacks->indexOfStack(stackId) < 0) {
        fail(QStringLiteral("Unknown stack"));
        return {};
    }
    QStringList added;
    for (const QString &raw : storageIds) {
        const QString id = raw.trimmed();
        if (m_stacks->addApp(stackId, id)) {
            added.append(id);
        }
    }
    if (added.isEmpty()) {
        clearError();
        return {};
    }
    if (!saveAll()) {
        for (const QString &id : std::as_const(added)) {
            m_stacks->removeApp(stackId, id);
        }
        fail(QStringLiteral("Could not save the stack"));
        return {};
    }
    clearError();
    return added;
}

bool StackEditor::removeApp(const QString &stackId, const QString &storageId) {
    const auto stack = m_stacks ? m_stacks->stackById(stackId) : std::nullopt;
    if (!stack) {
        return fail(QStringLiteral("Unknown stack"));
    }
    const int position = stack->indexOf(storageId.toStdString());
    if (position < 0) {
        return fail(QStringLiteral("The app is not in the stack"));
    }
    const QString stored = QString::fromStdString(stack->apps()[static_cast<std::size_t>(position)]);
    m_stacks->removeApp(stackId, stored);
    if (!saveAll()) {
        m_stacks->addApp(stackId, stored, position);
        return fail(QStringLiteral("Could not save the stack"));
    }
    clearError();
    return true;
}

bool StackEditor::moveApp(const QString &stackId, const QString &storageId, int toIndex) {
    const auto stack = m_stacks ? m_stacks->stackById(stackId) : std::nullopt;
    if (!stack) {
        return fail(QStringLiteral("Unknown stack"));
    }
    const int from = stack->indexOf(storageId.toStdString());
    if (from < 0) {
        return fail(QStringLiteral("The app is not in the stack"));
    }
    const int to = std::clamp(toIndex, 0, static_cast<int>(stack->size()) - 1);
    if (from == to) {
        clearError();
        return true;
    }
    m_stacks->moveApp(stackId, from, to);
    if (!saveAll()) {
        m_stacks->moveApp(stackId, to, from);
        return fail(QStringLiteral("Could not save the stack"));
    }
    clearError();
    return true;
}

} // namespace fluctus::quick
