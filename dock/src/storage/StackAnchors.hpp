// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/Stack.hpp"

#include <QString>
#include <QStringList>
#include <QUrl>

#include <cstdint>
#include <vector>

namespace fluctus::storage {

/// Stack "anchors": one tiny `.desktop` file per stack, stored OUTSIDE the application
/// directories (`~/.local/share/fluctus-dock/stacks/fluctus-stack-<uuid>.desktop`). The dock pins
/// the anchor as an ordinary launcher, so TasksModel gives us ordering, persistence and drag
/// reordering for free; the file only supplies name and icon. It never launches anything
/// (`Exec=true`, `NoDisplay=true`).
///
/// The anchors are a regenerable cache: the stacks themselves live in the dock's config, and a
/// missing anchor is rewritten from them. The cache is shared by every dock on the machine, so
/// it is only ever written for stacks the writing dock owns.
///
/// Detection accepts only anchors whose file name carries a UUID. Hand-made test anchors such
/// as `fluctus-stack-test1.desktop` are intentionally NOT recognised as stacks.
class StackAnchors {
public:
    enum class Lookup : std::uint8_t {
        NotStack, ///< not one of our anchors
        Present,  ///< a valid anchor file exists
        Missing,  ///< a well-formed anchor name whose file does not exist (heal candidate)
    };

    struct Result {
        Lookup lookup{Lookup::NotStack};
        QString stackId;
    };

    /// Default directory under `QStandardPaths::GenericDataLocation`.
    StackAnchors();
    /// Explicit directory (tests).
    explicit StackAnchors(const QString &dir);

    [[nodiscard]] const QString &dir() const noexcept { return m_dir; }
    [[nodiscard]] static QString defaultDir();

    /// True for a lowercase RFC 4122 UUID without braces.
    [[nodiscard]] static bool isValidStackId(const QString &id);
    /// Length of the "[activity,...]\n" prefix TasksModel puts before an activity-scoped launcher,
    /// or 0 when the entry has none. The launcher itself starts right after it.
    [[nodiscard]] static qsizetype activityPrefixLength(const QString &entry);

    [[nodiscard]] QString anchorPath(const QString &stackId) const;
    [[nodiscard]] bool anchorExists(const QString &stackId) const;
    /// The exact file content written for `stack`.
    [[nodiscard]] static QByteArray anchorContent(const core::Stack &stack);

    /// Makes the anchor for `stack` exist with current content. Writes atomically (QSaveFile)
    /// and only when the content differs, so an up-to-date anchor is never touched. Returns
    /// false for an invalid id or when writing failed.
    [[nodiscard]] bool writeAnchor(const core::Stack &stack) const;

    /// Recreates anchors that are missing. Existing files are left alone. Returns how many
    /// were written.
    [[nodiscard]] int healAll(const std::vector<core::Stack> &stacks) const;

    /// PURE lookup: classifies a launcher URL and never writes anything (it is called from QML
    /// bindings). A stack anchor is recognised by its file name (`fluctus-stack-<uuid>.desktop`)
    /// in ANY directory, not by where it lives: a panel copied from another machine keeps its
    /// pins. `Present` additionally requires the file's `X-Fluctus-Stack-Id` to match the id in
    /// the file name; a file with a different id is `NotStack`; a file that does not exist is
    /// `Missing`.
    [[nodiscard]] Result classify(const QUrl &launcherUrl) const;
    [[nodiscard]] QString stackIdForUrl(const QUrl &launcherUrl) const;

    /// Points one launcher-list entry at this machine's anchor file when it names a stack anchor
    /// (by file name) anywhere else. Entries are returned unchanged, byte for byte, when they are
    /// not stack anchors, already point here, have no anchor file here to point at (a stack this
    /// dock does not own is never healed), or name an existing file that is not that stack's
    /// anchor. Keeps the `[activity,...]\n` prefix and any query string of the entry. Accepts
    /// `file:` URLs and plain absolute paths. Pure and idempotent.
    [[nodiscard]] QString rewriteLauncher(const QString &entry) const;
    /// `rewriteLauncher` over a whole list. Entries are replaced in place (so the pin order is
    /// kept); a rewritten entry that equals one already in the list is dropped instead of
    /// creating a duplicate. Idempotent: running it on its own result changes nothing, so
    /// writing the result back cannot loop.
    [[nodiscard]] QStringList rewriteLaunchers(const QStringList &entries) const;

private:
    QString m_dir;
};

} // namespace fluctus::storage
