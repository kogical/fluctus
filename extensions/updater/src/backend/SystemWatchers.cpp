// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/SystemWatchers.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

#include <sys/utsname.h>
#include <systemd/sd-journal.h>

namespace fluctus::updater::backend {

namespace {

constexpr std::string_view kFlatpakDeployMessageId = "MESSAGE_ID=c7b39b1e006b464599465e105b361485";

[[nodiscard]] QString readJournalField(sd_journal *journal, const char *field) {
    const void *data = nullptr;
    std::size_t length = 0;
    if (sd_journal_get_data(journal, field, &data, &length) < 0 || data == nullptr) {
        return {};
    }
    const std::string_view full(static_cast<const char *>(data), length);
    const std::size_t eq = full.find('=');
    if (eq == std::string_view::npos || eq + 1 >= full.size()) {
        return {};
    }
    const std::string_view val = full.substr(eq + 1);
    return QString::fromUtf8(val.data(), static_cast<qsizetype>(val.size()));
}

[[nodiscard]] std::int64_t readJournalRealtimeSeconds(sd_journal *journal) {
    std::uint64_t usec = 0;
    if (sd_journal_get_realtime_usec(journal, &usec) < 0) {
        return 0;
    }
    return static_cast<std::int64_t>(usec / 1'000'000ULL);
}

[[nodiscard]] bool isFlatpakDeployUpdate(sd_journal *journal) {
    const QString op = readJournalField(journal, "OPERATION");
    return op == QStringLiteral("deploy update");
}

[[nodiscard]] QString detectRunningKernelRelease() {
    utsname u{};
    if (uname(&u) == 0) {
        return QString::fromLocal8Bit(u.release);
    }
    return {};
}

[[nodiscard]] std::int64_t detectBootUtc() {
    QFile uptimeFile(QStringLiteral("/proc/uptime"));
    if (!uptimeFile.open(QIODevice::ReadOnly)) {
        return 0;
    }
    const QByteArray raw = uptimeFile.readAll().trimmed();
    const qsizetype sp = raw.indexOf(' ');
    const QByteArray firstToken = sp > 0 ? raw.left(sp) : raw;
    bool ok = false;
    const double uptimeSec = firstToken.toDouble(&ok);
    if (!ok || uptimeSec < 0.0) {
        return 0;
    }
    const std::int64_t nowUtc = QDateTime::currentSecsSinceEpoch();
    return nowUtc - static_cast<std::int64_t>(std::llround(uptimeSec));
}

[[nodiscard]] QString readKernelPkgbase(const QString &modulesDir, const QString &release) {
    if (modulesDir.isEmpty() || release.isEmpty()) {
        return {};
    }
    QFile pkgbaseFile(QDir(modulesDir).filePath(release + QStringLiteral("/pkgbase")));
    if (!pkgbaseFile.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(pkgbaseFile.readAll()).trimmed();
}

} // namespace

SystemWatchers::Paths SystemWatchers::defaultPaths() {
    Paths p;
    const QByteArray envDir = qgetenv("FLUCTUS_UPDATER_PACMAN_DIR");
    const QByteArray envLog = qgetenv("FLUCTUS_UPDATER_PACMAN_LOG");
    const QByteArray envCache = qgetenv("FLUCTUS_UPDATER_PACMAN_CACHE");
    const QByteArray envModules = qgetenv("FLUCTUS_UPDATER_MODULES_DIR");
    const QByteArray envNoJournal = qgetenv("FLUCTUS_UPDATER_DISABLE_JOURNAL");

    p.pacmanDir = envDir.isEmpty() ? QStringLiteral("/var/lib/pacman") : QString::fromUtf8(envDir);
    p.pacmanLogPath = envLog.isEmpty() ? QStringLiteral("/var/log/pacman.log") : QString::fromUtf8(envLog);
    p.pacmanCacheDir = envCache.isEmpty() ? QStringLiteral("/var/cache/pacman/pkg") : QString::fromUtf8(envCache);
    p.modulesDir = envModules.isEmpty() ? QStringLiteral("/usr/lib/modules") : QString::fromUtf8(envModules);
    p.enableJournal = envNoJournal.isEmpty() || envNoJournal == "0";
    return p;
}

SystemWatchers::SystemWatchers(QObject *parent)
    : SystemWatchers(defaultPaths(), parent) {}

SystemWatchers::SystemWatchers(Paths paths, QObject *parent)
    : QObject(parent)
    , m_paths(std::move(paths)) {
    m_logDebounceTimer.setSingleShot(true);
    m_logDebounceTimer.setInterval(450);

    // Lightweight cache scan runs ONLY while pacman holds db.lck (0% CPU at idle).
    m_cacheScanTimer.setInterval(650);

    connect(&m_logDebounceTimer, &QTimer::timeout, this, &SystemWatchers::readAppendedPacmanLog);
    connect(&m_cacheScanTimer, &QTimer::timeout, this, &SystemWatchers::scanPacmanCache);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &SystemWatchers::onDirectoryChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &SystemWatchers::onLogFileChanged);
}

SystemWatchers::~SystemWatchers() {
    closeJournal();
}

void SystemWatchers::start() {
    m_runningRelease = m_paths.runningReleaseOverride.isEmpty()
        ? detectRunningKernelRelease()
        : m_paths.runningReleaseOverride;
    m_bootUtc = m_paths.bootUtcOverride > 0 ? m_paths.bootUtcOverride : detectBootUtc();
    m_runningKernelPkgbase = readKernelPkgbase(m_paths.modulesDir, m_runningRelease);

    loadInitialPacmanLog();
    refreshRebootStatus();
    updateLockState();

    if (QDir(m_paths.pacmanDir).exists()) {
        m_watcher.addPath(m_paths.pacmanDir);
    }
    const QString logParent = QFileInfo(m_paths.pacmanLogPath).absolutePath();
    if (!logParent.isEmpty() && QDir(logParent).exists() && logParent != m_paths.pacmanDir) {
        m_watcher.addPath(logParent);
    }
    ensureLogWatch();

    if (m_paths.enableJournal) {
        initJournalWatcher();
    }
}

std::int64_t SystemWatchers::latestUpdateUtc() const noexcept {
    return std::max({lastPacmanUpdateUtc(), m_pacmanState.lastAurUpgradeUtc, m_lastFlatpakUpdateUtc});
}

void SystemWatchers::loadInitialPacmanLog() {
    m_pacmanState = {};
    m_pacmanLogOffset = 0;

    QFile file(m_paths.pacmanLogPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = file.readAll();
    m_pacmanLogOffset = bytes.size();
    (void)core::parsePacmanLogChunk(
        std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())),
        m_pacmanState
    );
}

