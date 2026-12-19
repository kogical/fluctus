// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/AppCatalog.hpp"

#include <KApplicationTrader>
#include <KService>

namespace fluctus::backend {

QList<quick::AppEntry> AppCatalog::installedApps() {
    const KService::List services = KApplicationTrader::query([](const KService::Ptr &service) {
        return service->isValid() && !service->noDisplay() && !service->name().isEmpty();
    });
    QList<quick::AppEntry> entries;
    entries.reserve(services.size());
    for (const KService::Ptr &service : services) {
        entries.append({
            .storageId = service->storageId(),
            .name = service->name(),
            .genericName = service->genericName(),
            .comment = service->comment(),
            .iconName = service->icon(),
            .keywords = service->keywords(),
        });
    }
    return entries;
}

quick::AppSourceFn AppCatalog::source() {
    return &AppCatalog::installedApps;
}

} // namespace fluctus::backend
