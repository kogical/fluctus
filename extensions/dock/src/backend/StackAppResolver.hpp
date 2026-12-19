// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "quick/StackAppsModel.hpp"

#include <QString>

namespace fluctus::backend {

/// Resolves stored stack app ids through KService. Read-only: it never writes or launches.
class StackAppResolver {
public:
    /// Name and icon for a stored id. Tries the id as given (the original id, as stored), then
    /// with ".desktop" appended. An unresolved id yields the raw id as the name and a
    /// placeholder icon, so the grid always shows something the user can remove.
    [[nodiscard]] static quick::StackAppEntry resolve(const QString &storageId);

    /// Starts the app for a stored id (same lookup as `resolve`). Returns false when the id does
    /// not resolve. Never touches the stack, the anchors or the pinned launchers.
    static bool launch(const QString &storageId);

    /// Path of the .desktop file for a stored id (same lookup as `resolve`), or empty.
    [[nodiscard]] static QString desktopFilePath(const QString &storageId);
};

} // namespace fluctus::backend
