// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace fluctus::storage {

/// Notices changes under the stacks directory (an anchor deleted, or the directory or one of
/// its two parents removed and recreated) and emits `anchorsMayHaveChanged()` once per burst.
/// It only reports; the owner decides what to do (typically: queue a heal for every stack
/// whose anchor is missing). TasksModel does not watch files, and the pin's `launcherUrl` does
/// not change when its file disappears, so nothing else would notice.
class StackAnchorWatcher : public QObject {
    Q_OBJECT

public:
    explicit StackAnchorWatcher(const QString &stacksDir, int debounceMs = 150, QObject *parent = nullptr);

Q_SIGNALS:
    void anchorsMayHaveChanged();

private:
    void onDirectoryChanged();
    void rewatch();

    QFileSystemWatcher m_watcher;
    QStringList m_paths; ///< stacks dir, then its parent and grandparent
    QTimer m_debounce;
};

} // namespace fluctus::storage
