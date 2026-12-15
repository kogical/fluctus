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

StackAnchors::StackAnchors(QString dir)
    : m_dir(QDir::cleanPath(std::move(dir))) {}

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

StackAnchors::Result StackAnchors::classify(const QUrl &launcherUrl) const {
    if (!launcherUrl.isLocalFile()) {
        return {};
    }
    const QString path = QDir::cleanPath(launcherUrl.toLocalFile());
    const QFileInfo info(path);
    if (info.absolutePath() != m_dir) {
        return {};
    }
    const QString name = info.fileName();
    if (!name.startsWith(kPrefix) || !name.endsWith(kSuffix)) {
        return {};
    }
    const QString id = name.mid(kPrefix.size(), name.size() - kPrefix.size() - kSuffix.size());
    if (!isValidStackId(id)) {
        return {};
    }
    if (!info.exists()) {
        return {Lookup::Missing, id};
    }
    const KConfig file(path, KConfig::SimpleConfig);
    if (file.group(QStringLiteral("Desktop Entry")).readEntry(kIdKey, QString()) != id) {
        return {};
    }
    return {Lookup::Present, id};
}

QString StackAnchors::stackIdForUrl(const QUrl &launcherUrl) const {
    return classify(launcherUrl).stackId;
}

} // namespace fluctus::storage
