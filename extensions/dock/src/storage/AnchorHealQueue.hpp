// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QSet>
#include <QString>

#include <functional>

namespace fluctus::storage {

/// Deferred, deduplicated anchor healing. Lookups from QML bindings must be pure, so when one
/// finds a stack whose anchor file is missing it only calls `request(id)`. The write happens
/// later from the event loop, once per id: repeated requests while one is pending are ignored,
/// and an id whose heal failed is not retried during this session (no retry storm).
class AnchorHealQueue : public QObject {
    Q_OBJECT

public:
    /// `heal(id)` performs the actual write and returns true on success.
    explicit AnchorHealQueue(std::function<bool(const QString &)> heal, QObject *parent = nullptr);

    /// Queues a heal for `stackId`. Returns false when it was ignored (already pending or
    /// previously failed). Never writes synchronously.
    bool request(const QString &stackId);

    [[nodiscard]] int pendingCount() const noexcept { return static_cast<int>(m_pending.size()); }

Q_SIGNALS:
    void healed(const QString &stackId);

private:
    std::function<bool(const QString &)> m_heal;
    QSet<QString> m_pending;
    QSet<QString> m_failed;
};

} // namespace fluctus::storage
