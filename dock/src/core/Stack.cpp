// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/Stack.hpp"

#include <algorithm>
#include <utility>

namespace fluctus::core {

namespace {

constexpr std::string_view kApplicationsScheme = "applications:";
constexpr std::string_view kDesktopSuffix = ".desktop";

[[nodiscard]] constexpr bool isSpace(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

[[nodiscard]] std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && isSpace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && isSpace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

[[nodiscard]] constexpr char asciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

} // namespace

std::string normalizeStorageId(std::string_view id) {
    id = trim(id);
    std::string out;
    out.reserve(id.size());
    for (const char c : id) {
        out.push_back(asciiLower(c));
    }
    if (out.starts_with(kApplicationsScheme)) {
        out.erase(0, kApplicationsScheme.size());
    }
    if (out.ends_with(kDesktopSuffix)) {
        out.resize(out.size() - kDesktopSuffix.size());
    }
    return out;
}

Stack::Stack(std::string id, std::string name, std::string iconName)
    : m_id(std::move(id))
    , m_name(std::move(name))
    , m_iconName(std::move(iconName)) {}

int Stack::indexOf(std::string_view storageId) const {
    const std::string key = normalizeStorageId(storageId);
    if (key.empty()) {
        return -1;
    }
    for (std::size_t i = 0; i < m_apps.size(); ++i) {
        if (normalizeStorageId(m_apps[i]) == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Stack::add(std::string_view storageId, int position) {
    const std::string_view trimmed = trim(storageId);
    if (normalizeStorageId(trimmed).empty() || contains(trimmed)) {
        return false;
    }
    const auto count = static_cast<int>(m_apps.size());
    const int at = (position < 0 || position > count) ? count : position;
    m_apps.insert(m_apps.begin() + at, std::string(trimmed));
    return true;
}

bool Stack::remove(std::string_view storageId) {
    const int index = indexOf(storageId);
    if (index < 0) {
        return false;
    }
    m_apps.erase(m_apps.begin() + index);
    return true;
}

bool Stack::move(int from, int to) {
    const auto count = static_cast<int>(m_apps.size());
    if (from < 0 || from >= count || to < 0 || to >= count) {
        return false;
    }
    if (from == to) {
        return true;
    }
    if (from < to) {
        std::rotate(m_apps.begin() + from, m_apps.begin() + from + 1, m_apps.begin() + to + 1);
    } else {
        std::rotate(m_apps.begin() + to, m_apps.begin() + from, m_apps.begin() + from + 1);
    }
    return true;
}

std::vector<std::string> Stack::serialize() const {
    std::vector<std::string> record;
    record.reserve(3 + m_apps.size());
    record.push_back(m_id);
    record.push_back(m_name);
    record.push_back(m_iconName);
    record.insert(record.end(), m_apps.begin(), m_apps.end());
    return record;
}

bool Stack::deserialize(const std::vector<std::string> &record, Stack &out) {
    if (record.empty() || trim(record[0]).empty()) {
        return false;
    }
    Stack stack(std::string(trim(record[0])),
                record.size() > 1 ? record[1] : std::string{},
                record.size() > 2 ? record[2] : std::string{});
    for (std::size_t i = 3; i < record.size(); ++i) {
        stack.add(record[i]);
    }
    out = std::move(stack);
    return true;
}

} // namespace fluctus::core
