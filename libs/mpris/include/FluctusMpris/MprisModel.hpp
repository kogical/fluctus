// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Every MPRIS media player on the session bus, as a list model. A player joins the model once its
// properties and pid are known, so a row is complete the moment it appears.
//
//     auto *players = new fluctus::mpris::MprisModel(this);
//     if (auto *player = players->playerForLauncherUrl(QUrl("applications:org.kde.elisa.desktop"), pid))
//         player->playPause();
#pragma once

#include "FluctusMpris/MprisMatching.hpp"
#include "FluctusMpris/MprisPlayer.hpp"

#include <QAbstractListModel>
#include <QDBusConnection>
#include <QPointer>
#include <QUrl>

#include <cstdint>
#include <memory>
#include <vector>

class QDBusServiceWatcher;

namespace fluctus::mpris {

class MprisModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum class Role : std::uint16_t {
        PlayerRole = Qt::UserRole + 1,
        BusNameRole,
        IdentityRole,
        DesktopEntryRole,
        PlaybackStatusRole,
        TrackRole,
        ArtistRole,
        ArtUrlRole,
    };
    Q_ENUM(Role)

    /// Watches the session bus.
    explicit MprisModel(QObject *parent = nullptr);
    /// Watches `bus` (tests use a private bus).
    explicit MprisModel(QDBusConnection bus, QObject *parent = nullptr);
    ~MprisModel() override;

    MprisModel(const MprisModel &) = delete;
    MprisModel &operator=(const MprisModel &) = delete;
    MprisModel(MprisModel &&) = delete;
    MprisModel &operator=(MprisModel &&) = delete;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const;

    [[nodiscard]] Q_INVOKABLE fluctus::mpris::MprisPlayer *playerAt(int row) const;
    [[nodiscard]] Q_INVOKABLE fluctus::mpris::MprisPlayer *playerForBusName(const QString &busName) const;

    /// The player that belongs to a task: first one whose process is `pid`, then one whose process
    /// `pid` started (browsers and Electron apps often play from a child), then one whose desktop
    /// entry matches the launcher URL. Null when none does. `pid` may be 0 and the URL empty.
    [[nodiscard]] Q_INVOKABLE fluctus::mpris::MprisPlayer *playerForLauncherUrl(const QUrl &launcherUrl, uint pid) const;

    /// Replaces the /proc lookup behind the child-process match (tests).
    void setParentPidLookup(ParentPidLookup lookup);

Q_SIGNALS:
    void countChanged();

private:
    void addPlayer(const QString &busName);
    void removePlayer(const QString &busName);
    void insertReady(MprisPlayer *player);
    void emitRowChanged(const MprisPlayer *player, const QList<int> &roles);
    [[nodiscard]] int rowOf(const MprisPlayer *player) const;

    QDBusConnection m_bus;
    std::unique_ptr<QDBusServiceWatcher> m_watcher;
    /// Players whose first reads are still in flight; not rows yet.
    std::vector<QPointer<MprisPlayer>> m_pending;
    std::vector<QPointer<MprisPlayer>> m_players;
    ParentPidLookup m_parentOf{parentPidFromProc};
};

} // namespace fluctus::mpris
