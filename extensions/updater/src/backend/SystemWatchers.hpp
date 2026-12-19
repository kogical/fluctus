// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/PacmanLogParser.hpp"

#include <QFileSystemWatcher>
#include <QObject>
#include <QSocketNotifier>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <cstdint>
#include <memory>

struct sd_journal;

namespace fluctus::updater::backend {

/// Event-driven Linux watchers for pacman (`inotify` via `QFileSystemWatcher` on `/var/lib/pacman`
/// and `/var/log/pacman.log`) and Flatpak (`sd-journal` fd integrated into Qt's event loop via
/// `QSocketNotifier`). Zero polling while idle, zero root privileges required.
class SystemWatchers final : public QObject {
    Q_OBJECT

public:
    struct Paths {
        QString pacmanDir;
        QString pacmanLogPath;
        QString pacmanCacheDir;
        QString modulesDir;
        QString runningReleaseOverride;
        std::int64_t bootUtcOverride{0};
        bool enableJournal{true};
    };

    explicit SystemWatchers(QObject *parent = nullptr);
    explicit SystemWatchers(Paths paths, QObject *parent = nullptr);
    ~SystemWatchers() override;

    SystemWatchers(const SystemWatchers &) = delete;
    SystemWatchers &operator=(const SystemWatchers &) = delete;
    SystemWatchers(SystemWatchers &&) = delete;
    SystemWatchers &operator=(SystemWatchers &&) = delete;

    /// Initializes history from existing `pacman.log` and `sd-journal`, then starts live watchers.
    void start();

    [[nodiscard]] bool isPacmanLocked() const noexcept { return m_pacmanLocked; }
    [[nodiscard]] std::int64_t lastPacmanUpdateUtc() const noexcept {
        return core::effectiveLastPacmanUpdateUtc(m_pacmanState);
    }
    [[nodiscard]] std::int64_t lastAurUpdateUtc() const noexcept {
        return m_pacmanState.lastAurUpgradeUtc;
    }
    [[nodiscard]] std::int64_t lastFlatpakUpdateUtc() const noexcept {
        return m_lastFlatpakUpdateUtc;
    }
    [[nodiscard]] std::int64_t latestUpdateUtc() const noexcept;
    [[nodiscard]] const core::RebootStatus &rebootStatus() const noexcept { return m_rebootStatus; }

Q_SIGNALS:
    void pacmanLockChanged(bool locked);
    void pacmanTransactionStarted();
    void pacmanPackagesUpgraded(const QStringList &packages);
    void pacmanCacheActivity(const QStringList &downloadingPackages, const QStringList &downloadedPackages);
    void pacmanUpgradeDetected(qint64 timestampUtc, int upgradedCount);
    void flatpakUpdateDetected(qint64 timestampUtc, const QString &ref);
    void rebootStatusChanged();

private Q_SLOTS:
    void onDirectoryChanged(const QString &path);
    void onLogFileChanged(const QString &path);
    void readAppendedPacmanLog();
    void scanPacmanCache();
    void onJournalActivated();

private:
    static Paths defaultPaths();

    void loadInitialPacmanLog();
    void ensureLogWatch();
    void updateLockState();
    void refreshRebootStatus();

    void initJournalWatcher();
    void closeJournal();
    void readInitialFlatpakHistory();

    Paths m_paths;
    QFileSystemWatcher m_watcher;
    QTimer m_logDebounceTimer;
    QTimer m_cacheScanTimer;

    core::PacmanLogState m_pacmanState;
    core::RebootStatus m_rebootStatus;
    qint64 m_pacmanLogOffset{0};
    bool m_pacmanLocked{false};
    std::int64_t m_lockAcquiredUtc{0};
    QString m_runningRelease;
    QString m_runningKernelPkgbase;
    std::int64_t m_bootUtc{0};

    sd_journal *m_journal{nullptr};
    std::unique_ptr<QSocketNotifier> m_journalNotifier;
    std::int64_t m_lastFlatpakUpdateUtc{0};
};

} // namespace fluctus::updater::backend
