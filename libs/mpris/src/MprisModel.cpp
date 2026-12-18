// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "FluctusMpris/MprisModel.hpp"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

#include <algorithm>
#include <utility>

namespace fluctus::mpris {

namespace {

[[nodiscard]] constexpr int roleId(MprisModel::Role role) { return static_cast<int>(role); }

[[nodiscard]] bool isPlayerName(const QString &name) { return name.startsWith(busNamePrefix); }

} // namespace

MprisModel::MprisModel(QObject *parent)
    : MprisModel(QDBusConnection::sessionBus(), parent) {}

MprisModel::MprisModel(QDBusConnection bus, QObject *parent)
    : QAbstractListModel(parent)
    , m_bus(std::move(bus)) {
    if (!m_bus.isConnected()) {
        return;
    }
    // A trailing '*' watches the whole org.mpris.MediaPlayer2 namespace (arg0namespace match).
    m_watcher = std::make_unique<QDBusServiceWatcher>(QStringLiteral("org.mpris.MediaPlayer2*"), m_bus,
                                                      QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_watcher.get(), &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &oldOwner, const QString &newOwner) {
                if (!isPlayerName(name)) {
                    return;
                }
                if (!oldOwner.isEmpty()) {
                    removePlayer(name);
                }
                if (!newOwner.isEmpty()) {
                    addPlayer(name);
                }
            });

    const QDBusMessage listNames = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                                                  QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(listNames), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QStringList> reply = *call;
        if (!reply.isError()) {
            for (const QString &name : reply.value()) {
                if (isPlayerName(name)) {
                    addPlayer(name);
                }
            }
        }
        call->deleteLater();
    });
}

MprisModel::~MprisModel() = default;

int MprisModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : count();
}

int MprisModel::count() const { return static_cast<int>(m_players.size()); }

QVariant MprisModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const MprisPlayer *player = m_players[static_cast<std::size_t>(index.row())];
    if (player == nullptr) {
        return {};
    }
    switch (static_cast<Role>(role)) {
    case Role::PlayerRole:
        return QVariant::fromValue(const_cast<MprisPlayer *>(player)); // NOLINT(cppcoreguidelines-pro-type-const-cast): QML needs a mutable pointer
    case Role::IdentityRole:
        return player->identity();
    case Role::BusNameRole:
        return player->busName();
    case Role::DesktopEntryRole:
        return player->desktopEntry();
    case Role::PlaybackStatusRole:
        return QVariant::fromValue(player->playbackStatus());
    case Role::TrackRole:
        return player->track();
    case Role::ArtistRole:
        return player->artist();
    case Role::ArtUrlRole:
        return player->artUrl();
    }
    return role == Qt::DisplayRole ? QVariant(player->identity()) : QVariant();
}

QHash<int, QByteArray> MprisModel::roleNames() const {
    return {
        {roleId(Role::PlayerRole), "player"},
        {Qt::DisplayRole, "display"},
        {roleId(Role::BusNameRole), "busName"},
        {roleId(Role::IdentityRole), "identity"},
        {roleId(Role::DesktopEntryRole), "desktopEntry"},
        {roleId(Role::PlaybackStatusRole), "playbackStatus"},
        {roleId(Role::TrackRole), "track"},
        {roleId(Role::ArtistRole), "artist"},
        {roleId(Role::ArtUrlRole), "artUrl"},
    };
}

MprisPlayer *MprisModel::playerAt(int row) const {
    if (row < 0 || row >= count()) {
        return nullptr;
    }
    return m_players[static_cast<std::size_t>(row)];
}

MprisPlayer *MprisModel::playerForBusName(const QString &busName) const {
    const auto it = std::ranges::find_if(m_players, [&](const QPointer<MprisPlayer> &player) {
        return player && player->busName() == busName;
    });
    return it == m_players.end() ? nullptr : it->data();
}

