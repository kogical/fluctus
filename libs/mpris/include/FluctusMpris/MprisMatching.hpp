// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Pure helpers behind MprisModel and MprisPlayer: reading MPRIS track metadata and matching a
// player to a task (launcher URL and process id). No D-Bus, so the tests run them headless.
#pragma once

#include <QString>
#include <QStringView>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>

#include <functional>

namespace fluctus::mpris {

/// Well-known bus name prefix every MPRIS player owns ("org.mpris.MediaPlayer2.<name>[.<instance>]").
inline constexpr QStringView busNamePrefix{u"org.mpris.MediaPlayer2."};

/// The `Metadata` map of the current track, as the spec's xesam / mpris keys.
struct TrackMetadata {
    QString trackId;
    QString title;
    /// `xesam:artist` entries joined with ", ".
    QString artist;
    QString album;
    QUrl artUrl;
    QUrl url;
    /// Track length in microseconds; 0 when the player does not say.
    qint64 lengthUs{0};

    /// Reads a Metadata map. Accepts the wrong value types real players send (a string for
    /// `xesam:artist`, an int32 or double for `mpris:length`) and falls back to the file name of
    /// `xesam:url` for a missing title.
    [[nodiscard]] static TrackMetadata fromMap(const QVariantMap &map);
    [[nodiscard]] bool operator==(const TrackMetadata &) const = default;
};

/// Turns a value from a D-Bus reply into plain Qt types: an `a{sv}` that arrived as a
/// QDBusArgument becomes a QVariantMap (recursively), so callers never see QDBusArgument.
[[nodiscard]] QVariant unwrapDBusValue(const QVariant &value);

/// The desktop file id a task launcher URL names, without ".desktop" or any query:
/// "applications:org.kde.elisa.desktop" -> "org.kde.elisa",
/// "file:///usr/share/applications/firefox.desktop?wmClass=x" -> "firefox". Empty when none.
[[nodiscard]] QString desktopEntryFromLauncherUrl(const QUrl &launcherUrl);

/// The player name in an MPRIS bus name, without the instance suffix:
/// "org.mpris.MediaPlayer2.vlc.instance4711" -> "vlc". Empty for a name outside the MPRIS prefix.
[[nodiscard]] QString playerNameFromBusName(QStringView busName);

/// True when a player's desktop entry (its `DesktopEntry` property, or the name from its bus name)
/// names the same application as a launcher's desktop entry. Compares case-insensitively, as a
/// whole, or a bare name against the other's last reverse-DNS component, so "firefox" matches
/// "org.mozilla.firefox" but "org.kde.kdeconnect.app" does not match "com.example.app".
[[nodiscard]] bool desktopEntriesMatch(QStringView playerEntry, QStringView launcherEntry);

/// Parent process id of a process, or 0 when unknown.
using ParentPidLookup = std::function<uint(uint pid)>;

/// Reads the parent pid from /proc/<pid>/stat; 0 when the process is gone or unreadable.
[[nodiscard]] uint parentPidFromProc(uint pid);

/// True when `ancestor` is a strict ancestor of `pid`, walking at most `maxDepth` parents.
/// Stops at pid 1, at 0 and at a loop, so a bad lookup cannot hang the caller.
[[nodiscard]] bool isDescendantOf(uint pid, uint ancestor, const ParentPidLookup &parentOf, int maxDepth = 16);

} // namespace fluctus::mpris
