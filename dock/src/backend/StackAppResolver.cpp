// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/StackAppResolver.hpp"

#include <KIO/ApplicationLauncherJob>
#include <KService>

namespace fluctus::backend {

namespace {
KService::Ptr lookup(const QString &storageId) {
    const QString id = storageId.trimmed();
    if (id.isEmpty()) {
        return {};
    }
    KService::Ptr service = KService::serviceByStorageId(id);
    if (!service && !id.endsWith(QStringLiteral(".desktop"))) {
        service = KService::serviceByStorageId(id + QStringLiteral(".desktop"));
    }
    return service;
}
} // namespace

quick::StackAppEntry StackAppResolver::resolve(const QString &storageId) {
    const KService::Ptr service = lookup(storageId);
    if (!service) {
        return {storageId, QStringLiteral("application-x-executable")};
    }
    const QString icon = service->icon();
    return {
        service->name().isEmpty() ? storageId : service->name(),
        icon.isEmpty() ? QStringLiteral("application-x-executable") : icon,
    };
}

bool StackAppResolver::launch(const QString &storageId) {
    const KService::Ptr service = lookup(storageId);
    if (!service) {
        return false;
    }
    auto *job = new KIO::ApplicationLauncherJob(service); // deletes itself when finished
    job->start();
    return true;
}

QString StackAppResolver::desktopFilePath(const QString &storageId) {
    const KService::Ptr service = lookup(storageId);
    return service ? service->entryPath() : QString();
}

} // namespace fluctus::backend
