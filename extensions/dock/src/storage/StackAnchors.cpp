// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "storage/StackAnchors.hpp"

#include <KConfig>
#include <KConfigGroup>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace fluctus::storage {

namespace {
const QString kPrefix = QStringLiteral("fluctus-stack-");
const QString kSuffix = QStringLiteral(".desktop");
const QString kIdKey = QStringLiteral("X-Fluctus-Stack-Id");

const QRegularExpression &uuidPattern() {
    static const QRegularExpression re(QStringLiteral(
        "^[0-9a-f]{8}-[0-9a-f]{4}-[1-8][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$"));
    return re;
}

/// Desktop Entry value escaping: backslash, and no raw newlines or tabs.
QString escapeValue(const std::string &raw) {
    QString s = QString::fromStdString(raw);
    s.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    s.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    s.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    s.replace(QLatin1Char('\t'), QStringLiteral("\\t"));
    return s;
}
} // namespace

QString StackAnchors::defaultDir() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/fluctus-dock/stacks");
}

StackAnchors::StackAnchors()
    : m_dir(QDir::cleanPath(defaultDir())) {}

StackAnchors::StackAnchors(const QString &dir)
    : m_dir(QDir::cleanPath(dir)) {}

bool StackAnchors::isValidStackId(const QString &id) {
    return uuidPattern().match(id).hasMatch();
}

QString StackAnchors::anchorPath(const QString &stackId) const {
    return m_dir + QLatin1Char('/') + kPrefix + stackId + kSuffix;
}

bool StackAnchors::anchorExists(const QString &stackId) const {
    return QFileInfo::exists(anchorPath(stackId));
}

QByteArray StackAnchors::anchorContent(const core::Stack &stack) {
    const QString icon = stack.iconName().empty() ? QStringLiteral("folder")
                                                  : escapeValue(stack.iconName());
    QString text;
    text += QStringLiteral("[Desktop Entry]\n");
    text += QStringLiteral("Type=Application\n");
    text += QStringLiteral("Name=") + escapeValue(stack.name()) + QLatin1Char('\n');
    text += QStringLiteral("Icon=") + icon + QLatin1Char('\n');
    text += QStringLiteral("Exec=true\n");
    text += QStringLiteral("NoDisplay=true\n");
    text += kIdKey + QLatin1Char('=') + QString::fromStdString(stack.id()) + QLatin1Char('\n');
    return text.toUtf8();
}

bool StackAnchors::writeAnchor(const core::Stack &stack) const {
    const QString id = QString::fromStdString(stack.id());
    if (!isValidStackId(id)) {
        return false;
    }
    const QByteArray content = anchorContent(stack);
    const QString path = anchorPath(id);

    QFile existing(path);
    if (existing.open(QIODevice::ReadOnly) && existing.readAll() == content) {
        return true; // up to date: leave the file (and TasksModel) alone
    }
    existing.close();

    if (!QDir().mkpath(m_dir)) {
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    out.write(content);
    return out.commit();
}

int StackAnchors::healAll(const std::vector<core::Stack> &stacks) const {
    int written = 0;
    for (const core::Stack &stack : stacks) {
        const QString id = QString::fromStdString(stack.id());
        if (isValidStackId(id) && !anchorExists(id) && writeAnchor(stack)) {
            ++written;
        }
    }
    return written;
}

namespace {
/// The stack id carried by an anchor file name, or "" when the name is not
/// `fluctus-stack-<uuid>.desktop`.
QString idFromFileName(const QString &name) {
    if (!name.startsWith(kPrefix) || !name.endsWith(kSuffix)) {
        return {};
    }
    const QString id = name.mid(kPrefix.size(), name.size() - kPrefix.size() - kSuffix.size());
    return StackAnchors::isValidStackId(id) ? id : QString();
}

bool headerIdMatches(const QString &path, const QString &id) {
    const KConfig file(path, KConfig::SimpleConfig);
    return file.group(QStringLiteral("Desktop Entry")).readEntry(kIdKey, QString()) == id;
}
} // namespace

StackAnchors::Result StackAnchors::classify(const QUrl &launcherUrl) const {
    if (!launcherUrl.isLocalFile()) {
        return {};
    }
    const QString path = QDir::cleanPath(launcherUrl.toLocalFile());
    const QString id = idFromFileName(QFileInfo(path).fileName());
    if (id.isEmpty()) {
        return {};
    }
    if (!QFileInfo::exists(path)) {
        return {.lookup = Lookup::Missing, .stackId = id};
    }
    if (!headerIdMatches(path, id)) {
        return {};
    }
    return {.lookup = Lookup::Present, .stackId = id};
}

qsizetype StackAnchors::activityPrefixLength(const QString &entry) {
    if (!entry.startsWith(QLatin1Char('['))) {
        return 0;
    }
    const qsizetype newline = entry.indexOf(QLatin1Char('\n'));
    return newline > 0 ? newline + 1 : 0;
}

QString StackAnchors::rewriteLauncher(const QString &entry) const {
    const qsizetype split = activityPrefixLength(entry);
    const QString prefix = entry.left(split);
    const QString target = entry.mid(split);

    QUrl url;
    QString path;
    const bool isUrl = target.startsWith(QLatin1String("file:"), Qt::CaseInsensitive);
    if (isUrl) {
        url = QUrl(target, QUrl::TolerantMode);
        if (!url.isValid() || !url.isLocalFile()) {
            return entry;
        }
        path = url.toLocalFile();
    } else if (target.startsWith(QLatin1Char('/'))) {
        path = target;
    } else {
        return entry; // applications:, preferred://, https:, ...
    }

    path = QDir::cleanPath(path);
    const QString id = idFromFileName(QFileInfo(path).fileName());
    if (id.isEmpty()) {
        return entry;
    }
    const QString local = anchorPath(id);
    if (path == local) {
        return entry; // already here: keep the stored spelling
    }
    if (!QFileInfo::exists(local)) {
        // Nothing to point at: this machine has no such anchor (a stack this dock does not own
        // is never healed). Leave the pin as stored rather than aim it at a file that is not there.
        return entry;
    }
    if (QFileInfo::exists(path) && !headerIdMatches(path, id)) {
        return entry; // somebody else's file that merely has our name
    }

    if (!isUrl) {
        return prefix + local;
    }
    QUrl fixed = QUrl::fromLocalFile(local);
    if (url.hasQuery()) {
        fixed.setQuery(url.query(QUrl::FullyEncoded), QUrl::TolerantMode);
    }
    return prefix + fixed.toString(QUrl::FullyEncoded);
}

QStringList StackAnchors::rewriteLaunchers(const QStringList &entries) const {
    QStringList rewritten;
    rewritten.reserve(entries.size());
    QSet<QString> untouched;
    for (const QString &entry : entries) {
        rewritten.append(rewriteLauncher(entry));
        if (rewritten.last() == entry) {
            untouched.insert(entry);
        }
    }

    QStringList out;
    out.reserve(entries.size());
    QSet<QString> emitted;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const QString &next = rewritten.at(i);
        if (next != entries.at(i)) {
            // A rewritten pin must not duplicate one that is already in the list.
            if (untouched.contains(next) || emitted.contains(next)) {
                continue;
            }
            emitted.insert(next);
        }
        out.append(next);
    }
    return out;
}

QString StackAnchors::stackIdForUrl(const QUrl &launcherUrl) const {
    return classify(launcherUrl).stackId;
}

} // namespace fluctus::storage
