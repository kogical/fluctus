// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <unordered_set>
#include <vector>

namespace fluctus::updater::backend {

/// Asynchronous, unprivileged checker for pending Pacman, AUR (`paru`), and Flatpak updates,
/// enriched with local `pacman` ownership metadata and Arch Security Tracker advisories.
class UpdateChecker final : public QObject {
    Q_OBJECT

public:
    explicit UpdateChecker(QObject *parent = nullptr);
    ~UpdateChecker() override;

    UpdateChecker(const UpdateChecker &) = delete;
    UpdateChecker &operator=(const UpdateChecker &) = delete;
    UpdateChecker(UpdateChecker &&) = delete;
    UpdateChecker &operator=(UpdateChecker &&) = delete;

    [[nodiscard]] bool isRunning() const noexcept { return m_running; }

    /// Starts an asynchronous check pass (no-op if one is already running).
    void checkNow(bool checkAur = true, bool checkFlatpak = true, bool checkSecurity = true);

    /// Parses Arch Security Tracker JSON (`https://security.archlinux.org/json`).
    [[nodiscard]] static std::vector<core::SecurityAdvisory> parseSecurityTrackerJson(const QByteArray &json);

Q_SIGNALS:
    void checkStarted();
    void checkFinished(const fluctus::updater::core::FilterResult &result);

private:
    void spawnProcess(
        const QString &program,
        const QStringList &args,
        std::function<void(const QByteArray &stdoutData, int exitCode)> onDone
    );
    void fetchSecurityTrackerIfNeeded();
    void finishOneTask();
    void finalizePass();
    void cancelActiveProcesses();

    QNetworkAccessManager m_nam;
    std::vector<QPointer<QProcess>> m_activeProcesses;
    bool m_running{false};
    int m_remainingTasks{0};
    std::uint64_t m_generation{0};

    // Per-pass accumulator
    std::vector<core::PendingPackage> m_pacmanPending;
    std::vector<core::PendingPackage> m_aurPending;
    std::vector<core::PendingPackage> m_flatpakPending;
    std::unordered_set<std::string> m_explicitPackages;
    std::unordered_set<std::string> m_desktopAppPackages;

    // Cached Arch Security Tracker advisories (refreshed at most every 6 hours)
    std::vector<core::SecurityAdvisory> m_cachedAdvisories;
    std::int64_t m_advisoriesFetchedUtc{0};
};

} // namespace fluctus::updater::backend
