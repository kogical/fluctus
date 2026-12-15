// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/KConfigStackStore.hpp"

#include <KConfig>
#include <KConfigGroup>
#include <QSet>
#include <QStandardPaths>
#include <QStringList>

#include <string>
#include <utility>

namespace fluctus::storage {

namespace {
const QString kGroupPrefix = QStringLiteral("Stack-");
const QString kGeneralGroup = QStringLiteral("General");
const QString kOrderKey = QStringLiteral("Order");
const QString kNameKey = QStringLiteral("Name");
const QString kIconKey = QStringLiteral("Icon");
const QString kAppsKey = QStringLiteral("Apps");
} // namespace

QString KConfigStackStore::defaultFilePath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/fluctus-stacksrc");
}

KConfigStackStore::KConfigStackStore()
    : m_filePath(defaultFilePath()) {}

KConfigStackStore::KConfigStackStore(QString filePath)
    : m_filePath(std::move(filePath)) {}

std::vector<core::Stack> KConfigStackStore::load() {
    KConfig config(m_filePath, KConfig::SimpleConfig);

    // Ordered ids first, then any remaining groups (orphans, hand-edited files) in file order.
    QStringList ids = config.group(kGeneralGroup).readEntry(kOrderKey, QStringList());
    QSet<QString> seen(ids.begin(), ids.end());
    for (const QString &group : config.groupList()) {
        if (group.startsWith(kGroupPrefix)) {
            const QString id = group.mid(kGroupPrefix.size());
            if (!id.isEmpty() && !seen.contains(id)) {
                seen.insert(id);
                ids.append(id);
            }
        }
    }

    std::vector<core::Stack> stacks;
    QSet<QString> emitted;
    for (const QString &id : std::as_const(ids)) {
        if (id.isEmpty() || emitted.contains(id) || !config.hasGroup(kGroupPrefix + id)) {
            continue;
        }
        const KConfigGroup group = config.group(kGroupPrefix + id);
        std::vector<std::string> record{
            id.toStdString(),
            group.readEntry(kNameKey, QString()).toStdString(),
            group.readEntry(kIconKey, QString()).toStdString(),
        };
        const QStringList apps = group.readEntry(kAppsKey, QStringList());
        for (const QString &app : apps) {
            record.push_back(app.toStdString());
        }
        core::Stack stack;
        if (core::Stack::deserialize(record, stack)) {
            emitted.insert(id);
            stacks.push_back(std::move(stack));
        }
    }
    return stacks;
}

bool KConfigStackStore::save(const std::vector<core::Stack> &stacks) {
    KConfig config(m_filePath, KConfig::SimpleConfig);

    QStringList order;
    for (const core::Stack &stack : stacks) {
        const QString id = QString::fromStdString(stack.id());
        if (id.isEmpty()) {
            continue;
        }
        QStringList apps;
        for (const std::string &app : stack.apps()) {
            apps.append(QString::fromStdString(app));
        }
        KConfigGroup group = config.group(kGroupPrefix + id);
        group.writeEntry(kNameKey, QString::fromStdString(stack.name()));
        group.writeEntry(kIconKey, QString::fromStdString(stack.iconName()));
        group.writeEntry(kAppsKey, apps);
        order.append(id);
    }

    // Stacks present in the file but not in `stacks` keep their groups (orphans) and stay out
    // of Order until saved again; load() appends them.
    config.group(kGeneralGroup).writeEntry(kOrderKey, order);
    return config.sync();
}

} // namespace fluctus::storage
