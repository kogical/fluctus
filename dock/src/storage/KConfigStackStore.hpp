// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/StackStore.hpp"

#include <QString>

namespace fluctus::storage {

/// `StackStore` backed by a KConfig file (default `~/.config/fluctus-stacksrc`):
///
///     [General]
///     Order=<id>,<id>,...        # settings-page order ONLY
///
///     [Stack-<id>]
///     Name=...
///     Icon=...
///     Apps=firefox.desktop,org.kde.dolphin.desktop     # ordered
///
/// `[General] Order` must never be synced with the dock's pin order: that lives in
/// `Plasmoid.configuration.launchers` (the order of the stack anchors there).
///
/// Orphans: `save()` only upserts. A stack that is no longer pinned keeps its group, and
/// `load()` returns it after the ordered ones. There is intentionally no delete operation.
class KConfigStackStore final : public core::StackStore {
public:
    /// Default location under `QStandardPaths::GenericConfigLocation`.
    KConfigStackStore();
    /// Explicit file path (tests, or a relocated store).
    explicit KConfigStackStore(QString filePath);

    [[nodiscard]] std::vector<core::Stack> load() override;
    [[nodiscard]] bool save(const std::vector<core::Stack> &stacks) override;

    [[nodiscard]] const QString &filePath() const noexcept { return m_filePath; }
    [[nodiscard]] static QString defaultFilePath();

private:
    QString m_filePath;
};

} // namespace fluctus::storage
