// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// The media sources Fluctus Media shows: every MPRIS player that is not excluded, best first,
// then the ones playing, then the rest by when they were last used. Keeps rows in place across
// changes (moves, not resets), so list delegates and their animations survive.
#pragma once

#include "FluctusMpris/MprisModel.hpp"
#include "FluctusMpris/MprisPlayer.hpp"

#include <QAbstractListModel>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <vector>

namespace fluctus::media::backend {

class MediaSources : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int playingCount READ playingCount NOTIFY playingCountChanged)
    /// The source to feature; null when there is none.
    Q_PROPERTY(fluctus::mpris::MprisPlayer *best READ best NOTIFY bestChanged)
    /// A source picked by hand stays best until it goes away or is unpinned.
    Q_PROPERTY(QString pinnedKey READ pinnedKey WRITE setPinnedKey NOTIFY pinnedKeyChanged)
    Q_PROPERTY(QStringList excludedKeys READ excludedKeys WRITE setExcludedKeys NOTIFY filterChanged)
    Q_PROPERTY(bool hideKdeConnect READ hideKdeConnect WRITE setHideKdeConnect NOTIFY filterChanged)
    Q_PROPERTY(bool hideBrowsers READ hideBrowsers WRITE setHideBrowsers NOTIFY filterChanged)
    /// Milliseconds after which a source that stopped playing is left out; 0 keeps it.
    Q_PROPERTY(int pausedTimeout READ pausedTimeout WRITE setPausedTimeout NOTIFY filterChanged)

public:
    enum class Role : quint16 {
        PlayerRole = Qt::UserRole + 1,
        KeyRole,
        NameRole,
        IconNameRole,
        PlayingRole,
        BestRole,
    };
    Q_ENUM(Role)

    explicit MediaSources(QObject *parent = nullptr);
    /// Uses `players` instead of watching the session bus (tests).
    explicit MediaSources(fluctus::mpris::MprisModel *players, QObject *parent = nullptr);
    ~MediaSources() override;

    MediaSources(const MediaSources &) = delete;
    MediaSources &operator=(const MediaSources &) = delete;
    MediaSources(MediaSources &&) = delete;
    MediaSources &operator=(MediaSources &&) = delete;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] int count() const;
    [[nodiscard]] int playingCount() const;
    [[nodiscard]] fluctus::mpris::MprisPlayer *best() const;
    [[nodiscard]] QString pinnedKey() const { return m_pinnedKey; }
    void setPinnedKey(const QString &key);
    [[nodiscard]] QStringList excludedKeys() const { return m_excluded; }
    void setExcludedKeys(const QStringList &keys);
    [[nodiscard]] bool hideKdeConnect() const { return m_hideKdeConnect; }
    void setHideKdeConnect(bool hide);
    [[nodiscard]] bool hideBrowsers() const { return m_hideBrowsers; }
    void setHideBrowsers(bool hide);
    [[nodiscard]] int pausedTimeout() const { return m_pausedTimeout; }
    void setPausedTimeout(int ms);

    [[nodiscard]] Q_INVOKABLE fluctus::mpris::MprisPlayer *playerAt(int row) const;
    /// The icon name a player is shown with (its app's icon).
    [[nodiscard]] Q_INVOKABLE QString iconFor(fluctus::mpris::MprisPlayer *player) const;
    /// The other sources, for the card's chips: everything but the best one.
    [[nodiscard]] Q_INVOKABLE QVariantList others() const;
    /// Pins the source with this player (or unpins when it is already pinned).
    Q_INVOKABLE void togglePin(fluctus::mpris::MprisPlayer *player);
    /// Notes that the user controlled this source, so it counts as used last.
    Q_INVOKABLE void touch(fluctus::mpris::MprisPlayer *player);

    /// Every player's pid and key, excluded ones included, for matching audio streams.
    struct Claim {
        uint pid{0};
        QString key;
        QString identity;
    };
    [[nodiscard]] std::vector<Claim> claims() const;

    /// The key, display name and icon name a player is shown and remembered with.
    [[nodiscard]] static QString keyFor(const fluctus::mpris::MprisPlayer *player);
    [[nodiscard]] static QString iconNameFor(const QString &desktopEntry);

Q_SIGNALS:
    void countChanged();
    void playingCountChanged();
    void bestChanged();
    void pinnedKeyChanged();
    void filterChanged();
    /// A player appeared (excluded or not), for the remembered list on the Sources page.
    void sourceSeen(const QString &key, const QString &name, const QString &iconName);
    /// Emitted after any row is added, removed, moved or changed.
    void sourcesChanged();

private:
    struct Entry {
        QPointer<fluctus::mpris::MprisPlayer> player;
        QString key;
        QString iconName;
        qint64 playingSince{0};
        qint64 lastActive{0};
        /// Steady-clock milliseconds when it stopped playing (or was first seen not playing).
        qint64 idleSince{0};
    };

    void connectModel();
    void syncPlayers();
    void track(fluctus::mpris::MprisPlayer *player);
    [[nodiscard]] bool isShown(const Entry &entry) const;
    /// Recomputes which entries are shown and in what order, then moves rows to match.
    void reorder();
    [[nodiscard]] Entry *entryFor(const fluctus::mpris::MprisPlayer *player);
    [[nodiscard]] static qint64 tick();

    QPointer<fluctus::mpris::MprisModel> m_players;
    std::vector<Entry> m_entries;
    /// The shown players, in display order.
    std::vector<fluctus::mpris::MprisPlayer *> m_rows;
    fluctus::mpris::MprisPlayer *m_best{nullptr};
    int m_playingCount{0};
    QString m_pinnedKey;
    QStringList m_excluded;
    bool m_hideKdeConnect{false};
    bool m_hideBrowsers{false};
    int m_pausedTimeout{0};
    QTimer m_pausedCheck;
};

} // namespace fluctus::media::backend
