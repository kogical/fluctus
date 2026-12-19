// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QByteArray>
#include <QObject>

#include <condition_variable>
#include <mutex>
#include <thread>

struct ScintillaClient;

namespace fluctus::battery::backend {

/// Asynchronous worker bridging the Rust `scintilla` C ABI onto a dedicated background thread
/// so discovery and peripheral probing never block the Plasma GUI thread.
class ScintillaBridge final : public QObject {
    Q_OBJECT

public:
    explicit ScintillaBridge(QObject *parent = nullptr);
    ~ScintillaBridge() override;

    ScintillaBridge(const ScintillaBridge &) = delete;
    ScintillaBridge &operator=(const ScintillaBridge &) = delete;

    /// Queues an asynchronous discovery pass. Multiple rapid calls coalesce into one pass.
    void requestDiscovery();

Q_SIGNALS:
    void discoveryStarted();
    void discoveryCompleted(const QByteArray &jsonSnapshot);

private:
    void workerLoop(const std::stop_token &stopToken);

    std::mutex m_mutex;
    std::condition_variable_any m_cv;
    bool m_pending{false};
    /// The worker's client while it exists (guarded by m_mutex), so the destructor can cancel
    /// a discovery stuck on a slow Bluetooth or USB probe instead of blocking plasmashell.
    ScintillaClient *m_client{nullptr};
    // Declared last: joined first on destruction, while the members above are still alive.
    std::jthread m_worker;
};

} // namespace fluctus::battery::backend
