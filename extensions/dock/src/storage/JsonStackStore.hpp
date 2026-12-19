// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "core/StackStore.hpp"

#include <QString>

#include <functional>

namespace fluctus::storage {

/// `StackStore` that keeps every stack of ONE dock in a single JSON string:
///
///     [{"id":"<uuid>","name":"Dev","icon":"folder","apps":["firefox.desktop","org.kde.kate"]}, ...]
///
/// The array order is the settings-page order. The string itself lives wherever the two
/// accessors point; the applet passes closures over its own config entry (`stacks` in
/// `main.xml`, next to `launchers`), so stacks are per dock, like pins. Tests pass a plain
/// string, so this class needs no Plasma.
///
/// Rules:
///  - An empty or blank string is an empty list, not an error.
///  - Unparseable data (not JSON, or not an array) loads as an empty list, but `save()` and
///    `remove()` then fail and write nothing, so the user's blob is never replaced by a list
///    that merely lost it.
///  - `save()` is an upsert: a stack missing from the list keeps its entry (orphan), and keys
///    this version does not know stay on the entries it rewrites.
///  - Repeated stack ids keep the first entry; apps are deduplicated by `core::Stack`.
class JsonStackStore final : public core::StackStore {
public:
    using Reader = std::function<QString()>;
    using Writer = std::function<bool(const QString &)>;

    JsonStackStore(Reader read, Writer write);

    [[nodiscard]] std::vector<core::Stack> load() override;
    [[nodiscard]] bool save(const std::vector<core::Stack> &stacks) override;
    [[nodiscard]] bool remove(const std::string &id) override;

private:
    Reader m_read;
    Writer m_write;
};

} // namespace fluctus::storage
