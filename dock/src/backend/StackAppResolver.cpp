// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/StackAppResolver.hpp"

#include <KIO/ApplicationLauncherJob>
#include <KService>

#include <QDir>
#include <QIcon>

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

namespace {
// Same resolution as TasksModel's decoration: the platform theme finds names that a bare string
// lookup misses (icons that are not in hicolor), and a path is loaded as a file.
QIcon themeIconFor(const QString &name) {
    QIcon placeholder = QIcon::fromTheme(QStringLiteral("application-x-executable")); // not const: returned by move
    if (name.isEmpty()) {
        return placeholder;
    }
    if (QDir::isAbsolutePath(name)) {
        const QIcon fileIcon(name);
        return fileIcon.isNull() ? placeholder : fileIcon;
    }
    return QIcon::fromTheme(name, placeholder);
}
} // namespace

quick::StackAppEntry StackAppResolver::resolve(const QString &storageId) {
    const KService::Ptr service = lookup(storageId);
    if (!service) {
        const QString placeholder = QStringLiteral("application-x-executable");
        return {.name = storageId, .icon = placeholder, .themeIcon = themeIconFor(placeholder)};
    }
    const QString icon = service->icon().isEmpty() ? QStringLiteral("application-x-executable") : service->icon();
    return {
        .name = service->name().isEmpty() ? storageId : service->name(),
        .icon = icon,
        .themeIcon = themeIconFor(icon),
        .description = service->genericName().isEmpty() ? service->comment() : service->genericName(),
        .url = QUrl::fromLocalFile(service->entryPath()),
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
