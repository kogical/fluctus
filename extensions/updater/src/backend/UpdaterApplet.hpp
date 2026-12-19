// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "backend/PackManager.hpp"
#include "backend/SystemWatchers.hpp"
#include "backend/UpdateChecker.hpp"
#include "backend/UpdateListModel.hpp"
#include "core/UpdaterTypes.hpp"

#include <Plasma/Applet>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>

class QDBusServiceWatcher;

namespace fluctus::updater::backend {

/// Compiled Plasma::Applet for Fluctus Updater (`com.kogical.fluctus.updater`).
/// Weaponizing human compassion to keep your Arch Linux system up to date.
class UpdaterApplet final : public Plasma::Applet {
    Q_OBJECT

    Q_PROPERTY(QObject *updatesModel READ updatesModel CONSTANT)
    /// Fluctus Glass KWin effect state: 0 = not installed, 1 = installed/off, 2 = running.
    Q_PROPERTY(int glassEffectState READ glassEffectState NOTIFY glassEffectStateChanged)

    Q_PROPERTY(int mood READ mood NOTIFY stateChanged)
    Q_PROPERTY(QString moodKey READ moodKey NOTIFY stateChanged)
    Q_PROPERTY(QString moodLabel READ moodLabel NOTIFY stateChanged)
    Q_PROPERTY(QString moodReason READ moodReason NOTIFY stateChanged)
    Q_PROPERTY(QString customHeadline READ customHeadline NOTIFY stateChanged)
    Q_PROPERTY(QStringList updatingHeadlineFrames READ updatingHeadlineFrames NOTIFY stateChanged)
    Q_PROPERTY(QString quip READ quip NOTIFY stateChanged)
    Q_PROPERTY(QString updateRunnerLabel READ updateRunnerLabel NOTIFY stateChanged)
    Q_PROPERTY(bool circuitBreakerTripped READ circuitBreakerTripped NOTIFY stateChanged)
    Q_PROPERTY(QString circuitBreakerMessage READ circuitBreakerMessage NOTIFY stateChanged)

    // Non-persistent live preview mode driven from Settings -> Preview.
    Q_PROPERTY(bool previewMode READ previewMode WRITE setPreviewMode NOTIFY previewChanged)
    Q_PROPERTY(int previewMood READ previewMood WRITE setPreviewMood NOTIFY previewChanged)
    Q_PROPERTY(int previewPendingCount READ previewPendingCount WRITE setPreviewPendingCount NOTIFY previewChanged)
    Q_PROPERTY(int previewCriticalCves READ previewCriticalCves WRITE setPreviewCriticalCves NOTIFY previewChanged)
    Q_PROPERTY(bool previewCircuitBreaker READ previewCircuitBreaker WRITE setPreviewCircuitBreaker NOTIFY previewChanged)
    Q_PROPERTY(bool previewRebootRequired READ previewRebootRequired WRITE setPreviewRebootRequired NOTIFY previewChanged)

    Q_PROPERTY(bool isChecking READ isChecking NOTIFY checkingChanged)
    Q_PROPERTY(bool isUpdatingNow READ isUpdatingNow NOTIFY stateChanged)
    Q_PROPERTY(bool rebootRequired READ rebootRequired NOTIFY stateChanged)
    Q_PROPERTY(QString rebootSummary READ rebootSummary NOTIFY stateChanged)
    Q_PROPERTY(int daysSinceLastUpdate READ daysSinceLastUpdate NOTIFY stateChanged)
    Q_PROPERTY(QString lastUpdateText READ lastUpdateText NOTIFY stateChanged)

    Q_PROPERTY(int totalPendingCount READ totalPendingCount NOTIFY stateChanged)
    Q_PROPERTY(int notablePendingCount READ notablePendingCount NOTIFY stateChanged)
    Q_PROPERTY(int hiddenLibraryCount READ hiddenLibraryCount NOTIFY stateChanged)
    Q_PROPERTY(int pacmanPendingCount READ pacmanPendingCount NOTIFY stateChanged)
    Q_PROPERTY(int aurPendingCount READ aurPendingCount NOTIFY stateChanged)
    Q_PROPERTY(int flatpakPendingCount READ flatpakPendingCount NOTIFY stateChanged)
    Q_PROPERTY(int criticalCveCount READ criticalCveCount NOTIFY stateChanged)
    Q_PROPERTY(int highCveCount READ highCveCount NOTIFY stateChanged)

    Q_PROPERTY(QString activePackId READ activePackId NOTIFY packStateChanged)
    Q_PROPERTY(QString activePackName READ activePackName NOTIFY packStateChanged)
    Q_PROPERTY(QString activeSpriteUrl READ activeSpriteUrl NOTIFY stateChanged)
    Q_PROPERTY(bool activeSpriteAnimated READ activeSpriteAnimated NOTIFY stateChanged)
    Q_PROPERTY(bool activeSpritePixelArt READ activeSpritePixelArt NOTIFY packStateChanged)
    Q_PROPERTY(QVariantMap packColors READ packColors NOTIFY packStateChanged)
    Q_PROPERTY(QVariantMap packLabels READ packLabels NOTIFY packStateChanged)
    Q_PROPERTY(QVariantList availablePacks READ availablePacks NOTIFY packStateChanged)
    Q_PROPERTY(QVariantList detectedUpdateApps READ detectedUpdateApps CONSTANT)
    Q_PROPERTY(QString userPacksDir READ userPacksDir CONSTANT)

public:
    UpdaterApplet(QObject *parent, const KPluginMetaData &data, const QVariantList &args);
    ~UpdaterApplet() override;

