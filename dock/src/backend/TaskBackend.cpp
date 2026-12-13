#include "backend/TaskBackend.hpp"

#include <KAuthorized>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KIO/OpenUrlJob>
#include <KRecentDocument>
#include <KService>
#include <KShell>
#include <PlasmaActivities/Stats/Cleaning>
#include <PlasmaActivities/Stats/Query>
#include <PlasmaActivities/Stats/ResultSet>
#include <PlasmaActivities/Stats/Terms>
#include <taskmanager/tasktools.h>

#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcessEnvironment>
#include <QSet>
#include <QVariantMap>

namespace fluctus::backend {

namespace {

constexpr int kMaxRecentDocuments = 5;
constexpr int kRecentDocumentsQueryLimit = 20;

[[nodiscard]] KService::Ptr resolveService(const QUrl &launcherUrl) {
    if (!launcherUrl.isValid() || launcherUrl.isEmpty()) {
        return {};
    }

    const TaskManager::AppData appData = TaskManager::appDataFromUrl(launcherUrl);
    if (!appData.id.isEmpty()) {
        if (KService::Ptr svc = KService::serviceByStorageId(appData.id)) {
            return svc;
        }
    }

    const QUrl resolvedUrl = appData.url.isValid() ? appData.url : launcherUrl;
    if (resolvedUrl.isLocalFile()) {
        if (KService::Ptr svc = KService::serviceByDesktopPath(resolvedUrl.toLocalFile())) {
            return svc;
        }
    }

    if (resolvedUrl.scheme() == QLatin1String("applications")) {
        const QString storageId = resolvedUrl.path();
        if (KService::Ptr svc = KService::serviceByStorageId(storageId)) {
            return svc;
        }
    }

    return {};
}

[[nodiscard]] QString resolveDesktopEntryName(const QUrl &launcherUrl) {
    if (const KService::Ptr service = resolveService(launcherUrl)) {
        if (!service->desktopEntryName().isEmpty()) {
            return service->desktopEntryName();
        }
    }

    if (!launcherUrl.isValid() || launcherUrl.isEmpty()) {
        return {};
    }

    const TaskManager::AppData appData = TaskManager::appDataFromUrl(launcherUrl);
    QString id = appData.id;
    if (id.isEmpty() && launcherUrl.scheme() == QLatin1String("applications")) {
        id = launcherUrl.path();
    }
    if (id.endsWith(QLatin1String(".desktop"))) {
        id.chop(8);
    }
    return id;
}

} // namespace

QVariantList TaskBackend::jumpListActions(const QUrl &launcherUrl) {
    QVariantList result;
    const KService::Ptr service = resolveService(launcherUrl);
    if (!service) {
        return result;
    }

    const QList<KServiceAction> actions = service->actions();
    result.reserve(actions.size());
    for (const KServiceAction &action : actions) {
        if (action.isSeparator() || action.noDisplay() || action.text().isEmpty()) {
            continue;
        }
        result.push_back(QVariantMap{
            {QStringLiteral("name"), action.name()},
            {QStringLiteral("text"), action.text()},
            {QStringLiteral("iconName"), action.icon()},
        });
    }
    return result;
}

bool TaskBackend::triggerJumpListAction(const QUrl &launcherUrl, const QString &actionName) {
    if (actionName.isEmpty()) {
        return false;
    }

    const KService::Ptr service = resolveService(launcherUrl);
    if (!service) {
        return false;
    }

    const QList<KServiceAction> actions = service->actions();
    for (const KServiceAction &action : actions) {
        if (action.name() == actionName) {
            auto *job = new KIO::ApplicationLauncherJob(action);
            job->start();
            return true;
        }
    }
    return false;
}

QVariantList TaskBackend::recentDocumentActions(const QUrl &launcherUrl) {
    QVariantList result;
    if (!KAuthorized::authorize(QStringLiteral("recent_files"))) {
        return result;
    }

    const QString desktopName = resolveDesktopEntryName(launcherUrl);
    if (desktopName.isEmpty()) {
        return result;
    }

    using namespace KActivities::Stats;
    using namespace KActivities::Stats::Terms;

    const auto query = UsedResources
        | RecentlyUsedFirst
        | Agent(desktopName)
        | Type::any()
        | Activity::current()
        | Url::localFile()
        | Limit(kRecentDocumentsQueryLimit);

    const QMimeDatabase mimeDb;
    QSet<QString> seenPaths;
    result.reserve(kMaxRecentDocuments);

    for (const auto &entry : ResultSet(query)) {
        const QUrl url = entry.url();
        if (!url.isValid() || !url.isLocalFile()) {
            continue;
        }

        const QString localPath = url.toLocalFile();
        if (localPath.isEmpty() || seenPaths.contains(localPath)) {
            continue;
        }

        const QFileInfo info(localPath);
        if (!info.exists()) {
            continue;
        }
        seenPaths.insert(localPath);

        QString label = info.fileName();
        if (label.isEmpty()) {
            label = url.toDisplayString(QUrl::PreferLocalFile);
        }
        // QAction interprets single '&' as a mnemonic accelerator.
        label.replace(QLatin1Char('&'), QLatin1String("&&"));

        QMimeType mimeType;
        if (!entry.mimetype().isEmpty()) {
            mimeType = mimeDb.mimeTypeForName(entry.mimetype());
        }
        if (!mimeType.isValid()) {
            mimeType = mimeDb.mimeTypeForFile(info);
        }

        QString iconName = mimeType.iconName();
        if (iconName.isEmpty()) {
            iconName = info.isDir() ? QStringLiteral("inode-directory") : QStringLiteral("unknown");
        }

        result.push_back(QVariantMap{
            {QStringLiteral("url"), url},
            {QStringLiteral("text"), label},
            {QStringLiteral("iconName"), iconName},
        });

        if (result.size() >= kMaxRecentDocuments) {
            break;
        }
    }

    return result;
}

bool TaskBackend::openRecentDocument(const QUrl &launcherUrl, const QUrl &documentUrl) {
    if (!documentUrl.isValid() || documentUrl.isEmpty()) {
        return false;
    }

    if (const KService::Ptr service = resolveService(launcherUrl)) {
        auto *job = new KIO::ApplicationLauncherJob(service);
        job->setUrls({documentUrl});
        job->start();
        return true;
    }

    auto *job = new KIO::OpenUrlJob(documentUrl);
    job->start();
    return true;
}

bool TaskBackend::forgetRecentDocuments(const QUrl &launcherUrl) {
    const QString desktopName = resolveDesktopEntryName(launcherUrl);
    if (desktopName.isEmpty()) {
        return false;
    }

    using namespace KActivities::Stats;
    using namespace KActivities::Stats::Terms;

    const auto query = UsedResources
        | Agent(desktopName)
        | Type::any()
        | Activity::current()
        | Url::localFile();

    KActivities::Stats::forgetResources(query);
    KRecentDocument::removeApplication(desktopName);
    return true;
}

bool TaskBackend::canLaunchOnDiscreteGpu(const QUrl &launcherUrl) {
    const KService::Ptr service = resolveService(launcherUrl);
    return service && !service->exec().isEmpty() && !service->runOnDiscreteGpu();
}

bool TaskBackend::launchOnDiscreteGpu(const QUrl &launcherUrl, const QStringList &gpuEnvironment) {
    const KService::Ptr service = resolveService(launcherUrl);
    if (!service || service->exec().isEmpty()) {
        return false;
    }

    const QStringList rawArgs = KShell::splitArgs(service->exec());
    if (rawArgs.isEmpty()) {
        return false;
    }

    QString executable;
    QStringList args;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();

    // Handle leading `env KEY=VAL ...` prefix used by many .desktop files.
    qsizetype idx = 0;
    if (rawArgs.front() == QLatin1String("env")) {
        idx = 1;
        while (idx < rawArgs.size() && rawArgs[idx].contains(QLatin1Char('='))) {
            const qsizetype eq = rawArgs[idx].indexOf(QLatin1Char('='));
            if (eq > 0) {
                env.insert(rawArgs[idx].left(eq), rawArgs[idx].mid(eq + 1));
            }
            ++idx;
        }
    }

    if (idx >= rawArgs.size()) {
        return false;
    }
    executable = rawArgs[idx++];

    // Strip standard Desktop Entry Exec field codes (%u, %U, %f, %F, %i, %c, %k, etc.).
    for (; idx < rawArgs.size(); ++idx) {
        const QString &arg = rawArgs[idx];
        if (arg.size() == 2 && arg.at(0) == QLatin1Char('%')) {
            const QChar code = arg.at(1);
            if (code == QLatin1Char('%')) {
                args.push_back(QStringLiteral("%"));
            } else if (code == QLatin1Char('c')) {
                args.push_back(service->name());
            } else if (code == QLatin1Char('k')) {
                args.push_back(service->entryPath());
            } else if (code == QLatin1Char('i') && !service->icon().isEmpty()) {
                args.push_back(QStringLiteral("--icon"));
                args.push_back(service->icon());
            }
            continue;
        }
        args.push_back(arg);
    }

    if (gpuEnvironment.size() >= 2 && (gpuEnvironment.size() % 2) == 0) {
        for (qsizetype i = 0; i + 1 < gpuEnvironment.size(); i += 2) {
            if (!gpuEnvironment[i].isEmpty()) {
                env.insert(gpuEnvironment[i], gpuEnvironment[i + 1]);
            }
        }
    } else {
        env.insert(QStringLiteral("DRI_PRIME"), QStringLiteral("1"));
    }

    auto *job = new KIO::CommandLauncherJob(executable, args);
    if (!service->desktopEntryName().isEmpty()) {
        job->setDesktopName(service->desktopEntryName());
    }
    if (!service->workingDirectory().isEmpty()) {
        job->setWorkingDirectory(service->workingDirectory());
    }
    job->setProcessEnvironment(env);
    job->start();
    return true;
}

} // namespace fluctus::backend