MprisPlayer *MprisModel::playerForLauncherUrl(const QUrl &launcherUrl, uint pid) const {
    if (pid > 0) {
        for (const QPointer<MprisPlayer> &player : m_players) {
            if (player && player->pid() == pid) {
                return player;
            }
        }
        for (const QPointer<MprisPlayer> &player : m_players) {
            if (player && isDescendantOf(player->pid(), pid, m_parentOf)) {
                return player;
            }
        }
    }

    const QString launcherEntry = desktopEntryFromLauncherUrl(launcherUrl);
    if (launcherEntry.isEmpty()) {
        return nullptr;
    }
    for (const QPointer<MprisPlayer> &player : m_players) {
        if (!player) {
            continue;
        }
        const QString entry = player->desktopEntry().isEmpty() ? playerNameFromBusName(player->busName()) : player->desktopEntry();
        if (desktopEntriesMatch(entry, launcherEntry)) {
            return player;
        }
    }
    return nullptr;
}

void MprisModel::setParentPidLookup(ParentPidLookup lookup) { m_parentOf = std::move(lookup); }

void MprisModel::addPlayer(const QString &busName) {
    const auto sameName = [&](const QPointer<MprisPlayer> &player) { return player && player->busName() == busName; };
    if (std::ranges::any_of(m_players, sameName) || std::ranges::any_of(m_pending, sameName)) {
        return;
    }
    auto *player = new MprisPlayer(m_bus, busName, this);
    m_pending.emplace_back(player);
    connect(player, &MprisPlayer::ready, this, [this, player] { insertReady(player); });
}

void MprisModel::removePlayer(const QString &busName) {
    const auto sameName = [&](const QPointer<MprisPlayer> &player) { return player && player->busName() == busName; };

    if (const auto pending = std::ranges::find_if(m_pending, sameName); pending != m_pending.end()) {
        (*pending)->deleteLater();
        m_pending.erase(pending);
    }
    if (const auto it = std::ranges::find_if(m_players, sameName); it != m_players.end()) {
        const int row = static_cast<int>(std::distance(m_players.begin(), it));
        beginRemoveRows({}, row, row);
        MprisPlayer *player = *it;
        m_players.erase(it);
        endRemoveRows();
        // Later, not now: QML may still be inside a handler that holds the player.
        player->deleteLater();
        Q_EMIT countChanged();
    }
}

void MprisModel::insertReady(MprisPlayer *player) {
    const auto pending = std::ranges::find_if(m_pending, [player](const QPointer<MprisPlayer> &p) { return p.data() == player; });
    if (pending == m_pending.end()) {
        return;
    }
    m_pending.erase(pending);

    const int row = count();
    beginInsertRows({}, row, row);
    m_players.emplace_back(player);
    endInsertRows();
    Q_EMIT countChanged();

    connect(player, &MprisPlayer::identityChanged, this, [this, player] {
        emitRowChanged(player, {Qt::DisplayRole, roleId(Role::IdentityRole), roleId(Role::DesktopEntryRole)});
    });
    connect(player, &MprisPlayer::playbackStatusChanged, this, [this, player] { emitRowChanged(player, {roleId(Role::PlaybackStatusRole)}); });
    connect(player, &MprisPlayer::metadataChanged, this, [this, player] {
        emitRowChanged(player, {roleId(Role::TrackRole), roleId(Role::ArtistRole), roleId(Role::ArtUrlRole)});
    });
}

void MprisModel::emitRowChanged(const MprisPlayer *player, const QList<int> &roles) {
    const int row = rowOf(player);
    if (row >= 0) {
        const QModelIndex changed = index(row);
        Q_EMIT dataChanged(changed, changed, roles);
    }
}

int MprisModel::rowOf(const MprisPlayer *player) const {
    const auto it = std::ranges::find_if(m_players, [player](const QPointer<MprisPlayer> &p) { return p.data() == player; });
    return it == m_players.end() ? -1 : static_cast<int>(std::distance(m_players.begin(), it));
}

} // namespace fluctus::mpris
