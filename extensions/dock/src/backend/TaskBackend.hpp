#pragma once

#include <QString>
#include <QUrl>
#include <QVariantList>

namespace fluctus::backend {

/// Desktop-entry and activity integration helpers (Jump Lists and Recent Files).
class TaskBackend {
public:
    /// Returns Jump List actions (`[{name, text, iconName}]`) from the task's `.desktop` file.
    [[nodiscard]] static QVariantList jumpListActions(const QUrl &launcherUrl);

    /// Triggers a named `KServiceAction` on the task's `.desktop` file.
    static bool triggerJumpListAction(const QUrl &launcherUrl, const QString &actionName);

    /// Returns recent local documents (`[{url, text, iconName}]`) recorded for this app in
    /// KActivities Stats, newest first, capped to 5 existing local files.
    [[nodiscard]] static QVariantList recentDocumentActions(const QUrl &launcherUrl);

    /// Opens a recent document URL using the task's application service (falling back to default handler).
    static bool openRecentDocument(const QUrl &launcherUrl, const QUrl &documentUrl);

    /// Forgets recent documents recorded for this app in KActivities Stats and KRecentDocument.
    static bool forgetRecentDocuments(const QUrl &launcherUrl);

    /// True if the task resolves to a launchable service that does not already force the discrete GPU.
    [[nodiscard]] static bool canLaunchOnDiscreteGpu(const QUrl &launcherUrl);

    /// Launches the task's application with the provided SwitcherooControl discrete-GPU environment
    /// (key/value pairs, falling back to `DRI_PRIME=1` when empty).
    static bool launchOnDiscreteGpu(const QUrl &launcherUrl, const QStringList &gpuEnvironment);
};

} // namespace fluctus::backend
