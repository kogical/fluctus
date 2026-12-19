// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/UpdaterApplet.hpp"

#include "core/MascotPack.hpp"
#include "core/MoodEngine.hpp"
#include "core/PackageFilter.hpp"

#include "FluctusGlass/GlassProtocol.hpp"
#include "FluctusGlass/GlassRequest.hpp"

#include <KTerminalLauncherJob>

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusServiceWatcher>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>

#include <algorithm>
#include <string>
#include <string_view>

namespace fluctus::updater::backend {

namespace {

[[nodiscard]] QString formatRelativeAge(std::int64_t lastUtc, std::int64_t nowUtc) {
    if (lastUtc <= 0) {
        return QStringLiteral("never");
    }
    const std::int64_t diff = std::max<std::int64_t>(0, nowUtc - lastUtc);
    if (diff < 60) {
        return QStringLiteral("just now");
    }
    if (diff < 3600) {
        const auto mins = static_cast<int>(diff / 60);
        return mins == 1 ? QStringLiteral("1 minute ago") : QStringLiteral("%1 minutes ago").arg(mins);
    }
    if (diff < 86400) {
        const auto hrs = static_cast<int>(diff / 3600);
        return hrs == 1 ? QStringLiteral("1 hour ago") : QStringLiteral("%1 hours ago").arg(hrs);
    }
    const auto days = static_cast<int>(diff / 86400);
    return days == 1 ? QStringLiteral("1 day ago") : QStringLiteral("%1 days ago").arg(days);
}

[[nodiscard]] QString shellSingleQuote(const QString &input) {
    QString escaped = input;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

const QString kFluctusGlassId = QStringLiteral("fluctusglass");

[[nodiscard]] bool effectInstalled(const QString &id) {
    const QStringList pluginDirs = QCoreApplication::libraryPaths();
    return std::ranges::any_of(pluginDirs, [&id](const QString &dir) {
        const QDir effects(dir + QStringLiteral("/kwin/effects/plugins"));
        return !effects.entryList({id + QStringLiteral(".*")}, QDir::Files).isEmpty();
    });
}

[[nodiscard]] int detectGlassState() {
    if (fluctus::glass::GlassRequest::serviceRegistered()) {
        return 2;
    }
    return effectInstalled(kFluctusGlassId) ? 1 : 0;
}

// Flatpak logs one `deploy update` journal entry per ref and nothing when the transaction ends,
// so an update counts as running until the journal has been quiet for a while. Downloading a
// large runtime can take a minute between two entries.
constexpr int kFlatpakQuietMs = 60'000;
// Once every pending app is deployed, only a trailing runtime or extension can still follow.
constexpr int kFlatpakSettleMs = 5'000;

} // namespace

UpdaterApplet::UpdaterApplet(QObject *parent, const KPluginMetaData &data, const QVariantList &args)
    : Plasma::Applet(parent, data, args)
    , m_updatesModel(std::make_unique<UpdateListModel>())
    , m_watchers(std::make_unique<SystemWatchers>())
    , m_checker(std::make_unique<UpdateChecker>())
    , m_packManager(std::make_unique<PackManager>()) {
    m_checkTimer.setInterval(30 * 60 * 1000);
    connect(&m_checkTimer, &QTimer::timeout, this, &UpdaterApplet::checkNow);

    // Refresh relative timestamps ("3 hours ago", celebration expiry) without running external processes.
    m_clockTimer.setInterval(15 * 60 * 1000);
    connect(&m_clockTimer, &QTimer::timeout, this, &UpdaterApplet::recomputeMoodAndVisuals);

    m_postUpdateCheckTimer.setSingleShot(true);
    m_postUpdateCheckTimer.setInterval(1500);
    connect(&m_postUpdateCheckTimer, &QTimer::timeout, this, &UpdaterApplet::checkNow);

    m_previewInstallTimer.setInterval(650);
    connect(&m_previewInstallTimer, &QTimer::timeout, this, &UpdaterApplet::advancePreviewInstallAnimation);

    m_flatpakSettleTimer.setSingleShot(true);
    connect(&m_flatpakSettleTimer, &QTimer::timeout, this, &UpdaterApplet::finishFlatpakUpdate);

    connect(m_watchers.get(), &SystemWatchers::pacmanLockChanged, this, [this](bool locked) {
        if (locked) {
            m_liveDownloading.clear();
            m_liveInstalling.clear();
            m_liveInstalled.clear();
            m_alpmTransactionActive = false;
        } else {
            m_liveDownloading.clear();
            m_liveInstalling.clear();
            m_alpmTransactionActive = false;
        }
        syncLiveInstallStates();
        recomputeMoodAndVisuals();
        if (!locked) {
            m_postUpdateCheckTimer.start();
        }
    });
    connect(m_watchers.get(), &SystemWatchers::pacmanTransactionStarted, this, [this]() {
        m_alpmTransactionActive = true;
        advanceLiveInstallingCursor();
        syncLiveInstallStates();
    });
    connect(m_watchers.get(), &SystemWatchers::pacmanPackagesUpgraded, this, [this](const QStringList &packages) {
        m_alpmTransactionActive = true;
        for (const QString &pkg : packages) {
            const std::string name = pkg.toStdString();
            m_liveInstalled.insert(name);
            m_liveDownloading.erase(name);
            m_liveInstalling.erase(name);
        }
        advanceLiveInstallingCursor();
        syncLiveInstallStates();
    });
    connect(m_watchers.get(), &SystemWatchers::pacmanCacheActivity,
            this, [this](const QStringList &downloading, const QStringList & /*downloaded*/) {
        m_liveDownloading.clear();
        for (const QString &pkg : downloading) {
            const std::string name = pkg.toStdString();
            if (!m_liveInstalled.contains(name) && !m_liveInstalling.contains(name)) {
                m_liveDownloading.insert(name);
            }
        }
        syncLiveInstallStates();
    });
    connect(m_watchers.get(), &SystemWatchers::rebootStatusChanged, this, &UpdaterApplet::recomputeMoodAndVisuals);
    connect(m_watchers.get(), &SystemWatchers::pacmanUpgradeDetected, this, [this](qint64 /*ts*/, int /*count*/) {
        ++m_quipSeed;
        m_pendingCompletionRipple = true;
        recomputeMoodAndVisuals();
        m_postUpdateCheckTimer.start();
    });
    connect(m_watchers.get(), &SystemWatchers::flatpakUpdateDetected, this, [this](qint64 /*ts*/, const QString &ref) {
        onFlatpakRefDeployed(ref);
    });

    connect(m_checker.get(), &UpdateChecker::checkStarted, this, &UpdaterApplet::checkingChanged);
    connect(m_checker.get(), &UpdateChecker::checkFinished, this, [this](const core::FilterResult &result) {
        m_lastFilter = result;
        const bool locked = liveUpdateInProgress();
        if (!locked) {
            m_liveDownloading.clear();
            m_liveInstalling.clear();
            m_liveInstalled.clear();
            m_alpmTransactionActive = false;
        }
        if (!m_previewMode) {
            m_updatesModel->setEntries(result.notableEntries);
            syncLiveInstallStates();
        }
        Q_EMIT checkingChanged();
        recomputeMoodAndVisuals();

        // Fire the completion ripple strictly ONCE, only after all updates have finished installing
        // and the post-update check confirms 0 pending (all caught up or reboot waiting).
        if (!m_previewMode && m_pendingCompletionRipple && !locked) {
            m_pendingCompletionRipple = false;
            if (result.totalPending == 0) {
                Q_EMIT updateCompletedRipple();
            }
        }
    });

    connect(m_packManager.get(), &PackManager::packsChanged, this, [this]() {
        Q_EMIT packStateChanged();
        recomputeMoodAndVisuals();
    });
}

UpdaterApplet::~UpdaterApplet() = default;

void UpdaterApplet::init() {
    Plasma::Applet::init();
    m_watchers->start();

    m_glassWatcher = std::make_unique<QDBusServiceWatcher>(
        QString(fluctus::glass::protocol::kService),
        QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForOwnerChange
    );
    connect(m_glassWatcher.get(), &QDBusServiceWatcher::serviceOwnerChanged,
            this, &UpdaterApplet::refreshGlassEffectState);
    m_glassEffectState = detectGlassState();

    recomputeMoodAndVisuals();

    m_checkTimer.start();
    m_clockTimer.start();
    checkNow();
}

void UpdaterApplet::refreshGlassEffectState() {
    const int state = detectGlassState();
    if (state == m_glassEffectState) {
        return;
    }
    m_glassEffectState = state;
    Q_EMIT glassEffectStateChanged();
}

void UpdaterApplet::setFluctusGlassEnabled(bool enabled) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"),
        enabled ? QStringLiteral("loadEffect") : QStringLiteral("unloadEffect")
    );
    message << kFluctusGlassId;
    QDBusConnection::sessionBus().asyncCall(message);
}