void SystemWatchers::ensureLogWatch() {
    if (QFileInfo::exists(m_paths.pacmanLogPath) && !m_watcher.files().contains(m_paths.pacmanLogPath)) {
        m_watcher.addPath(m_paths.pacmanLogPath);
    }
}

void SystemWatchers::updateLockState() {
    const QString lockPath = QDir(m_paths.pacmanDir).filePath(QStringLiteral("db.lck"));
    const bool locked = QFileInfo::exists(lockPath);
    if (locked == m_pacmanLocked) {
        return;
    }
    const bool wasLocked = m_pacmanLocked;
    m_pacmanLocked = locked;

    if (locked) {
        m_lockAcquiredUtc = QDateTime::currentSecsSinceEpoch();
        m_logDebounceTimer.setInterval(120);
        m_cacheScanTimer.start();
        scanPacmanCache();
    } else {
        m_cacheScanTimer.stop();
        m_logDebounceTimer.setInterval(450);
    }

    Q_EMIT pacmanLockChanged(locked);

    if (wasLocked && !locked) {
        // Transaction just released the pacman lock; read newly appended log entries promptly.
        m_logDebounceTimer.start(150);
        refreshRebootStatus();
    }
}

void SystemWatchers::refreshRebootStatus() {
    bool modulesPresent = true;
    if (!m_runningRelease.isEmpty() && !m_paths.modulesDir.isEmpty()) {
        const QString vmlinuzPath = QDir(m_paths.modulesDir)
            .filePath(m_runningRelease + QStringLiteral("/vmlinuz"));
        const QString releaseDir = QDir(m_paths.modulesDir).filePath(m_runningRelease);
        modulesPresent = QFileInfo::exists(vmlinuzPath) || QDir(releaseDir).exists();
    }

    // Refresh pkgbase if not cached yet (e.g. if modules dir existed at startup).
    if (m_runningKernelPkgbase.isEmpty()) {
        m_runningKernelPkgbase = readKernelPkgbase(m_paths.modulesDir, m_runningRelease);
    }

    const core::RebootStatus next = core::detectRebootRequired(
        m_runningRelease.toStdString(),
        modulesPresent,
        m_runningKernelPkgbase.toStdString(),
        m_bootUtc,
        m_pacmanState
    );

    if (next.required != m_rebootStatus.required
        || next.summary != m_rebootStatus.summary
        || next.reasons != m_rebootStatus.reasons) {
        m_rebootStatus = next;
        Q_EMIT rebootStatusChanged();
    }
}

