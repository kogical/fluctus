// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace fluctus::storage {

/// Notices changes in the stacks directory (an anchor deleted, or the directory itself removed and
/// recreated) and emits `anchorsMayHaveChanged()` once per burst. It only reports; the owner
/// decides what to do (typically: queue a heal for every stack whose anchor is missing).
/// TasksModel does not watch files, and the pin's `launcherUrl` does not change when its file
/// disappears, so nothing else would notice.
///
/// Only the stacks directory and its parent are watched, never the data home above them, which
/// other apps write to all the time. When the parent is removed too, the watch lapses until
/// `rewatch()` is called after the directories exist again (the owner does so after a heal).
class StackAnchorWatcher : public QObject {
    Q_OBJECT

public:
    explicit StackAnchorWatcher(const QString &stacksDir, int debounceMs = 150, QObject *parent = nullptr);

    /// Adds back the watched directories that exist now and are not watched yet.
    void rewatch();

Q_SIGNALS:
    void anchorsMayHaveChanged();

private:
    void onDirectoryChanged();

    QFileSystemWatcher m_watcher;
    QStringList m_paths; ///< stacks dir, then its parent
    QTimer m_debounce;
};

} // namespace fluctus::storage
