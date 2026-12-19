// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/MediaSources.hpp"

#include "core/MediaLogic.hpp"

#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <chrono>

namespace fluctus::media::backend {

using fluctus::mpris::MprisModel;
using fluctus::mpris::MprisPlayer;

namespace {

[[nodiscard]] qint64 steadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/// The `Icon=` of a desktop file's `[Desktop Entry]` group.
[[nodiscard]] QString iconFromDesktopFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    bool inEntry = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        if (line.startsWith(u'[')) {
            if (inEntry) {
                break;
            }
            inEntry = line == QLatin1String("[Desktop Entry]");
        } else if (inEntry && line.startsWith(QLatin1String("Icon="))) {
            return line.mid(5).trimmed();
        }
    }
    return {};
}

} // namespace

MediaSources::MediaSources(QObject *parent)
    : MediaSources(new MprisModel, parent) {
    m_players->setParent(this);
}

MediaSources::MediaSources(MprisModel *players, QObject *parent)
    : QAbstractListModel(parent)
    , m_players(players) {
    connect(&m_pausedCheck, &QTimer::timeout, this, &MediaSources::reorder);
    connectModel();
    syncPlayers();
}

MediaSources::~MediaSources() = default;

void MediaSources::connectModel() {
    if (!m_players) {
        return;
    }
    connect(m_players, &QAbstractItemModel::rowsInserted, this, &MediaSources::syncPlayers);
    connect(m_players, &QAbstractItemModel::rowsRemoved, this, &MediaSources::syncPlayers);
    connect(m_players, &QAbstractItemModel::modelReset, this, &MediaSources::syncPlayers);
}

int MediaSources::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int MediaSources::count() const {
    return static_cast<int>(m_rows.size());
}

int MediaSources::playingCount() const {
    return m_playingCount;
}

MprisPlayer *MediaSources::best() const {
    return m_best;
}

QVariant MediaSources::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= count()) {
        return {};
    }
    MprisPlayer *player = m_rows[static_cast<std::size_t>(index.row())];
    const auto it = std::ranges::find_if(m_entries, [player](const Entry &e) { return e.player == player; });
    if (it == m_entries.end() || !player) {
        return {};
    }
    switch (static_cast<Role>(role)) {
    case Role::PlayerRole:
        return QVariant::fromValue(player);
    case Role::KeyRole:
        return it->key;
    case Role::NameRole:
        return player->identity().isEmpty() ? it->key : player->identity();
    case Role::IconNameRole:
        return it->iconName;
    case Role::PlayingRole:
        return player->isPlaying();
    case Role::BestRole:
        return player == m_best;
    }
    return {};
}

QHash<int, QByteArray> MediaSources::roleNames() const {
    return {
        {static_cast<int>(Role::PlayerRole), "player"},
        {static_cast<int>(Role::KeyRole), "key"},
        {static_cast<int>(Role::NameRole), "name"},
        {static_cast<int>(Role::IconNameRole), "iconName"},
        {static_cast<int>(Role::PlayingRole), "playing"},
        {static_cast<int>(Role::BestRole), "best"},
    };
}

void MediaSources::setPinnedKey(const QString &key) {
    if (m_pinnedKey == key) {
        return;
    }
    m_pinnedKey = key;
    Q_EMIT pinnedKeyChanged();
    reorder();
}

void MediaSources::setExcludedKeys(const QStringList &keys) {
    if (m_excluded == keys) {
        return;
    }
    m_excluded = keys;
    Q_EMIT filterChanged();
    reorder();
}

void MediaSources::setHideKdeConnect(bool hide) {
    if (m_hideKdeConnect == hide) {
        return;
    }
    m_hideKdeConnect = hide;
    Q_EMIT filterChanged();
    reorder();
}

