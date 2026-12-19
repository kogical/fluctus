// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/JsonStackStore.hpp"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <string>
#include <utility>

namespace fluctus::storage {

namespace {
const QString kId = QStringLiteral("id");
const QString kName = QStringLiteral("name");
const QString kIcon = QStringLiteral("icon");
const QString kApps = QStringLiteral("apps");
const QString kOptions = QStringLiteral("options");

core::StackOptions readOptions(const QJsonObject &object) {
    core::StackOptions options;
    for (const auto &[key, field] : core::kStackOptionFields) {
        const QJsonValue value = object.value(QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())));
        if (value.isDouble()) {
            options.*field = std::max(-1, value.toInt(-1));
        }
    }
    return options;
}

QJsonObject writeOptions(const core::StackOptions &options) {
    QJsonObject object;
    for (const auto &[key, field] : core::kStackOptionFields) {
        if (options.*field >= 0) {
            object.insert(QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size())), options.*field);
        }
    }
    return object;
}

/// Parses the stored string. Blank is an empty array; anything that is not a JSON array is
/// malformed (false).
bool parseBlob(const QString &blob, QJsonArray &out) {
    out = {};
    if (blob.trimmed().isEmpty()) {
        return true;
    }
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(blob.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isArray()) {
        return false;
    }
    out = doc.array();
    return true;
}

QString idOf(const QJsonValue &value) {
    return value.isObject() ? value.toObject().value(kId).toString().trimmed() : QString();
}

QString serialize(const QJsonArray &array) {
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

/// The stored array split into the entries we understand (first per id, in file order) and
/// everything else, which is carried along untouched.
struct Entries {
    QStringList order;
    QHash<QString, QJsonObject> byId;
    QJsonArray others;
};

Entries splitEntries(const QJsonArray &array) {
    Entries entries;
    for (const auto &value : array) {
        const QString id = idOf(value);
        if (id.isEmpty()) {
            entries.others.append(value); // not an entry we own: keep it as it is
        } else if (!entries.byId.contains(id)) {
            entries.byId.insert(id, value.toObject());
            entries.order.append(id);
        } // a repeated id is dropped: load() ignores it too
    }
    return entries;
}

QJsonObject toObject(QJsonObject base, const core::Stack &stack) {
    QJsonArray apps;
    for (const std::string &app : stack.apps()) {
        apps.append(QString::fromStdString(app));
    }
    base[kId] = QString::fromStdString(stack.id());
    base[kName] = QString::fromStdString(stack.name());
    base[kIcon] = QString::fromStdString(stack.iconName());
    base[kApps] = apps;
    const QJsonObject options = writeOptions(stack.options());
    if (options.isEmpty()) {
        base.remove(kOptions);
    } else {
        base[kOptions] = options;
    }
    return base;
}
} // namespace

JsonStackStore::JsonStackStore(Reader read, Writer write)
    : m_read(std::move(read))
    , m_write(std::move(write)) {}

std::vector<core::Stack> JsonStackStore::load() {
    QJsonArray array;
    if (!m_read || !parseBlob(m_read(), array)) {
        return {};
    }

    std::vector<core::Stack> stacks;
    QSet<QString> seen;
    for (const auto &value : std::as_const(array)) {
        const QString id = idOf(value);
        if (id.isEmpty() || seen.contains(id)) {
            continue;
        }
        const QJsonObject object = value.toObject();
        core::Stack stack(id.toStdString(),
                          object.value(kName).toString().toStdString(),
                          object.value(kIcon).toString().toStdString());
        for (const auto &app : object.value(kApps).toArray()) {
            if (app.isString()) {
                static_cast<void>(stack.add(app.toString().toStdString())); // empty and duplicate ids are dropped
            }
        }
        stack.setOptions(readOptions(object.value(kOptions).toObject()));
        seen.insert(id);
        stacks.push_back(std::move(stack));
    }
    return stacks;
}

bool JsonStackStore::save(const std::vector<core::Stack> &stacks) {
    if (!m_read || !m_write) {
        return false;
    }
    const QString current = m_read();
    QJsonArray existing;
    if (!parseBlob(current, existing)) {
        return false; // keep the unreadable blob for the user to repair
    }
    const Entries entries = splitEntries(existing);

    QJsonArray out;
    QSet<QString> written;
    for (const core::Stack &stack : stacks) {
        const QString id = QString::fromStdString(stack.id()).trimmed();
        if (id.isEmpty() || written.contains(id)) {
            continue;
        }
        out.append(toObject(entries.byId.value(id), stack));
        written.insert(id);
    }
    // Orphans: entries the list no longer holds keep their data, after the ordered ones.
    for (const QString &id : entries.order) {
        if (!written.contains(id)) {
            out.append(entries.byId.value(id));
        }
    }
    for (const auto &other : entries.others) {
        out.append(other);
    }

    const QString text = serialize(out);
    if (text == current) {
        return true; // nothing changed: leave the config alone
    }
    return m_write(text);
}

bool JsonStackStore::remove(const std::string &id) {
    if (!m_read || !m_write) {
        return false;
    }
    const QString current = m_read();
    QJsonArray existing;
    if (!parseBlob(current, existing)) {
        return false;
    }
    const QString target = QString::fromStdString(id).trimmed();
    QJsonArray out;
    bool removed = false;
    for (const auto &value : std::as_const(existing)) {
        if (!target.isEmpty() && idOf(value) == target) {
            removed = true;
        } else {
            out.append(value);
        }
    }
    return removed ? m_write(serialize(out)) : true;
}

} // namespace fluctus::storage