    UpdaterApplet(const UpdaterApplet &) = delete;
    UpdaterApplet &operator=(const UpdaterApplet &) = delete;
    UpdaterApplet(UpdaterApplet &&) = delete;
    UpdaterApplet &operator=(UpdaterApplet &&) = delete;

    void init() override;

    [[nodiscard]] QObject *updatesModel() const noexcept { return m_updatesModel.get(); }
    [[nodiscard]] int glassEffectState() const noexcept { return m_glassEffectState; }

    Q_INVOKABLE void refreshGlassEffectState();
    Q_INVOKABLE void setFluctusGlassEnabled(bool enabled);
    Q_INVOKABLE void openDesktopEffectsSettings() const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

    [[nodiscard]] int mood() const noexcept { return static_cast<int>(m_moodSnapshot.mood); }
    [[nodiscard]] QString moodKey() const;
    [[nodiscard]] QString moodLabel() const;
    [[nodiscard]] QString moodReason() const { return QString::fromStdString(m_moodSnapshot.reason); }
    [[nodiscard]] QString customHeadline() const { return m_customHeadline; }
    [[nodiscard]] QStringList updatingHeadlineFrames() const { return m_updatingHeadlineFrames; }
    [[nodiscard]] QString quip() const { return m_quip; }
    [[nodiscard]] QString updateRunnerLabel() const;
    [[nodiscard]] bool circuitBreakerTripped() const noexcept { return m_moodSnapshot.circuitBreakerTripped; }
    [[nodiscard]] QString circuitBreakerMessage() const;

    [[nodiscard]] bool previewMode() const noexcept { return m_previewMode; }
    void setPreviewMode(bool enabled);
    [[nodiscard]] int previewMood() const noexcept { return static_cast<int>(m_previewMood); }
    void setPreviewMood(int mood);
    [[nodiscard]] int previewPendingCount() const noexcept { return m_previewPendingCount; }
    void setPreviewPendingCount(int count);
    [[nodiscard]] int previewCriticalCves() const noexcept { return m_previewCriticalCves; }
    void setPreviewCriticalCves(int count);
    [[nodiscard]] bool previewCircuitBreaker() const noexcept { return m_previewCircuitBreaker; }
    void setPreviewCircuitBreaker(bool tripped);
    [[nodiscard]] bool previewRebootRequired() const noexcept { return m_previewRebootRequired; }
    void setPreviewRebootRequired(bool required);

    Q_INVOKABLE void applyPreviewScenario(const QString &scenario);
    Q_INVOKABLE void replayUpdateAnimation();
    Q_INVOKABLE void triggerCompletionRipple();
    /// Opens Plasma's abortable reboot confirmation screen (`org.kde.LogoutPrompt.promptReboot`).
    Q_INVOKABLE void requestReboot() const;
    [[nodiscard]] Q_INVOKABLE QString spriteUrlForMood(int mood) const;
    [[nodiscard]] Q_INVOKABLE bool isSpriteAnimatedForMood(int mood) const;
    [[nodiscard]] Q_INVOKABLE QString runnerLabelForApp(
        const QString &executable,
        const QString &args,
        const QString &customLabel
    ) const;

    [[nodiscard]] bool isChecking() const noexcept { return !m_previewMode && m_checker && m_checker->isRunning(); }
    [[nodiscard]] bool isUpdatingNow() const noexcept {
        return m_previewMode ? (m_previewMood == core::Mood::Updating) : liveUpdateInProgress();
    }
    [[nodiscard]] bool rebootRequired() const noexcept {
        return m_previewMode ? m_previewRebootRequired : (m_watchers && m_watchers->rebootStatus().required);
    }
    [[nodiscard]] QString rebootSummary() const;
    [[nodiscard]] int daysSinceLastUpdate() const noexcept { return m_moodSnapshot.daysSinceLastUpdate; }
    [[nodiscard]] QString lastUpdateText() const;

    [[nodiscard]] int totalPendingCount() const noexcept { return activeFilter().totalPending; }
    [[nodiscard]] int notablePendingCount() const noexcept {
        return static_cast<int>(activeFilter().notableEntries.size());
    }
    [[nodiscard]] int hiddenLibraryCount() const noexcept { return activeFilter().hiddenLibraryCount; }
    [[nodiscard]] int pacmanPendingCount() const noexcept { return activeFilter().pacmanCount; }
    [[nodiscard]] int aurPendingCount() const noexcept { return activeFilter().aurCount; }
    [[nodiscard]] int flatpakPendingCount() const noexcept { return activeFilter().flatpakCount; }
    [[nodiscard]] int criticalCveCount() const noexcept { return activeFilter().criticalCveCount; }
    [[nodiscard]] int highCveCount() const noexcept { return activeFilter().highCveCount; }