void MediaSources::setPausedTimeout(int ms) {
    ms = std::max(0, ms);
    if (m_pausedTimeout == ms) {
        return;
    }
    m_pausedTimeout = ms;
    // Paused sources leave once their time is up, so look again a few times per timeout.
    if (m_pausedTimeout > 0) {
        m_pausedCheck.start(std::clamp(m_pausedTimeout / 4, 50, 10'000));
    } else {
        m_pausedCheck.stop();
    }
    Q_EMIT filterChanged();
    reorder();
}

void MediaSources::setHideBrowsers(bool hide) {
    if (m_hideBrowsers == hide) {
        return;
    }
    m_hideBrowsers = hide;
    Q_EMIT filterChanged();
    reorder();
}

MprisPlayer *MediaSources::playerAt(int row) const {
    return row >= 0 && row < count() ? m_rows[static_cast<std::size_t>(row)] : nullptr;
}

QString MediaSources::iconFor(MprisPlayer *player) const {
    const auto it = std::ranges::find_if(m_entries, [player](const Entry &e) { return e.player == player; });
    return it != m_entries.end() ? it->iconName : iconNameFor(player ? player->desktopEntry() : QString());
}

QVariantList MediaSources::others() const {
    QVariantList list;
    for (MprisPlayer *player : m_rows) {
        if (player != m_best) {
            list.append(QVariant::fromValue(player));
        }
    }
    return list;
}

void MediaSources::togglePin(MprisPlayer *player) {
    if (!player) {
        return;
    }
    const QString key = keyFor(player);
    setPinnedKey(m_pinnedKey == key ? QString() : key);
}

void MediaSources::touch(MprisPlayer *player) {
    if (Entry *entry = entryFor(player)) {
        entry->lastActive = tick();
        reorder();
    }
}

std::vector<MediaSources::Claim> MediaSources::claims() const {
    std::vector<Claim> list;
    list.reserve(m_entries.size());
    for (const auto &entry : m_entries) {
        if (entry.player) {
            list.push_back({.pid = entry.player->pid(), .key = entry.key, .identity = entry.player->identity()});
        }
    }
    return list;
}

QString MediaSources::keyFor(const MprisPlayer *player) {
    if (!player) {
        return {};
    }
    const QString name = fluctus::mpris::playerNameFromBusName(player->busName());
    return QString::fromStdString(core::sourceKey(player->desktopEntry().toStdString(), name.toStdString()));
}

QString MediaSources::iconNameFor(const QString &desktopEntry) {
    if (desktopEntry.isEmpty()) {
        return QStringLiteral("applications-multimedia");
    }
    const QString path = QStandardPaths::locate(
        QStandardPaths::ApplicationsLocation, desktopEntry + QStringLiteral(".desktop")
    );
    const QString icon = path.isEmpty() ? QString() : iconFromDesktopFile(path);
    return icon.isEmpty() ? desktopEntry : icon;
}

qint64 MediaSources::tick() {
    // Strictly increasing, so two changes in the same millisecond still have an order.
    static qint64 last = 0;
    last = std::max(last + 1, QDateTime::currentMSecsSinceEpoch());
    return last;
}

MediaSources::Entry *MediaSources::entryFor(const MprisPlayer *player) {
    const auto it = std::ranges::find_if(m_entries, [player](const Entry &e) { return e.player == player; });
    return it == m_entries.end() ? nullptr : &*it;
}

void MediaSources::syncPlayers() {
    std::vector<MprisPlayer *> current;
    if (m_players) {
        for (int row = 0; row < m_players->rowCount(); ++row) {
            if (MprisPlayer *player = m_players->playerAt(row)) {
                current.push_back(player);
            }
        }
    }
    std::erase_if(m_entries, [&current](const Entry &e) {
        return !e.player || std::ranges::find(current, e.player.data()) == current.end();
    });
    for (MprisPlayer *player : current) {
        if (!entryFor(player)) {
            track(player);
        }
    }
    reorder();
}

void MediaSources::track(MprisPlayer *player) {
    Entry entry;
    entry.player = player;
    entry.key = keyFor(player);
    entry.iconName = iconNameFor(player->desktopEntry());
    if (player->isPlaying()) {
        entry.playingSince = tick();
        entry.lastActive = entry.playingSince;
    } else {
        entry.idleSince = steadyMs();
    }
    m_entries.push_back(entry);

    connect(player, &MprisPlayer::playbackStatusChanged, this, [this, player]() {
        if (Entry *e = entryFor(player)) {
            e->lastActive = tick();
            if (player->isPlaying()) {
                e->playingSince = e->lastActive;
                e->idleSince = 0;
            } else if (e->idleSince == 0) {
                e->idleSince = steadyMs();
            }
        }
        reorder();
    });
    // A track arriving or going can make an idle player a source again, or the reverse.
    connect(player, &MprisPlayer::metadataChanged, this, &MediaSources::reorder);
    connect(player, &MprisPlayer::identityChanged, this, [this, player]() {
        if (Entry *e = entryFor(player)) {
            e->key = keyFor(player);
            e->iconName = iconNameFor(player->desktopEntry());
            Q_EMIT sourceSeen(e->key, player->identity(), e->iconName);
        }
        reorder();
    });
    Q_EMIT sourceSeen(entry.key, player->identity(), entry.iconName);
}

bool MediaSources::isShown(const Entry &entry) const {
    if (!entry.player) {
        return false;
    }
    if (m_excluded.contains(entry.key)) {
        return false;
    }
    // With a timeout set, a source that stopped playing leaves once the time is up.
    // A pinned source stays.
    if (m_pausedTimeout > 0 && !entry.player->isPlaying() && entry.idleSince > 0 && entry.key != m_pinnedKey
        && steadyMs() - entry.idleSince >= m_pausedTimeout) {
        return false;
    }
    // A browser with no media tab keeps its player on the bus, stopped and empty: nothing to show.
    if (entry.player->playbackStatus() == MprisPlayer::PlaybackStatus::Stopped && entry.player->track().isEmpty()) {
        return false;
    }
    const std::string bus = entry.player->busName().toStdString();
    if (m_hideKdeConnect && core::isKdeConnect(bus)) {
        return false;
    }
    if (m_hideBrowsers && core::isBrowser(entry.key.toStdString(), bus)) {
        return false;
    }
    return true;
}

void MediaSources::reorder() {
    std::vector<const Entry *> shown;
    for (const auto &entry : m_entries) {
        if (isShown(entry)) {
            shown.push_back(&entry);
        }
    }
    // Plasma Browser Integration mirrors the browser's own player with the cover and the page;
    // when it covers a browser, hide that browser's own player so the tab shows once.
    QSet<QString> mirrored;
    for (const Entry *e : shown) {
        if (core::isBrowserIntegration(e->player->busName().toStdString())) {
            mirrored.insert(e->key);
        }
    }
    if (!mirrored.isEmpty()) {
        std::erase_if(shown, [&mirrored](const Entry *e) {
            return mirrored.contains(e->key) && !core::isBrowserIntegration(e->player->busName().toStdString());
        });
    }

    if (!m_pinnedKey.isEmpty()
        && std::ranges::none_of(shown, [this](const Entry *e) { return e->key == m_pinnedKey; })) {
        m_pinnedKey.clear();
        Q_EMIT pinnedKeyChanged();
    }

    std::vector<core::SourceState> states;
    states.reserve(shown.size());
    for (const Entry *e : shown) {
        states.push_back({
            .playing = e->player->isPlaying(),
            .playingSince = e->playingSince,
            .lastActive = e->lastActive,
            .pinned = !m_pinnedKey.isEmpty() && e->key == m_pinnedKey,
        });
    }
    const int bestIndex = core::bestSource(states);
    MprisPlayer *best = bestIndex >= 0 ? shown[static_cast<std::size_t>(bestIndex)]->player.data() : nullptr;

    std::ranges::stable_sort(shown, [best](const Entry *a, const Entry *b) {
        if ((a->player == best) != (b->player == best)) {
            return a->player == best;
        }
        const bool aPlaying = a->player->isPlaying();
        const bool bPlaying = b->player->isPlaying();
        if (aPlaying != bPlaying) {
            return aPlaying;
        }
        if (aPlaying) {
            return a->playingSince > b->playingSince;
        }
        return a->lastActive > b->lastActive;
    });

    std::vector<MprisPlayer *> wanted;
    wanted.reserve(shown.size());
    for (const Entry *e : shown) {
        wanted.push_back(e->player.data());
    }

    const int oldCount = count();

    // Rows that went away, from the back so earlier indexes stay valid.
    for (int row = count() - 1; row >= 0; --row) {
        if (std::ranges::find(wanted, m_rows[static_cast<std::size_t>(row)]) == wanted.end()) {
            beginRemoveRows({}, row, row);
            m_rows.erase(m_rows.begin() + row);
            endRemoveRows();
        }
    }
    // Then walk the wanted order, moving rows up or inserting new ones.
    for (std::size_t i = 0; i < wanted.size(); ++i) {
        if (i < m_rows.size() && m_rows[i] == wanted[i]) {
            continue;
        }
        const auto found = std::ranges::find(m_rows.begin() + static_cast<std::ptrdiff_t>(i), m_rows.end(), wanted[i]);
        const int to = static_cast<int>(i);
        if (found != m_rows.end()) {
            const int from = static_cast<int>(found - m_rows.begin());
            beginMoveRows({}, from, from, {}, to);
            MprisPlayer *moved = *found;
            m_rows.erase(found);
            m_rows.insert(m_rows.begin() + to, moved);
            endMoveRows();
        } else {
            beginInsertRows({}, to, to);
            m_rows.insert(m_rows.begin() + to, wanted[i]);
            endInsertRows();
        }
    }

    const int playing = static_cast<int>(std::ranges::count_if(m_rows, [](const MprisPlayer *p) { return p->isPlaying(); }));
    if (!m_rows.empty()) {
        Q_EMIT dataChanged(index(0), index(count() - 1));
    }
    if (count() != oldCount) {
        Q_EMIT countChanged();
    }
    if (playing != m_playingCount) {
        m_playingCount = playing;
        Q_EMIT playingCountChanged();
    }
    if (best != m_best) {
        m_best = best;
        Q_EMIT bestChanged();
    }
    Q_EMIT sourcesChanged();
}

} // namespace fluctus::media::backend
