// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "FluctusMpris/MprisMatching.hpp"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace fluctus::mpris {

namespace {

[[nodiscard]] qint64 toMicroseconds(const QVariant &value) {
    bool ok = false;
    // Some players send a double, an int32 or an unsigned 64-bit length instead of the spec's int64.
    if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Float) {
        const double length = value.toDouble(&ok);
        return ok && length > 0.0 ? static_cast<qint64>(length) : 0;
    }
    const qint64 length = value.toLongLong(&ok);
    return ok && length > 0 ? length : 0;
}

/// `mpris:trackid` is an object path ("o"); some players send a plain string instead.
[[nodiscard]] QString pathString(const QVariant &value) {
    if (value.userType() == qMetaTypeId<QDBusObjectPath>()) {
        return value.value<QDBusObjectPath>().path();
    }
    return value.toString();
}

[[nodiscard]] QString joinedStrings(const QVariant &value) {
    if (value.typeId() == QMetaType::QString) {
        return value.toString();
    }
    QStringList parts = value.toStringList();
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

[[nodiscard]] QStringView lastComponent(QStringView entry) {
    const qsizetype dot = entry.lastIndexOf(u'.');
    return dot < 0 ? entry : entry.mid(dot + 1);
}

} // namespace

TrackMetadata TrackMetadata::fromMap(const QVariantMap &map) {
    TrackMetadata metadata;
    metadata.trackId = pathString(map.value(QStringLiteral("mpris:trackid")));
    metadata.title = map.value(QStringLiteral("xesam:title")).toString();
    metadata.artist = joinedStrings(map.value(QStringLiteral("xesam:artist")));
    metadata.album = map.value(QStringLiteral("xesam:album")).toString();
    metadata.artUrl = QUrl(map.value(QStringLiteral("mpris:artUrl")).toString());
    metadata.url = QUrl(map.value(QStringLiteral("xesam:url")).toString());
    metadata.lengthUs = toMicroseconds(map.value(QStringLiteral("mpris:length")));
    if (metadata.title.isEmpty() && metadata.url.isValid()) {
        metadata.title = QUrl::fromPercentEncoding(metadata.url.fileName().toUtf8());
    }
    return metadata;
}

QVariant unwrapDBusValue(const QVariant &value) {
    if (value.userType() == qMetaTypeId<QDBusVariant>()) {
        return unwrapDBusValue(value.value<QDBusVariant>().variant());
    }
    if (value.userType() != qMetaTypeId<QDBusArgument>()) {
        return value;
    }
    const auto argument = value.value<QDBusArgument>();
    switch (argument.currentType()) {
    case QDBusArgument::MapType: {
        QVariantMap map;
        argument >> map;
        for (auto it = map.begin(); it != map.end(); ++it) {
            it.value() = unwrapDBusValue(it.value());
        }
        return map;
    }
    case QDBusArgument::ArrayType: {
        QVariantList list;
        argument >> list;
        for (QVariant &item : list) {
            item = unwrapDBusValue(item);
        }
        return list;
    }
    default:
        return argument.asVariant();
    }
}

QString desktopEntryFromLauncherUrl(const QUrl &launcherUrl) {
    if (launcherUrl.isEmpty()) {
        return {};
    }
    // "applications:foo.desktop" keeps the id in the path; file URLs end in the file name.
    QString name = QFileInfo(launcherUrl.path()).fileName();
    if (name.endsWith(QLatin1String(".desktop"))) {
        name.chop(8);
    }
    return name;
}

QString playerNameFromBusName(QStringView busName) {
    if (!busName.startsWith(busNamePrefix)) {
        return {};
    }
    QStringView name = busName.mid(busNamePrefix.size());
    // Instances register "<name>.instance<pid>" (VLC, Chromium) or "<name>.instance_<n>_<m>" (Firefox).
    const qsizetype instance = name.indexOf(u".instance");
    if (instance >= 0) {
        name = name.left(instance);
    }
    return name.toString();
}

bool desktopEntriesMatch(QStringView playerEntry, QStringView launcherEntry) {
    if (playerEntry.isEmpty() || launcherEntry.isEmpty()) {
        return false;
    }
    if (playerEntry.compare(launcherEntry, Qt::CaseInsensitive) == 0) {
        return true;
    }
    // Only a bare name matches the other side's last component: "firefox" matches
    // "org.mozilla.firefox", but "org.kde.kdeconnect.app" must not match "com.example.app".
    if (!playerEntry.contains(u'.')) {
        return playerEntry.compare(lastComponent(launcherEntry), Qt::CaseInsensitive) == 0;
    }
    if (!launcherEntry.contains(u'.')) {
        return launcherEntry.compare(lastComponent(playerEntry), Qt::CaseInsensitive) == 0;
    }
    return false;
}

uint parentPidFromProc(uint pid) {
    if (pid == 0) {
        return 0;
    }
    QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly)) {
        return 0;
    }
    // "<pid> (<comm>) <state> <ppid> ...": comm may contain spaces and parentheses, so read after
    // the last ')'.
    const QByteArray line = stat.readLine();
    const qsizetype close = line.lastIndexOf(')');
    if (close < 0) {
        return 0;
    }
    const QList<QByteArray> fields = line.mid(close + 2).split(' ');
    if (fields.size() < 2) {
        return 0;
    }
    bool ok = false;
    const uint parent = fields.at(1).toUInt(&ok);
    return ok ? parent : 0;
}

bool isDescendantOf(uint pid, uint ancestor, const ParentPidLookup &parentOf, int maxDepth) {
    if (pid == 0 || ancestor == 0 || pid == ancestor || !parentOf) {
        return false;
    }
    uint current = pid;
    for (int depth = 0; depth < maxDepth; ++depth) {
        const uint parent = parentOf(current);
        if (parent == ancestor) {
            return true;
        }
        if (parent <= 1 || parent == current) {
            return false;
        }
        current = parent;
    }
    return false;
}

} // namespace fluctus::mpris
