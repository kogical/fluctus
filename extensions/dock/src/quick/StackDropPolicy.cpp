// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackDropPolicy.hpp"

#include "core/Stack.hpp"

#include <QDir>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <string>
#include <utility>

namespace fluctus::quick {

namespace {

// A plain desktop ID: letters, digits and . _ + - , ending in .desktop.
const QRegularExpression &idPattern() {
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9._+-]+\\.desktop$"));
    return pattern;
}

// "//" or a "." / ".." segment: a detour that could lead somewhere else.
bool hasPathDetour(const QString &path) {
    static const QRegularExpression detour(QStringLiteral("//|/\\.\\.?(/|$)"));
    return path.contains(detour);
}

QString withTrailingSlash(QString dir) {
    if (!dir.endsWith(QLatin1Char('/'))) {
        dir += QLatin1Char('/');
    }
    return dir;
}

QString normalized(const QString &id) {
    return QString::fromStdString(fluctus::core::normalizeStorageId(id.toStdString()));
}

} // namespace

StackDropPolicy::StackDropPolicy(AppExists exists, QStringList appDirs, QStringList systemFolders)
    : m_exists(std::move(exists))
    , m_appDirs(std::move(appDirs))
    , m_systemFolders(std::move(systemFolders)) {
    for (QString &dir : m_appDirs) {
        dir = withTrailingSlash(std::move(dir));
    }
    for (QString &dir : m_systemFolders) {
        dir = withTrailingSlash(std::move(dir));
    }
}

StackDropPolicy StackDropPolicy::forThisSystem(AppExists exists) {
    QStringList appDirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    appDirs << QStringLiteral("/var/lib/flatpak/exports/share/applications")
            << QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications");
    return StackDropPolicy(
        std::move(exists),
        appDirs,
        {QStringLiteral("/usr/share/applications/"),
         QStringLiteral("/usr/local/share/applications/"),
         QStringLiteral("/var/lib/flatpak/")}
    );
}

QStringList StackDropPolicy::linksOf(const StackDropOffer &offer) {
    QStringList links;
    if (!offer.urls.isEmpty()) {
        for (const QUrl &url : offer.urls) {
            links.append(url.toString(QUrl::FullyEncoded));
        }
        return links;
    }
    if (!offer.formats.contains(QLatin1StringView(kTaskUrlFormat))) {
        return links;
    }
    for (const QString &line : offer.taskUrls) {
        // A pin's link may end in "?..." settings, which are not part of the file.
        QString link = line.trimmed();
        if (const qsizetype query = link.indexOf(QLatin1Char('?')); query >= 0) {
            link.truncate(query);
        }
        if (!link.isEmpty()) {
            links.append(link);
        }
    }
    return links;
}

std::optional<QString> StackDropPolicy::resolve(const QString &link, QString *reason) const {
    const auto refuse = [&](const char *why) -> std::optional<QString> {
        if (reason) {
            *reason = QString::fromLatin1(why);
        }
        return std::nullopt;
    };

    QString text = link.trimmed();
    bool fromPath = false;
    if (text.startsWith(QLatin1StringView("file://"))) {
        const QUrl url(text);
        if (!url.isLocalFile()) {
            return refuse("the file URL is not a local file");
        }
        text = url.toLocalFile();
        fromPath = true;
    } else if (text.startsWith(QLatin1StringView("applications:"))) {
        text = text.mid(QLatin1StringView("applications:").size());
    } else if (text.startsWith(QLatin1Char('/'))) {
        fromPath = true; // a bare absolute path
    } else {
        static const QRegularExpression scheme(
            QStringLiteral("^[a-z][a-z0-9+.-]*:"), QRegularExpression::CaseInsensitiveOption
        );
        if (text.contains(scheme)) {
            return refuse("not a file or applications: URL");
        }
    }
    if (!text.endsWith(QLatin1StringView(".desktop"))) {
        return refuse("not a .desktop file");
    }

    QString id = text;
    if (fromPath) {
        if (hasPathDetour(text)) {
            return refuse("the path has detours (//, . or ..)");
        }
        const auto dir = std::ranges::find_if(m_appDirs, [&](const QString &d) { return text.startsWith(d); });
        if (dir == m_appDirs.end()) {
            return refuse("the file is outside the application folders");
        }
        // The storage id of a file in a subfolder is the folder names joined with "-".
        id = text.mid(dir->size());
        id.replace(QLatin1Char('/'), QLatin1Char('-'));
    }
    if (!idPattern().match(id).hasMatch()) {
        return refuse("neither a full path nor a desktop ID");
    }
    if (!m_exists || !m_exists(id)) {
        return refuse("KDE finds no application there");
    }
    return id;
}

