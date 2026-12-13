// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <QAbstractListModel>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace fluctus::updater::backend {

/// QML-facing list model of filtered, ranked pending updates and CVE fixes.
class UpdateListModel final : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum class Role : std::uint16_t {
        Title = Qt::UserRole + 1,
        OldVersion,
        NewVersion,
        VersionDelta,
        Source,
        SourceLabel,
        CollapsedCount,
        CveSeverity,
        CveSeverityLabel,
        CveIds,
        IsSecurityFix,
        IsUpstreamBump,
        IsVip,
        InstallState,
        InstallStateLabel,
    };

    explicit UpdateListModel(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const noexcept { return static_cast<int>(m_entries.size()); }
    [[nodiscard]] const std::vector<core::UpdateEntry> &entries() const noexcept { return m_entries; }

    void setEntries(std::vector<core::UpdateEntry> entries);

    /// Updates per-row live install states in place without resetting the model (preserves scroll
    /// position and QML animations).
    void applyLiveInstallStates(
        const std::unordered_set<std::string> &downloading,
        const std::unordered_set<std::string> &installing,
        const std::unordered_set<std::string> &installed,
        bool updateActive
    );

    /// Sets an explicit install state on a single row (used by live preview animation).
    void setRowInstallState(int row, core::PackageInstallState state);

    /// Resets all rows to `state` (`Idle` or `Queued`) without resetting the model.
    void setAllInstallStates(core::PackageInstallState state);

Q_SIGNALS:
    void countChanged();

private:
    std::vector<core::UpdateEntry> m_entries;
};

} // namespace fluctus::updater::backend
