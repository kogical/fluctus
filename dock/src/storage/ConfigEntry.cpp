// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/ConfigEntry.hpp"

#include <KCoreConfigSkeleton>

namespace fluctus::storage {

QVariant readConfigEntry(const KCoreConfigSkeleton *scheme, const QString &name) {
    const KConfigSkeletonItem *item = scheme ? scheme->findItem(name) : nullptr;
    return item ? item->property() : QVariant();
}

bool writeConfigEntry(KCoreConfigSkeleton *scheme, const QString &name, const QVariant &value) {
    KConfigSkeletonItem *item = scheme ? scheme->findItem(name) : nullptr;
    if (!item) {
        return false;
    }
    item->setProperty(value);
    return scheme->save();
}

} // namespace fluctus::storage