    [[nodiscard]] QString activePackId() const { return m_activePackId; }
    [[nodiscard]] QString activePackName() const;
    [[nodiscard]] QString activeSpriteUrl() const { return m_activeSpriteUrl; }
    [[nodiscard]] bool activeSpriteAnimated() const noexcept { return m_activeSpriteAnimated; }
    [[nodiscard]] bool activeSpritePixelArt() const noexcept { return m_activeSpritePixelArt; }
    [[nodiscard]] QVariantMap packColors() const { return m_packColors; }
    [[nodiscard]] QVariantMap packLabels() const { return m_packLabels; }
    [[nodiscard]] QVariantList availablePacks() const;
    [[nodiscard]] QVariantList detectedUpdateApps() const;
    [[nodiscard]] QString userPacksDir() const;

    /// Triggers an immediate asynchronous check for pending Pacman, AUR, and Flatpak updates.
    Q_INVOKABLE void checkNow();

    /// Launches the user's configured update command in their preferred KDE terminal.
    Q_INVOKABLE void launchUpdate();

    /// Imports a mascot pack from a local `.zip` file or folder.
    [[nodiscard]] Q_INVOKABLE QVariantMap importPack(const QUrl &sourceUrl);

    /// Removes a user-imported mascot pack.
    [[nodiscard]] Q_INVOKABLE bool removePack(const QString &packId);

    /// Reloads mascot packs from disk.
    Q_INVOKABLE void reloadPacks();

    /// Synchronizes all KConfigXT configuration values from QML.
    Q_INVOKABLE void syncConfig(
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
    );

Q_SIGNALS:
    void stateChanged();
    void checkingChanged();
    void packStateChanged();
    void glassEffectStateChanged();
    void previewChanged();
    void updateCompletedRipple();

private:
    [[nodiscard]] const core::FilterResult &activeFilter() const noexcept {
        return m_previewMode ? m_previewFilter : m_lastFilter;
    }
    void rebuildPreviewData();
    void updatePreviewInstallTimer();
    void advancePreviewInstallAnimation();
    void syncLiveInstallStates();
    /// True while pacman holds its lock or a Flatpak update burst is still deploying refs.
    [[nodiscard]] bool liveUpdateInProgress() const noexcept {
        return m_flatpakUpdateActive || (m_watchers && m_watchers->isPacmanLocked());
    }
    void onFlatpakRefDeployed(const QString &ref);
    void finishFlatpakUpdate();
    [[nodiscard]] bool allPendingFlatpakAppsDeployed() const;
    void advanceLiveInstallingCursor();
    void recomputeMoodAndVisuals();

    std::unique_ptr<UpdateListModel> m_updatesModel;
    std::unique_ptr<SystemWatchers> m_watchers;
    std::unique_ptr<UpdateChecker> m_checker;
    std::unique_ptr<PackManager> m_packManager;
    std::unique_ptr<QDBusServiceWatcher> m_glassWatcher;
    int m_glassEffectState{0};

    QTimer m_checkTimer;
    QTimer m_clockTimer;
    QTimer m_postUpdateCheckTimer;
    QTimer m_previewInstallTimer;
    QTimer m_flatpakSettleTimer;

    core::MoodThresholds m_thresholds;
    core::FilterResult m_lastFilter;
    core::FilterResult m_previewFilter;
    core::MoodSnapshot m_moodSnapshot;

    bool m_previewMode{false};
    core::Mood m_previewMood{core::Mood::Curious};
    int m_previewPendingCount{14};
    int m_previewCriticalCves{0};
    bool m_previewCircuitBreaker{false};
    bool m_previewRebootRequired{false};
    int m_previewInstallTick{0};

    std::unordered_set<std::string> m_liveDownloading;
    std::unordered_set<std::string> m_liveInstalling;
    std::unordered_set<std::string> m_liveInstalled;
    bool m_alpmTransactionActive{false};
    bool m_pendingCompletionRipple{false};
    bool m_flatpakUpdateActive{false};

    QString m_activePackId{QStringLiteral("cat")};
    QString m_updateExecutable{QStringLiteral("paru")};
    QString m_updateArgs{QStringLiteral("-Syu && flatpak update")};
    QString m_updateAppLabel;
    bool m_updateRunInTerminal{true};
    bool m_checkAur{true};
    bool m_checkFlatpak{true};
    bool m_checkSecurity{true};

    QString m_activeSpriteUrl;
    bool m_activeSpriteAnimated{false};
    bool m_activeSpritePixelArt{false};
    QVariantMap m_packColors;
    QVariantMap m_packLabels;
    QString m_customHeadline;
    QStringList m_updatingHeadlineFrames;
    QString m_quip;
    std::size_t m_quipSeed{0};
};

} // namespace fluctus::updater::backend
