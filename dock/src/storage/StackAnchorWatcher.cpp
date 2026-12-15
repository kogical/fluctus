// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/StackAnchorWatcher.hpp"

#include <QDir>
#include <QFileInfo>

namespace fluctus::storage {

StackAnchorWatcher::StackAnchorWatcher(const QString &stacksDir, int debounceMs, QObject *parent)
    : QObject(parent) {
    // A deleted directory drops out of QFileSystemWatcher, so also watch the two levels above
    // it (`.../fluctus` and the data home) and re-add whatever exists again after each change.
    QDir dir(QDir::cleanPath(stacksDir));
    m_paths << dir.absolutePath();
    for (int i = 0; i < 2; ++i) {
        if (!dir.cdUp()) {
            break;
        }
        m_paths << dir.absolutePath();
    }

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(debounceMs);
    connect(&m_debounce, &QTimer::timeout, this, &StackAnchorWatcher::anchorsMayHaveChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &StackAnchorWatcher::onDirectoryChanged);
    rewatch();
}

void StackAnchorWatcher::onDirectoryChanged() {
    rewatch();
    m_debounce.start(); // restarts: one signal per burst
}

void StackAnchorWatcher::rewatch() {
    const QStringList watched = m_watcher.directories();
    for (const QString &path : std::as_const(m_paths)) {
        if (!watched.contains(path) && QFileInfo(path).isDir()) {
            m_watcher.addPath(path);
        }
    }
}

} // namespace fluctus::storage
