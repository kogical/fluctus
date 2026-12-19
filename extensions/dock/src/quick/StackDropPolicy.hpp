// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <Qt>

#include <functional>
#include <optional>

namespace fluctus::quick {

/// What a drag offers, reduced to plain data so the rules can be tested without a window system.
struct StackDropOffer {
    QList<QUrl> urls;        ///< `drop.urls` (empty when the drag carries none).
    QStringList formats;     ///< MIME formats the drag carries.
    QStringList taskUrls;    ///< Lines of `text/x-orgkdeplasmataskmanager_taskurl`, when present.
    Qt::DropActions supported = Qt::IgnoreAction; ///< Actions the source offers.
};

/// Outcome for one drop: what to add, why the rest is refused, and the action to tell the source.
struct StackDropDecision {
    Qt::DropAction action = Qt::IgnoreAction; ///< `Qt::IgnoreAction` means refuse (no add).
    QStringList added;                        ///< Storage ids to add (verbatim, deduplicated).
    QStringList refused;                      ///< One human-readable line per refused item.
};

/// Pure rules for dropping apps onto a stack. A drop may only ever add storage ids to a stack's
/// list. Nothing here (or in its callers) may delete, move or rewrite a dropped file, so a source
/// that is told "moved" must never lose its file: Copy or Link are preferred, and Move is only
/// accepted for read-only system application folders.
///
/// Ported rules (from Dan's App Stack plasmoid): the id patterns, the accepted URL forms, the
/// move-only safety rule. The KDE service lookup is injected (`AppExists`), so this stays
/// KDE-free and unit-testable.
class StackDropPolicy {
public:
    /// True when the storage id names an installed application.
    using AppExists = std::function<bool(const QString &storageId)>;

    /// Task-manager drags carry the app link here, not in a URL list.
    static constexpr auto kTaskUrlFormat = "text/x-orgkdeplasmataskmanager_taskurl";

    /// `appDirs`: folders whose .desktop files count as installed apps (a dropped absolute path
    /// outside them is refused). `systemFolders`: read-only folders where a Move may be accepted.
    StackDropPolicy(AppExists exists, QStringList appDirs, QStringList systemFolders);

    /// Policy with the real application folders (user, system, Flatpak exports) and system
    /// folders (/usr/share/applications/, /usr/local/share/applications/, /var/lib/flatpak/).
    [[nodiscard]] static StackDropPolicy forThisSystem(AppExists exists);

    /// The app links a drag carries: its URLs, else the task-manager format with the `?...`
    /// settings stripped. Empty when it carries neither.
    [[nodiscard]] static QStringList linksOf(const StackDropOffer &offer);

    /// The storage id one link stands for, or `std::nullopt` with `reason` set. Accepts
    /// `applications:<id>.desktop`, `file:///<path>.desktop` inside an application folder, and a
    /// bare desktop id; anything else (web links, folders, other files) is refused. The id is the
    /// original trimmed id, not a normalised key (so per-user web app ids stay verbatim).
    [[nodiscard]] std::optional<QString> resolve(const QString &link, QString *reason = nullptr) const;

    /// True when the URL names a file inside a read-only system application folder, judged on the
    /// path the source sent (the file a move would remove). Paths with `//`, `.` or `..` segments
    /// are never system paths.
    [[nodiscard]] bool inSystemFolder(const QUrl &url) const;

    /// Decides a drop against the ids already in the stack (duplicates: same normalised id only,
    /// within this stack only).
    [[nodiscard]] StackDropDecision decide(const StackDropOffer &offer, const QStringList &existingIds) const;

private:
    [[nodiscard]] QStringList judge(
        const QStringList &links, const QStringList &existingIds, QStringList &added
    ) const; // returns the refusal lines
    [[nodiscard]] QString moveRefusal(const StackDropOffer &offer, bool verdictAcceptsAll) const;

    AppExists m_exists;
    QStringList m_appDirs;
    QStringList m_systemFolders;
};

} // namespace fluctus::quick