void SystemWatchers::scanPacmanCache() {
    if (!m_pacmanLocked || m_paths.pacmanCacheDir.isEmpty()) {
        return;
    }
    const QDir cacheDir(m_paths.pacmanCacheDir);
    if (!cacheDir.exists()) {
        return;
    }

    QSet<QString> downloading;
    QSet<QString> downloaded;
    const QFileInfoList files = cacheDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &fi : files) {
        const QString name = fi.fileName();
        const bool isPart = name.endsWith(QStringLiteral(".part"));
        const bool recentFile = m_lockAcquiredUtc > 0
            && fi.lastModified().toSecsSinceEpoch() >= (m_lockAcquiredUtc - 5);
        if (!isPart && !recentFile) {
            continue;
        }
        bool downloadingPart = false;
        const std::string pkg = core::parsePacmanCachePackageName(name.toStdString(), downloadingPart);
        if (pkg.empty()) {
            continue;
        }
        const QString qPkg = QString::fromStdString(pkg);
        if (downloadingPart) {
            downloading.insert(qPkg);
        } else {
            downloaded.insert(qPkg);
        }
    }

    Q_EMIT pacmanCacheActivity(
        QStringList(downloading.cbegin(), downloading.cend()),
        QStringList(downloaded.cbegin(), downloaded.cend())
    );
}

void SystemWatchers::onDirectoryChanged(const QString &path) {
    if (path == m_paths.pacmanDir) {
        updateLockState();
    }
    const QString logParent = QFileInfo(m_paths.pacmanLogPath).absolutePath();
    if (path == logParent) {
        ensureLogWatch();
        m_logDebounceTimer.start();
    }
}

void SystemWatchers::onLogFileChanged(const QString &path) {
    if (path != m_paths.pacmanLogPath) {
        return;
    }
    // Re-add watch in case logrotate replaced the inode.
    ensureLogWatch();
    m_logDebounceTimer.start();
}