bool StackDropPolicy::inSystemFolder(const QUrl &url) const {
    if (url.scheme() != QLatin1StringView("file") || !url.host().isEmpty()) {
        return false;
    }
    const QString path = url.path(QUrl::FullyDecoded);
    if (!path.startsWith(QLatin1Char('/')) || hasPathDetour(path)) {
        return false;
    }
    return std::ranges::any_of(m_systemFolders, [&](const QString &folder) { return path.startsWith(folder); });
}

QStringList StackDropPolicy::judge(const QStringList &links, const QStringList &existingIds, QStringList &added) const {
    QStringList refused;
    QStringList seen;
    for (const QString &id : existingIds) {
        seen.append(normalized(id));
    }
    for (const QString &link : links) {
        QString why;
        const std::optional<QString> id = resolve(link, &why);
        if (!id) {
            refused.append(link + QStringLiteral(": ") + why);
            continue;
        }
        const QString key = normalized(*id);
        if (seen.contains(key)) {
            refused.append(link + QStringLiteral(": ") + *id + QStringLiteral(" is already in the stack"));
            continue;
        }
        seen.append(key);
        added.append(*id);
    }
    return refused;
}

QString StackDropPolicy::moveRefusal(const StackDropOffer &offer, bool verdictAcceptsAll) const {
    if (!(offer.supported & Qt::MoveAction) || offer.urls.isEmpty()) {
        return QStringLiteral("it is not a move of URLs");
    }
    // All that a move-only drag may carry: the URL list, as the launcher's drag helper sends,
    // plus an unnamed empty format that Qt may add.
    QStringList extra;
    for (const QString &format : offer.formats) {
        if (!format.isEmpty() && format != QLatin1StringView("text/uri-list")) {
            extra.append(format);
        }
    }
    if (!extra.isEmpty()) {
        return QStringLiteral("it carries more than the launcher sends: ") + extra.join(QStringLiteral(", "));
    }
    QStringList unsafe;
    for (const QUrl &url : offer.urls) {
        if (!inSystemFolder(url)) {
            unsafe.append(url.toString());
        }
    }
    if (!unsafe.isEmpty()) {
        return unsafe.join(QStringLiteral(", ")) + QStringLiteral(" is not in a system app folder");
    }
    return verdictAcceptsAll ? QString() : QStringLiteral("not every item is an app to add");
}

StackDropDecision StackDropPolicy::decide(const StackDropOffer &offer, const QStringList &existingIds) const {
    StackDropDecision decision;
    const QStringList links = linksOf(offer);
    if (links.isEmpty()) {
        decision.refused.append(QStringLiteral("the drag carries no app link"));
        return decision;
    }

    QStringList added;
    decision.refused = judge(links, existingIds, added);

    // Copy or link where offered, so that a file manager never removes the dragged file.
    // Otherwise only the system-folder move case; anything else is refused, because Qt would
    // turn an action the source lacks into the one it proposed, which may be a move.
    if (offer.supported & Qt::CopyAction) {
        decision.action = Qt::CopyAction;
    } else if (offer.supported & Qt::LinkAction) {
        decision.action = Qt::LinkAction;
    } else {
        const bool acceptsAll = !added.isEmpty() && decision.refused.isEmpty();
        const QString why = moveRefusal(offer, acceptsAll);
        if (why.isEmpty()) {
            decision.action = Qt::MoveAction;
        } else {
            const QString blocked = QStringLiteral("the source only offers to move, which could delete a file (")
                + why + QLatin1Char(')');
            for (const QString &id : std::as_const(added)) {
                decision.refused.append(id + QStringLiteral(": ") + blocked);
            }
            return decision; // Ignore, nothing added
        }
    }
    decision.added = added;
    if (decision.added.isEmpty()) {
        decision.action = Qt::IgnoreAction; // nothing to add: refuse (shake), whatever was offered
    }
    return decision;
}

} // namespace fluctus::quick
