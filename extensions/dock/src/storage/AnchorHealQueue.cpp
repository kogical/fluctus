// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/AnchorHealQueue.hpp"

#include <QMetaObject>

#include <utility>

namespace fluctus::storage {

AnchorHealQueue::AnchorHealQueue(std::function<bool(const QString &)> heal, QObject *parent)
    : QObject(parent)
    , m_heal(std::move(heal)) {}

bool AnchorHealQueue::request(const QString &stackId) {
    if (stackId.isEmpty() || m_pending.contains(stackId) || m_failed.contains(stackId)) {
        return false;
    }
    m_pending.insert(stackId);
    QMetaObject::invokeMethod(
        this,
        [this, stackId] {
            m_pending.remove(stackId);
            if (m_heal && m_heal(stackId)) {
                Q_EMIT healed(stackId);
            } else {
                m_failed.insert(stackId);
            }
        },
        Qt::QueuedConnection);
    return true;
}

} // namespace fluctus::storage
