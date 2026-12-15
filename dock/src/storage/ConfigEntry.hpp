// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>
#include <QVariant>

class KCoreConfigSkeleton;

namespace fluctus::storage {

/// Reads and writes one entry of a config scheme (the applet's `KConfigLoader`) by its entry
/// NAME (`stacks`, `launchers`: the `name` attribute in `main.xml`).
///
/// Never look an entry up with `KConfigLoader::findItem(group, key)`: a scheme built from an
/// applet's own `KConfigGroup` stores every item under the full group path
/// (`Containments`, `1`, `Applets`, `2`, `Configuration`, `General`, joined by U+001D), so
/// `findItem("General", key)` finds nothing there and a flat test file would hide that. The name
/// is the same in both cases.

/// The entry's current value, or an invalid `QVariant` when `scheme` is null or has no such entry.
[[nodiscard]] QVariant readConfigEntry(const KCoreConfigSkeleton *scheme, const QString &name);

/// Sets the entry and saves the scheme (which also updates `Plasmoid.configuration`). False when
/// `scheme` is null, has no such entry, or saving failed.
[[nodiscard]] bool writeConfigEntry(KCoreConfigSkeleton *scheme, const QString &name, const QVariant &value);

} // namespace fluctus::storage