void SystemWatchers::readAppendedPacmanLog() {
    QFile file(m_paths.pacmanLogPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const qint64 currentSize = file.size();
    if (currentSize < m_pacmanLogOffset) {
        // File was truncated or rotated — start from the beginning of the new file.
        m_pacmanLogOffset = 0;
        m_pacmanState.fullUpgradePending = false;
        m_pacmanState.currentTransactionUpgrades = 0;
    }
    if (currentSize == m_pacmanLogOffset) {
        return;
    }

    if (!file.seek(m_pacmanLogOffset)) {
        return;
    }
    const QByteArray chunk = file.readAll();
    m_pacmanLogOffset = file.pos();

    const core::PacmanLogChunkResult res = core::parsePacmanLogChunk(
        std::string_view(chunk.constData(), static_cast<std::size_t>(chunk.size())),
        m_pacmanState
    );

    if (res.sawTransactionStarted) {
        Q_EMIT pacmanTransactionStarted();
    }
    if (!res.upgradedPackages.empty()) {
        QStringList upgraded;
        upgraded.reserve(static_cast<qsizetype>(res.upgradedPackages.size()));
        for (const auto &pkg : res.upgradedPackages) {
            upgraded.append(QString::fromStdString(pkg));
        }
        Q_EMIT pacmanPackagesUpgraded(upgraded);
    }

    if (res.sawTransactionCompleted) {
        refreshRebootStatus();
        const std::int64_t ts = res.latestEventUtc > 0 ? res.latestEventUtc : lastPacmanUpdateUtc();
        Q_EMIT pacmanUpgradeDetected(static_cast<qint64>(ts), res.upgradedInChunk);
    }
}

void SystemWatchers::initJournalWatcher() {
    closeJournal();

    // Open local system + user journals (readable without root for the user's session + systemd-journal group).
    if (sd_journal_open(&m_journal, SD_JOURNAL_LOCAL_ONLY) < 0 || m_journal == nullptr) {
        m_journal = nullptr;
        return;
    }

    if (sd_journal_add_match(m_journal, kFlatpakDeployMessageId.data(), kFlatpakDeployMessageId.size()) < 0) {
        closeJournal();
        return;
    }

    readInitialFlatpakHistory();

    // Position cursor at the tail so the notifier only fires on newly arriving entries.
    sd_journal_seek_tail(m_journal);
    (void)sd_journal_previous(m_journal);

    const int fd = sd_journal_get_fd(m_journal);
    if (fd < 0) {
        closeJournal();
        return;
    }

    m_journalNotifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read, this);
    connect(m_journalNotifier.get(), &QSocketNotifier::activated, this, &SystemWatchers::onJournalActivated);
}

void SystemWatchers::readInitialFlatpakHistory() {
    if (m_journal == nullptr) {
        return;
    }
    if (sd_journal_seek_tail(m_journal) < 0) {
        return;
    }

    // Walk backward up to 256 Flatpak events to find the most recent actual `deploy update`.
    for (int scanned = 0; scanned < 256 && sd_journal_previous(m_journal) > 0; ++scanned) {
        if (isFlatpakDeployUpdate(m_journal)) {
            const std::int64_t ts = readJournalRealtimeSeconds(m_journal);
            if (ts > m_lastFlatpakUpdateUtc) {
                m_lastFlatpakUpdateUtc = ts;
            }
            break;
        }
    }
}

void SystemWatchers::onJournalActivated() {
    if (m_journal == nullptr) {
        return;
    }
    const int status = sd_journal_process(m_journal);
    if (status != SD_JOURNAL_APPEND && status != SD_JOURNAL_INVALIDATE) {
        return;
    }

    while (sd_journal_next(m_journal) > 0) {
        if (isFlatpakDeployUpdate(m_journal)) {
            const std::int64_t ts = readJournalRealtimeSeconds(m_journal);
            if (ts > m_lastFlatpakUpdateUtc) {
                m_lastFlatpakUpdateUtc = ts;
            }
            const QString ref = readJournalField(m_journal, "REF");
            Q_EMIT flatpakUpdateDetected(static_cast<qint64>(ts), ref);
        }
    }
}

void SystemWatchers::closeJournal() {
    m_journalNotifier.reset();
    if (m_journal != nullptr) {
        sd_journal_close(m_journal);
        m_journal = nullptr;
    }
}

} // namespace fluctus::updater::backend