void UpdaterApplet::openDesktopEffectsSettings() const {
    QProcess::startDetached(QStringLiteral("systemsettings"), {QStringLiteral("kcm_kwin_effects")});
}

void UpdaterApplet::copyToClipboard(const QString &text) const {
    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

QString UpdaterApplet::updateRunnerLabel() const {
    return runnerLabelForApp(m_updateExecutable, m_updateArgs, m_updateAppLabel);
}

QString UpdaterApplet::runnerLabelForApp(
    const QString &executable,
    const QString &args,
    const QString &customLabel
) const {
    if (!customLabel.trimmed().isEmpty()) {
        return customLabel.trimmed();
    }
    const QString exe = executable.trimmed();
    if (exe.isEmpty()) {
        return QStringLiteral("terminal");
    }
    const QString base = QFileInfo(exe).fileName();
    if (base == QStringLiteral("cachyos-pi")) {
        return QStringLiteral("CachyOS PI");
    }
    if (base == QStringLiteral("plasma-discover")) {
        return QStringLiteral("Discover");
    }
    if (base == QStringLiteral("octopi")) {
        return QStringLiteral("Octopi");
    }
    if (base == QStringLiteral("bauh")) {
        return QStringLiteral("bauh");
    }
    if (base == QStringLiteral("pamac-manager")) {
        return QStringLiteral("Pamac");
    }
    const QString combined = args.trimmed().isEmpty() ? exe : (exe + QLatin1Char(' ') + args.trimmed());
    return QString::fromStdString(core::extractUpdateRunnerLabel(combined.toStdString()));
}

QVariantList UpdaterApplet::detectedUpdateApps() const {
    QVariantList list;
    auto addIfFound = [&list](
                          const QString &binary,
                          const QString &name,
                          const QString &args,
                          const QString &label,
                          bool terminal,
                          const QString &description
                      ) {
        if (QStandardPaths::findExecutable(binary).isEmpty()) {
            return;
        }
        list.append(QVariantMap{
            {QStringLiteral("name"), name},
            {QStringLiteral("executable"), binary},
            {QStringLiteral("args"), args},
            {QStringLiteral("label"), label},
            {QStringLiteral("terminal"), terminal},
            {QStringLiteral("description"), description},
        });
    };

    const bool hasFlatpak = !QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty();
    addIfFound(
        QStringLiteral("cachyos-pi"),
        QStringLiteral("CachyOS Package Installer"),
        QString(),
        QStringLiteral("CachyOS PI"),
        false,
        QStringLiteral("Opens CachyOS Package Installer directly.")
    );
    addIfFound(
        QStringLiteral("plasma-discover"),
        QStringLiteral("Discover (Updates)"),
        QStringLiteral("--mode update"),
        QStringLiteral("Discover"),
        false,
        QStringLiteral("Opens KDE Discover straight to the Updates tab.")
    );
    addIfFound(
        QStringLiteral("octopi"),
        QStringLiteral("Octopi"),
        QString(),
        QStringLiteral("Octopi"),
        false,
        QStringLiteral("Opens the Octopi graphical package manager.")
    );
    addIfFound(
        QStringLiteral("paru"),
        hasFlatpak ? QStringLiteral("paru & flatpak (terminal)") : QStringLiteral("paru (terminal)"),
        hasFlatpak ? QStringLiteral("-Syu && flatpak update") : QStringLiteral("-Syu"),
        hasFlatpak ? QStringLiteral("paru & flatpak") : QStringLiteral("paru"),
        true,
        QStringLiteral("Runs paru -Syu in your terminal so you can review PKGBUILDs and confirm.")
    );
    addIfFound(
        QStringLiteral("yay"),
        hasFlatpak ? QStringLiteral("yay & flatpak (terminal)") : QStringLiteral("yay (terminal)"),
        hasFlatpak ? QStringLiteral("-Syu && flatpak update") : QStringLiteral("-Syu"),
        hasFlatpak ? QStringLiteral("yay & flatpak") : QStringLiteral("yay"),
        true,
        QStringLiteral("Runs yay -Syu in your terminal.")
    );
    addIfFound(
        QStringLiteral("topgrade"),
        QStringLiteral("Topgrade (terminal)"),
        QString(),
        QStringLiteral("Topgrade"),
        true,
        QStringLiteral("Runs Topgrade in your terminal to update every tool at once.")
    );
    addIfFound(
        QStringLiteral("pacman"),
        QStringLiteral("pacman (terminal)"),
        QStringLiteral("-Syu"),
        QStringLiteral("pacman"),
        true,
        QStringLiteral("Runs sudo pacman -Syu in your terminal.")
    );
    return list;
}

void UpdaterApplet::setPreviewMode(bool enabled) {
    if (m_previewMode == enabled) {
        return;
    }
    m_previewMode = enabled;
    if (m_previewMode) {
        m_previewInstallTick = 0;
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    } else {
        m_previewInstallTimer.stop();
        m_updatesModel->setEntries(m_lastFilter.notableEntries);
        syncLiveInstallStates();
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    Q_EMIT checkingChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::setPreviewMood(int mood) {
    const int clamped = std::clamp(mood, 0, 6);
    const auto target = static_cast<core::Mood>(clamped);
    if (m_previewMood == target && m_previewMode && !m_previewRebootRequired) {
        return;
    }
    m_previewMood = target;
    m_previewCircuitBreaker = false;
    m_previewRebootRequired = false;
    m_previewInstallTick = 0;
    if (target == core::Mood::Happy || target == core::Mood::Celebrating) {
        m_previewPendingCount = 0;
        m_previewCriticalCves = 0;
    } else if (m_previewPendingCount == 0) {
        m_previewPendingCount = target == core::Mood::Dramatic ? 64 : 14;
    }
    if (m_previewMode) {
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::setPreviewPendingCount(int count) {
    const int clamped = std::clamp(count, 0, 300);
    if (m_previewPendingCount == clamped) {
        return;
    }
    m_previewPendingCount = clamped;
    m_previewCircuitBreaker = (clamped >= m_thresholds.circuitBreakerTotal);
    m_previewInstallTick = 0;
    if (m_previewMode) {
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::setPreviewCriticalCves(int count) {
    const int clamped = std::clamp(count, 0, 5);
    if (m_previewCriticalCves == clamped) {
        return;
    }
    m_previewCriticalCves = clamped;
    if (clamped > 0 && m_previewPendingCount == 0) {
        m_previewPendingCount = 8;
    }
    if (m_previewMode) {
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::setPreviewCircuitBreaker(bool tripped) {
    if (m_previewCircuitBreaker == tripped) {
        return;
    }
    m_previewCircuitBreaker = tripped;
    if (tripped) {
        m_previewMood = core::Mood::Dramatic;
        m_previewRebootRequired = false;
        m_previewPendingCount = std::max(m_previewPendingCount, 247);
    }
    if (m_previewMode) {
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::setPreviewRebootRequired(bool required) {
    if (m_previewRebootRequired == required) {
        return;
    }
    m_previewRebootRequired = required;
    if (required && m_previewPendingCount > 0 && m_previewMood != core::Mood::Updating) {
        m_previewPendingCount = 0;
        m_previewCriticalCves = 0;
        m_previewCircuitBreaker = false;
    }
    if (m_previewMode) {
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
    }
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::applyPreviewScenario(const QString &scenario) {
    m_previewMode = true;
    m_previewCircuitBreaker = false;
    m_previewCriticalCves = 0;
    m_previewRebootRequired = false;
    m_previewInstallTick = 0;

    if (scenario == QStringLiteral("updating")) {
        m_previewMood = core::Mood::Updating;
        m_previewPendingCount = 18;
    } else if (scenario == QStringLiteral("celebrating")) {
        m_previewMood = core::Mood::Celebrating;
        m_previewPendingCount = 0;
        Q_EMIT updateCompletedRipple();
    } else if (scenario == QStringLiteral("reboot_waiting")) {
        m_previewMood = core::Mood::Celebrating;
        m_previewPendingCount = 0;
        m_previewRebootRequired = true;
        Q_EMIT updateCompletedRipple();
    } else if (scenario == QStringLiteral("happy")) {
        m_previewMood = core::Mood::Happy;
        m_previewPendingCount = 0;
    } else if (scenario == QStringLiteral("curious")) {
        m_previewMood = core::Mood::Curious;
        m_previewPendingCount = 9;
    } else if (scenario == QStringLiteral("bored")) {
        m_previewMood = core::Mood::Bored;
        m_previewPendingCount = 28;
    } else if (scenario == QStringLiteral("sad")) {
        m_previewMood = core::Mood::Sad;
        m_previewPendingCount = 74;
    } else if (scenario == QStringLiteral("dramatic")) {
        m_previewMood = core::Mood::Dramatic;
        m_previewPendingCount = 112;
    } else if (scenario == QStringLiteral("critical_cve")) {
        m_previewMood = core::Mood::Dramatic;
        m_previewPendingCount = 16;
        m_previewCriticalCves = 2;
    } else if (scenario == QStringLiteral("circuit_breaker")) {
        m_previewMood = core::Mood::Dramatic;
        m_previewPendingCount = 247;
        m_previewCriticalCves = 3;
        m_previewCircuitBreaker = true;
    }

    rebuildPreviewData();
    m_updatesModel->setEntries(m_previewFilter.notableEntries);
    updatePreviewInstallTimer();
    Q_EMIT previewChanged();
    Q_EMIT checkingChanged();
    recomputeMoodAndVisuals();
}

void UpdaterApplet::replayUpdateAnimation() {
    applyPreviewScenario(QStringLiteral("updating"));
}

void UpdaterApplet::triggerCompletionRipple() {
    Q_EMIT updateCompletedRipple();
}

void UpdaterApplet::requestReboot() const {
    // Opens KDE Plasma's standard abortable confirmation screen (never force-reboots).
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.LogoutPrompt"),
        QStringLiteral("/LogoutPrompt"),
        QStringLiteral("org.kde.LogoutPrompt"),
        QStringLiteral("promptReboot")
    );
    QDBusConnection::sessionBus().asyncCall(message);
}

QString UpdaterApplet::rebootSummary() const {
    if (m_previewMode) {
        return m_previewRebootRequired ? QStringLiteral("Kernel & systemd updated") : QString();
    }
    if (!m_watchers || !m_watchers->rebootStatus().required) {
        return {};
    }
    return QString::fromStdString(m_watchers->rebootStatus().summary);
}

QString UpdaterApplet::spriteUrlForMood(int mood) const {
    const auto clamped = static_cast<core::Mood>(std::clamp(mood, 0, 6));
    if (const auto pack = m_packManager ? m_packManager->findPack(m_activePackId) : std::nullopt) {
        return PackManager::spriteUrlForMood(*pack, clamped).toString();
    }
    return {};
}

bool UpdaterApplet::isSpriteAnimatedForMood(int mood) const {
    const auto clamped = static_cast<core::Mood>(std::clamp(mood, 0, 6));
    if (const auto pack = m_packManager ? m_packManager->findPack(m_activePackId) : std::nullopt) {
        return PackManager::isAnimatedSpriteUrl(PackManager::spriteUrlForMood(*pack, clamped));
    }
    return false;
}

void UpdaterApplet::rebuildPreviewData() {
    m_previewFilter = {};
    if (m_previewPendingCount <= 0) {
        return;
    }

    std::vector<core::UpdateEntry> sample;
    if (m_previewCriticalCves > 0) {
        core::UpdateEntry cve1;
        cve1.title = "openssl";
        cve1.oldVersion = "3.4.0-1";
        cve1.newVersion = "3.4.1-1";
        cve1.source = core::PackageSource::Pacman;
        cve1.cveSeverity = core::Severity::Critical;
        cve1.cveIds = {"CVE-2026-4102"};
        cve1.isSecurityFix = true;
        cve1.isVip = true;
        sample.push_back(std::move(cve1));
    }
    if (m_previewCriticalCves > 1) {
        core::UpdateEntry cve2;
        cve2.title = "libxml2";
        cve2.oldVersion = "2.13.4-1";
        cve2.newVersion = "2.13.5-1";
        cve2.source = core::PackageSource::Pacman;
        cve2.cveSeverity = core::Severity::Critical;
        cve2.cveIds = {"CVE-2026-5018"};
        cve2.isSecurityFix = true;
        sample.push_back(std::move(cve2));
    }

    auto add = [&sample](std::string title, std::string oldV, std::string newV, core::PackageSource src, int collapsed = 1, bool vip = false) {
        core::UpdateEntry e;
        e.title = std::move(title);
        e.oldVersion = std::move(oldV);
        e.newVersion = std::move(newV);
        e.source = src;
        e.collapsedCount = collapsed;
        e.isVip = vip;
        sample.push_back(std::move(e));
    };

    add("linux-cachyos", "6.12.4-1", "6.13.0-1", core::PackageSource::Pacman, 1, true);
    add("KDE Plasma", "6.8.3-1", "6.8.4-1", core::PackageSource::Pacman, 34, true);
    add("mesa", "24.3.1-1", "25.0.0-1", core::PackageSource::Pacman, 1, true);
    add("firefox", "134.0-1", "135.0-1", core::PackageSource::Pacman, 1, true);
    add("neovim", "0.10.3-1", "0.11.0-1", core::PackageSource::Pacman);
    add("docker", "27.4.0-1", "27.5.1-1", core::PackageSource::Pacman, 1, true);
    add("paru", "2.0.4-1", "2.1.0-1", core::PackageSource::Aur);
    add("org.gimp.GIMP", "3.0.2", "3.0.4", core::PackageSource::Flatpak);
    add("org.localsend.localsend_app", "1.16.1", "1.17.0", core::PackageSource::Flatpak);

    const int visibleCap = std::min(static_cast<int>(sample.size()), std::max(1, m_previewPendingCount));
    sample.resize(static_cast<std::size_t>(visibleCap));

    m_previewFilter.totalPending = m_previewPendingCount;
    m_previewFilter.flatpakCount = m_previewPendingCount >= 6 ? 2 : 0;
    m_previewFilter.aurCount = m_previewPendingCount >= 4 ? 1 : 0;
    m_previewFilter.pacmanCount = std::max(0, m_previewPendingCount - m_previewFilter.flatpakCount - m_previewFilter.aurCount);
    m_previewFilter.criticalCveCount = m_previewCriticalCves;
    m_previewFilter.highCveCount = m_previewMood >= core::Mood::Bored && m_previewCriticalCves == 0 ? 1 : 0;
    m_previewFilter.totalCveCount = m_previewFilter.criticalCveCount + m_previewFilter.highCveCount;
    m_previewFilter.hiddenLibraryCount = std::max(0, m_previewPendingCount - visibleCap);
    m_previewFilter.notableEntries = std::move(sample);
}

void UpdaterApplet::updatePreviewInstallTimer() {
    const bool shouldAnimate = m_previewMode
        && m_previewMood == core::Mood::Updating
        && m_updatesModel
        && m_updatesModel->count() > 0;
    if (!shouldAnimate) {
        m_previewInstallTimer.stop();
        return;
    }
    // Seed an interesting mid-update frame right away so clicking "Updating" looks alive immediately.
    if (m_previewInstallTick == 0) {
        advancePreviewInstallAnimation();
    }
    if (!m_previewInstallTimer.isActive()) {
        m_previewInstallTimer.start();
    }
}

void UpdaterApplet::advancePreviewInstallAnimation() {
    if (!m_previewMode || m_previewMood != core::Mood::Updating || !m_updatesModel || m_updatesModel->count() == 0) {
        m_previewInstallTimer.stop();
        return;
    }

    const int n = m_updatesModel->count();
    const int step = m_previewInstallTick;

    if (step > n + 1) {
        // All packages finished installing -> settle into Celebrating and ripple strictly ONCE.
        m_previewInstallTimer.stop();
        m_previewMood = core::Mood::Celebrating;
        m_previewPendingCount = 0;
        m_previewCriticalCves = 0;
        m_previewCircuitBreaker = false;
        rebuildPreviewData();
        m_updatesModel->setEntries(m_previewFilter.notableEntries);
        Q_EMIT previewChanged();
        recomputeMoodAndVisuals();
        Q_EMIT updateCompletedRipple();
        return;
    }

    for (int i = 0; i < n; ++i) {
        core::PackageInstallState st = core::PackageInstallState::Queued;
        if (i < step - 1) {
            st = core::PackageInstallState::Installed;
        } else if (i == step - 1) {
            st = core::PackageInstallState::Installing;
        } else if (i == step || i == step + 1) {
            st = core::PackageInstallState::Downloading;
        }
        m_updatesModel->setRowInstallState(i, st);
    }

    ++m_previewInstallTick;
}

void UpdaterApplet::advanceLiveInstallingCursor() {
    m_liveInstalling.clear();
    if (!m_alpmTransactionActive || !m_updatesModel) {
        return;
    }
    for (const auto &entry : m_updatesModel->entries()) {
        if (entry.source == core::PackageSource::Flatpak) {
            continue;
        }
        if (entry.memberPackages.empty()) {
            if (!m_liveInstalled.contains(entry.title)) {
                m_liveInstalling.insert(entry.title);
                m_liveDownloading.erase(entry.title);
                return;
            }
            continue;
        }
        for (const auto &pkg : entry.memberPackages) {
            if (!m_liveInstalled.contains(pkg)) {
                m_liveInstalling.insert(pkg);
                m_liveDownloading.erase(pkg);
                return;
            }
        }
    }
}

void UpdaterApplet::syncLiveInstallStates() {
    if (m_previewMode || !m_updatesModel) {
        return;
    }
    const bool active = liveUpdateInProgress();
    m_updatesModel->applyLiveInstallStates(m_liveDownloading, m_liveInstalling, m_liveInstalled, active);
}

void UpdaterApplet::onFlatpakRefDeployed(const QString &ref) {
    // One call per deployed ref. The mood, quip and post-update check change once per
    // transaction, in finishFlatpakUpdate(), so the status line does not reshuffle per ref.
    const std::string refUtf8 = ref.toStdString();
    if (const std::string_view id = core::flatpakIdFromRef(refUtf8); !id.empty()) {
        m_liveInstalled.emplace(id);
    }

    const bool started = !m_flatpakUpdateActive;
    m_flatpakUpdateActive = true;
    // A check while refs are still deploying would shrink the pending list mid-update.
    m_postUpdateCheckTimer.stop();
    m_flatpakSettleTimer.start(allPendingFlatpakAppsDeployed() ? kFlatpakSettleMs : kFlatpakQuietMs);

    syncLiveInstallStates();
    if (started) {
        recomputeMoodAndVisuals();
    }
}

void UpdaterApplet::finishFlatpakUpdate() {
    if (!m_flatpakUpdateActive) {
        return;
    }
    m_flatpakUpdateActive = false;
    ++m_quipSeed;
    m_pendingCompletionRipple = true;
    syncLiveInstallStates();
    recomputeMoodAndVisuals();
    m_postUpdateCheckTimer.start();
}

bool UpdaterApplet::allPendingFlatpakAppsDeployed() const {
    bool anyPending = false;
    for (const auto &entry : m_lastFilter.notableEntries) {
        if (entry.source != core::PackageSource::Flatpak) {
            continue;
        }
        anyPending = true;
        if (!m_liveInstalled.contains(entry.title)) {
            return false;
        }
    }
    return anyPending;
}

QString UpdaterApplet::moodKey() const {
    const auto key = core::moodKey(m_moodSnapshot.mood);
    return QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size()));
}

QString UpdaterApplet::moodLabel() const {
    const auto label = core::moodDisplayName(m_moodSnapshot.mood);
    return QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
}

QString UpdaterApplet::circuitBreakerMessage() const {
    if (!m_moodSnapshot.circuitBreakerTripped) {
        return {};
    }
    const auto &f = activeFilter();
    if (f.criticalCveCount > 0) {
        return QStringLiteral("%1 pending updates (including %2 critical CVE fixes) — huge backlog, time to update.")
            .arg(f.totalPending)
            .arg(f.criticalCveCount);
    }
    return QStringLiteral("%1 pending updates — huge backlog, time to run your update command.")
        .arg(f.totalPending);
}

QString UpdaterApplet::lastUpdateText() const {
    if (m_previewMode) {
        switch (m_previewMood) {
        case core::Mood::Updating:
        case core::Mood::Celebrating:
            return QStringLiteral("just now");
        case core::Mood::Happy:
            return QStringLiteral("8 hours ago");
        case core::Mood::Curious:
            return QStringLiteral("2 days ago");
        case core::Mood::Bored:
            return QStringLiteral("6 days ago");
        case core::Mood::Sad:
            return QStringLiteral("12 days ago");
        case core::Mood::Dramatic:
            return QStringLiteral("24 days ago");
        }
    }
    if (!m_watchers) {
        return QStringLiteral("never");
    }
    return formatRelativeAge(m_watchers->latestUpdateUtc(), QDateTime::currentSecsSinceEpoch());
}

QString UpdaterApplet::activePackName() const {
    if (const auto pack = m_packManager->findPack(m_activePackId)) {
        return QString::fromStdString(pack->name);
    }
    return QStringLiteral("Neko");
}

QVariantList UpdaterApplet::availablePacks() const {
    return m_packManager ? m_packManager->packsVariantList() : QVariantList{};
}

QString UpdaterApplet::userPacksDir() const {
    return m_packManager ? m_packManager->userPacksDir() : QString{};
}

void UpdaterApplet::checkNow() {
    if (m_checker) {
        m_checker->checkNow(m_checkAur, m_checkFlatpak, m_checkSecurity);
    }
}

void UpdaterApplet::launchUpdate() {
    const QString exe = m_updateExecutable.trimmed().isEmpty()
        ? QStringLiteral("paru")
        : m_updateExecutable.trimmed();
    const QString args = m_updateArgs.trimmed();

    if (!m_updateRunInTerminal) {
        QProcess::startDetached(exe, QProcess::splitCommand(args));
        return;
    }

    QString cmd;
    if (QFileInfo(exe).fileName() == QStringLiteral("pacman")) {
        cmd = QStringLiteral("sudo ") + exe + (args.isEmpty() ? QStringLiteral(" -Syu") : (QLatin1Char(' ') + args));
    } else {
        cmd = args.isEmpty() ? exe : (exe + QLatin1Char(' ') + args);
    }

    const QString wrapped = QStringLiteral("sh -c ")
        + shellSingleQuote(cmd + QStringLiteral("; code=$?; printf '\\n[Fluctus Updater] Finished (exit %s). Press Enter to close...' \"$code\"; read -r _"));

    auto *job = new KTerminalLauncherJob(wrapped, this);
    job->start();
}

QVariantMap UpdaterApplet::importPack(const QUrl &sourceUrl) {
    const PackManager::ImportResult res = m_packManager->importPack(sourceUrl);
    return {
        {QStringLiteral("ok"), res.ok},
        {QStringLiteral("packId"), res.packId},
        {QStringLiteral("packName"), res.packName},
        {QStringLiteral("error"), res.error},
        {QStringLiteral("warnings"), res.warnings},
    };
}

bool UpdaterApplet::removePack(const QString &packId) {
    const bool removed = m_packManager->removePack(packId);
    if (removed && m_activePackId == packId) {
        m_activePackId = QStringLiteral("cat");
        Q_EMIT packStateChanged();
        recomputeMoodAndVisuals();
    }
    return removed;
}

void UpdaterApplet::reloadPacks() {
    if (m_packManager) {
        m_packManager->reload();
    }
}

void UpdaterApplet::syncConfig(
    const QString &mascotPackId,
    const QString &updateExecutable,
    const QString &updateArgs,
    const QString &updateAppLabel,
    bool updateRunInTerminal,
    int checkIntervalMinutes,
    bool checkAur,
    bool checkFlatpak,
    bool checkSecurity,
    int curiousDays,
    int boredDays,
    int sadDays,
    int dramaticDays,
    int circuitBreakerTotal,
    int celebrationHours,
    bool dramaticOnCriticalCve
) {
    const bool packChanged = (m_activePackId != mascotPackId && !mascotPackId.isEmpty());
    if (!mascotPackId.isEmpty()) {
        m_activePackId = mascotPackId;
    }
    m_updateExecutable = updateExecutable;
    m_updateArgs = updateArgs;
    m_updateAppLabel = updateAppLabel;
    m_updateRunInTerminal = updateRunInTerminal;
    m_checkAur = checkAur;
    m_checkFlatpak = checkFlatpak;
    m_checkSecurity = checkSecurity;

    const int clampedMinutes = std::clamp(checkIntervalMinutes, 15, 1440);
    m_checkTimer.setInterval(clampedMinutes * 60 * 1000);

    m_thresholds.curiousDays = std::clamp(curiousDays, 1, 30);
    m_thresholds.boredDays = std::clamp(boredDays, m_thresholds.curiousDays, 60);
    m_thresholds.sadDays = std::clamp(sadDays, m_thresholds.boredDays, 90);
    m_thresholds.dramaticDays = std::clamp(dramaticDays, m_thresholds.sadDays, 180);
    m_thresholds.circuitBreakerTotal = std::clamp(circuitBreakerTotal, 20, 2000);
    m_thresholds.celebrationHours = std::clamp(celebrationHours, 0, 48);
    m_thresholds.dramaticOnCriticalCve = dramaticOnCriticalCve;

    if (packChanged) {
        Q_EMIT packStateChanged();
    }
    recomputeMoodAndVisuals();
}

void UpdaterApplet::recomputeMoodAndVisuals() {
    if (m_previewMode) {
        m_moodSnapshot = {};
        m_moodSnapshot.mood = m_previewMood;
        m_moodSnapshot.circuitBreakerTripped = m_previewCircuitBreaker;
        m_moodSnapshot.totalPending = m_previewFilter.totalPending;
        m_moodSnapshot.notablePending = static_cast<int>(m_previewFilter.notableEntries.size());
        m_moodSnapshot.criticalCveCount = m_previewFilter.criticalCveCount;
        m_moodSnapshot.highCveCount = m_previewFilter.highCveCount;
        m_moodSnapshot.reason = "Preview mode";
    } else {
        core::MoodInput input;
        input.isUpdatingNow = liveUpdateInProgress();
        input.nowUtc = QDateTime::currentSecsSinceEpoch();
        input.lastUpdateUtc = m_watchers ? m_watchers->latestUpdateUtc() : 0;
        input.totalPending = m_lastFilter.totalPending;
        input.notablePending = static_cast<int>(m_lastFilter.notableEntries.size());
        input.criticalCveCount = m_lastFilter.criticalCveCount;
        input.highCveCount = m_lastFilter.highCveCount;

        m_moodSnapshot = core::evaluateMood(input, m_thresholds);
    }

    const auto packOpt = m_packManager ? m_packManager->findPack(m_activePackId) : std::nullopt;
    m_updatingHeadlineFrames.clear();
    QVariantMap nextColors;
    QVariantMap nextLabels;
    const bool showRebootState = rebootRequired()
        && !isUpdatingNow()
        && activeFilter().totalPending == 0;

    if (packOpt.has_value()) {
        const QUrl url = showRebootState
            ? PackManager::spriteUrlForReboot(*packOpt, m_moodSnapshot.mood)
            : PackManager::spriteUrlForMood(*packOpt, m_moodSnapshot.mood);
        m_activeSpriteUrl = url.toString();
        m_activeSpriteAnimated = PackManager::isAnimatedSpriteUrl(url);
        m_activeSpritePixelArt = packOpt->pixelArt;

        if (showRebootState) {
            m_customHeadline = QString::fromStdString(core::resolveRebootHeadline(*packOpt, m_quipSeed));
            m_quip = QString::fromStdString(core::resolveRebootQuip(*packOpt, m_quipSeed));
        } else {
            m_customHeadline = QString::fromStdString(core::resolveHeadline(*packOpt, m_moodSnapshot.mood, m_quipSeed));
            m_quip = QString::fromStdString(core::resolveQuip(*packOpt, m_moodSnapshot.mood, m_quipSeed));
        }

        if (const auto it = packOpt->headlines.find(core::Mood::Updating); it != packOpt->headlines.end()) {
            for (const auto &frame : it->second) {
                m_updatingHeadlineFrames.append(QString::fromStdString(frame));
            }
        }

        for (const auto &[key, val] : packOpt->colors) {
            nextColors.insert(QString::fromStdString(key), QString::fromStdString(val));
        }
        for (const auto &[key, val] : packOpt->labels) {
            nextLabels.insert(QString::fromStdString(key), QString::fromStdString(val));
        }
    } else {
        m_activeSpriteUrl.clear();
        m_activeSpriteAnimated = false;
        m_activeSpritePixelArt = false;
        m_customHeadline.clear();
        m_quip = QString::fromStdString(m_moodSnapshot.reason);
    }

    if (nextColors != m_packColors || nextLabels != m_packLabels) {
        m_packColors = std::move(nextColors);
        m_packLabels = std::move(nextLabels);
        Q_EMIT packStateChanged();
    }

    Q_EMIT stateChanged();
}

K_PLUGIN_CLASS_WITH_JSON(UpdaterApplet, "../../package/metadata.json")

} // namespace fluctus::updater::backend

#include "UpdaterApplet.moc"
