// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "quick/AppPickerModel.hpp"

#include <QList>

namespace fluctus::backend {

/// Every installed application the user could put in a stack, from KApplicationTrader (public
/// KDE API). That includes per-user apps and web apps in `~/.local/share/applications`. Entries
/// the system hides (`NoDisplay`) are left out. Read-only.
class AppCatalog {
public:
    [[nodiscard]] static QList<quick::AppEntry> installedApps();
    /// `installedApps` as the injectable source `AppPickerModel` takes.
    [[nodiscard]] static quick::AppSourceFn source();
};

} // namespace fluctus::backend
