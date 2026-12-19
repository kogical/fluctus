// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/UpdateListModel.hpp"

#include <utility>

namespace fluctus::updater::backend {

UpdateListModel::UpdateListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int UpdateListModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_entries.size());
}

QVariant UpdateListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(m_entries.size())) {
        return {};
    }

    const core::UpdateEntry &entry = m_entries[static_cast<std::size_t>(index.row())];
    switch (static_cast<Role>(role)) {
    case Role::Title:
        return QString::fromStdString(entry.title);
    case Role::OldVersion:
        return QString::fromStdString(entry.oldVersion);
    case Role::NewVersion:
        return QString::fromStdString(entry.newVersion);
    case Role::VersionDelta:
        if (entry.oldVersion.empty()) {
            return QString::fromStdString(entry.newVersion);
        }
        return QString::fromStdString(entry.oldVersion + " → " + entry.newVersion);
    case Role::Source:
        return static_cast<int>(entry.source);
    case Role::SourceLabel:
        return QString::fromUtf8(core::sourceDisplayName(entry.source).data(),
                                 static_cast<qsizetype>(core::sourceDisplayName(entry.source).size()));
    case Role::CollapsedCount:
        return entry.collapsedCount;
    case Role::CveSeverity:
        return static_cast<int>(entry.cveSeverity);
    case Role::CveSeverityLabel:
        return QString::fromUtf8(core::severityDisplayName(entry.cveSeverity).data(),
                                 static_cast<qsizetype>(core::severityDisplayName(entry.cveSeverity).size()));
    case Role::CveIds: {
        QStringList ids;
        ids.reserve(static_cast<qsizetype>(entry.cveIds.size()));
        for (const auto &cve : entry.cveIds) {
            ids.append(QString::fromStdString(cve));
        }
        return ids;
    }
    case Role::IsSecurityFix:
        return entry.isSecurityFix;
    case Role::IsUpstreamBump:
        return entry.isUpstreamBump;
    case Role::IsVip:
        return entry.isVip;
    case Role::InstallState:
        return static_cast<int>(entry.installState);
    case Role::InstallStateLabel: {
        const auto label = core::installStateDisplayName(entry.installState);
        return QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
    }
    }
    return {};
}

QHash<int, QByteArray> UpdateListModel::roleNames() const {
    return {
        {static_cast<int>(Role::Title), "title"},
        {static_cast<int>(Role::OldVersion), "oldVersion"},
        {static_cast<int>(Role::NewVersion), "newVersion"},
        {static_cast<int>(Role::VersionDelta), "versionDelta"},
        {static_cast<int>(Role::Source), "source"},
        {static_cast<int>(Role::SourceLabel), "sourceLabel"},
        {static_cast<int>(Role::CollapsedCount), "collapsedCount"},
        {static_cast<int>(Role::CveSeverity), "cveSeverity"},
        {static_cast<int>(Role::CveSeverityLabel), "cveSeverityLabel"},
        {static_cast<int>(Role::CveIds), "cveIds"},
        {static_cast<int>(Role::IsSecurityFix), "isSecurityFix"},
        {static_cast<int>(Role::IsUpstreamBump), "isUpstreamBump"},
        {static_cast<int>(Role::IsVip), "isVip"},
        {static_cast<int>(Role::InstallState), "installState"},
        {static_cast<int>(Role::InstallStateLabel), "installStateLabel"},
    };
}

void UpdateListModel::setEntries(std::vector<core::UpdateEntry> entries) {
    const int oldCount = count();
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
    if (count() != oldCount) {
        Q_EMIT countChanged();
    }
}

void UpdateListModel::applyLiveInstallStates(
    const std::unordered_set<std::string> &downloading,
    const std::unordered_set<std::string> &installing,
    const std::unordered_set<std::string> &installed,
    bool updateActive
) {
    const QList<int> roles = {static_cast<int>(Role::InstallState), static_cast<int>(Role::InstallStateLabel)};

    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        auto &entry = m_entries[i];
        core::PackageInstallState next = updateActive
            ? core::PackageInstallState::Queued
            : core::PackageInstallState::Idle;

        if (updateActive) {
            auto matchesAny = [&](const std::unordered_set<std::string> &set) -> bool {
                if (set.empty()) {
                    return false;
                }
                if (entry.memberPackages.empty()) {
                    return set.contains(entry.title);
                }
                for (const auto &pkg : entry.memberPackages) {
                    if (set.contains(pkg)) {
                        return true;
                    }
                }
                return false;
            };
            auto matchesAll = [&](const std::unordered_set<std::string> &set) -> bool {
                if (set.empty()) {
                    return false;
                }
                if (entry.memberPackages.empty()) {
                    return set.contains(entry.title);
                }
                for (const auto &pkg : entry.memberPackages) {
                    if (!set.contains(pkg)) {
                        return false;
                    }
                }
                return true;
            };

            if (matchesAll(installed)) {
                next = core::PackageInstallState::Installed;
            } else if (matchesAny(installing) || (entry.collapsedCount > 1 && matchesAny(installed))) {
                next = core::PackageInstallState::Installing;
            } else if (matchesAny(downloading)) {
                next = core::PackageInstallState::Downloading;
            }
        }

        if (entry.installState != next) {
            entry.installState = next;
            const QModelIndex idx = index(static_cast<int>(i));
            Q_EMIT dataChanged(idx, idx, roles);
        }
    }
}

void UpdateListModel::setRowInstallState(int row, core::PackageInstallState state) {
    if (row < 0 || std::cmp_greater_equal(row, m_entries.size())) {
        return;
    }
    auto &entry = m_entries[static_cast<std::size_t>(row)];
    if (entry.installState == state) {
        return;
    }
    entry.installState = state;
    const QModelIndex idx = index(row);
    Q_EMIT dataChanged(idx, idx, {static_cast<int>(Role::InstallState), static_cast<int>(Role::InstallStateLabel)});
}

void UpdateListModel::setAllInstallStates(core::PackageInstallState state) {
    const QList<int> roles = {static_cast<int>(Role::InstallState), static_cast<int>(Role::InstallStateLabel)};
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (m_entries[i].installState != state) {
            m_entries[i].installState = state;
            const QModelIndex idx = index(static_cast<int>(i));
            Q_EMIT dataChanged(idx, idx, roles);
        }
    }
}

} // namespace fluctus::updater::backend
