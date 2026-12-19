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
    const QVariant previous = item->property();
    item->setProperty(value);
    if (scheme->save()) {
        return true;
    }
    // The in-memory value must not keep what could not be written: a later save would read it
    // back as if it had been stored.
    item->setProperty(previous);
    return false;
}

} // namespace fluctus::storage
