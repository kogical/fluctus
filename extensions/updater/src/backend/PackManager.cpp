// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/PackManager.hpp"

#include "core/MascotPack.hpp"

#include <KZip>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <array>

static void initUpdaterPacksResource() {
    Q_INIT_RESOURCE(packs);
}

namespace fluctus::updater::backend {

namespace {

constexpr std::array<const char *, 4> kBuiltInPackIds = {
    "cat",
    "edek",
    "robot",
    "minimal",
};

[[nodiscard]] bool extractZipSafely(const QString &zipPath, const QString &destRoot, QString &errorOut) {
    KZip zip(zipPath);
    if (!zip.open(QIODevice::ReadOnly)) {
        errorOut = QStringLiteral("Could not open archive: ") + zipPath;
        return false;
    }

    const KArchiveDirectory *rootDir = zip.directory();
    if (rootDir == nullptr) {
        errorOut = QStringLiteral("Archive is empty.");
        return false;
    }

    auto extractDir = [&](auto &&self, const KArchiveDirectory *dir, const QString &relPrefix) -> bool {
        const QStringList entries = dir->entries();
        for (const QString &entryName : entries) {
            const QString relPath = relPrefix.isEmpty() ? entryName : (relPrefix + QLatin1Char('/') + entryName);
            if (!core::isSafeRelativePackPath(relPath.toStdString())) {
                errorOut = QStringLiteral("Archive contains unsafe path: ") + relPath;
                return false;
            }
            const KArchiveEntry *entry = dir->entry(entryName);
            if (entry == nullptr) {
                continue;
            }
            const QString targetPath = QDir(destRoot).filePath(relPath);
            if (entry->isDirectory()) {
                if (!QDir().mkpath(targetPath)) {
                    errorOut = QStringLiteral("Failed to create directory: ") + targetPath;
                    return false;
                }
                const auto *subDir = dynamic_cast<const KArchiveDirectory *>(entry);
                if (subDir == nullptr || !self(self, subDir, relPath)) {
                    return false;
                }
            } else if (entry->isFile()) {
                const auto *fileEntry = dynamic_cast<const KArchiveFile *>(entry);
                if (fileEntry == nullptr) {
                    return false;
                }
                if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())) {
                    errorOut = QStringLiteral("Failed to create parent directory for: ") + relPath;
                    return false;
                }
                QFile outFile(targetPath);
                if (!outFile.open(QIODevice::WriteOnly)) {
                    errorOut = QStringLiteral("Failed to write file: ") + relPath;
                    return false;
                }
                outFile.write(fileEntry->data());
            }
        }
        return true;
    };

    return extractDir(extractDir, rootDir, QString());
}

/// Locates the directory containing `pack.json` at the root or one level deep (common for zipped folders).
[[nodiscard]] QString locatePackRoot(const QString &dirPath) {
    const QDir dir(dirPath);
    if (dir.exists(QStringLiteral("pack.json"))) {
        return dir.absolutePath();
    }
    const QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    if (subdirs.size() == 1) {
        const QDir child(dir.filePath(subdirs.first()));
        if (child.exists(QStringLiteral("pack.json"))) {
            return child.absolutePath();
        }
    }
    return {};
}

[[nodiscard]] QString spriteValueToRelPath(const QJsonValue &val) {
    if (val.isString()) {
        return val.toString().trimmed();
    }
    if (val.isObject()) {
        const QJsonObject obj = val.toObject();
        for (const auto *key : {"file", "path", "src"}) {
            const QString candidate = obj.value(QLatin1String(key)).toString().trimmed();
            if (!candidate.isEmpty()) {
                return candidate;
            }
        }
    }
    return {};
}

[[nodiscard]] QString localPathForSpriteUrl(const QUrl &url) {
    if (url.isLocalFile()) {
        return url.toLocalFile();
    }
    const QString str = url.toString();
    if (str.startsWith(QStringLiteral("qrc:/"))) {
        return QStringLiteral(":/") + str.mid(5);
    }
    return {};
}

[[nodiscard]] QString checkSpriteFormatWarning(const QString &stateKey, const QString &relPath, const QString &fullPath) {
    QImageReader reader(fullPath);
    reader.setDecideFormatFromContent(true);
    if (reader.canRead()) {
        return {};
    }

    const QString ext = QFileInfo(relPath).suffix().toLower();
    QSet<QByteArray> supported;
    for (const QByteArray &fmt : QImageReader::supportedImageFormats()) {
        supported.insert(fmt.toLower());
    }

    if (ext.isEmpty()) {
        return QStringLiteral("%1 (%2): unrecognized image format (won't show)").arg(stateKey, relPath);
    }
    if (!supported.contains(ext.toUtf8())) {
        return QStringLiteral("%1 (%2): format \".%3\" is not supported on this system (won't show)")
            .arg(stateKey, relPath, ext);
    }
    const QString detail = reader.errorString().trimmed();
    if (!detail.isEmpty()) {
        return QStringLiteral("%1 (%2): cannot decode .%3 image (%4 — won't show)")
            .arg(stateKey, relPath, ext, detail);
    }
    return QStringLiteral("%1 (%2): cannot decode .%3 image (won't show)").arg(stateKey, relPath, ext);
}

} // namespace

QString PackManager::defaultUserPacksDir() {
    const QByteArray envDir = qgetenv("FLUCTUS_UPDATER_PACKS_DIR");
    if (!envDir.isEmpty()) {
        return QString::fromUtf8(envDir);
    }
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir(base).filePath(QStringLiteral("fluctus-updater/packs"));
}

PackManager::PackManager(QObject *parent)
    : PackManager(defaultUserPacksDir(), parent) {}

PackManager::PackManager(QString userPacksDir, QObject *parent)
    : QObject(parent)
    , m_userPacksDir(std::move(userPacksDir)) {
    initUpdaterPacksResource();
    reload();
}

void PackManager::reload() {
    m_packs.clear();

    for (const char *builtInId : kBuiltInPackIds) {
        const QString resDir = QStringLiteral(":/fluctus/updater/packs/") + QString::fromLatin1(builtInId);
        if (auto pack = loadPackFromDir(resDir, true)) {
            m_packs.push_back(std::move(*pack));
        }
    }

    const QDir userDir(m_userPacksDir);
    if (userDir.exists()) {
        const QStringList entries = userDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &entry : entries) {
            if (auto pack = loadPackFromDir(userDir.filePath(entry), false)) {
                // User pack with the same ID overrides any earlier user duplicate, never built-in IDs.
                const bool collidesBuiltIn = std::ranges::any_of(m_packs, [&pack](const core::MascotPack &existing) {
                    return existing.isBuiltIn && existing.id == pack->id;
                });
                if (!collidesBuiltIn) {
                    m_packs.push_back(std::move(*pack));
                }
            }
        }
    }

    Q_EMIT packsChanged();
}

std::optional<core::MascotPack> PackManager::findPack(const QString &id) const {
    const std::string target = id.toStdString();
    for (const auto &pack : m_packs) {
        if (pack.id == target) {
            return pack;
        }
    }
    if (!m_packs.empty()) {
        return m_packs.front();
    }
    return std::nullopt;
}

QVariantList PackManager::packsVariantList() const {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(m_packs.size()));
    for (const auto &pack : m_packs) {
        QVariantMap item;
        item.insert(QStringLiteral("id"), QString::fromStdString(pack.id));
        item.insert(QStringLiteral("name"), QString::fromStdString(pack.name));
        item.insert(QStringLiteral("author"), QString::fromStdString(pack.author));
        item.insert(QStringLiteral("version"), QString::fromStdString(pack.version));
        item.insert(QStringLiteral("description"), QString::fromStdString(pack.description));
        item.insert(QStringLiteral("pixelArt"), pack.pixelArt);
        item.insert(QStringLiteral("isBuiltIn"), pack.isBuiltIn);
        item.insert(QStringLiteral("spriteCount"), static_cast<int>(pack.sprites.size()));
        const QUrl previewUrl = spriteUrlForMood(pack, core::Mood::Happy);
        const QUrl sadPreviewUrl = spriteUrlForMood(pack, core::Mood::Sad);
        item.insert(QStringLiteral("previewUrl"), previewUrl.toString());
        item.insert(QStringLiteral("previewAnimated"), isAnimatedSpriteUrl(previewUrl));
        item.insert(QStringLiteral("sadPreviewUrl"), sadPreviewUrl.toString());
        item.insert(QStringLiteral("sadPreviewAnimated"), isAnimatedSpriteUrl(sadPreviewUrl));

        QStringList warnings;
        warnings.reserve(static_cast<qsizetype>(pack.unsupportedSpriteWarnings.size()));
        for (const auto &w : pack.unsupportedSpriteWarnings) {
            warnings.append(QString::fromStdString(w));
        }
        item.insert(QStringLiteral("warnings"), warnings);
        out.append(item);
    }
    return out;
}

QUrl PackManager::spriteUrlForMood(const core::MascotPack &pack, core::Mood mood) {
    const std::string rel = core::resolveSpritePath(pack, mood);
    if (rel.empty()) {
        return {};
    }
    const QString baseDir = QString::fromStdString(pack.baseDir);
    const QString relQ = QString::fromStdString(rel);
    if (pack.isBuiltIn && baseDir.startsWith(QStringLiteral(":/"))) {
        return QUrl(QStringLiteral("qrc") + baseDir + QLatin1Char('/') + relQ);
    }
    return QUrl::fromLocalFile(QDir(baseDir).filePath(relQ));
}

QUrl PackManager::spriteUrlForReboot(const core::MascotPack &pack, core::Mood fallbackMood) {
    const std::string rel = core::resolveRebootSpritePath(pack, fallbackMood);
    if (rel.empty()) {
        return {};
    }
    const QString baseDir = QString::fromStdString(pack.baseDir);
    const QString relQ = QString::fromStdString(rel);
    if (pack.isBuiltIn && baseDir.startsWith(QStringLiteral(":/"))) {
        return QUrl(QStringLiteral("qrc") + baseDir + QLatin1Char('/') + relQ);
    }
    return QUrl::fromLocalFile(QDir(baseDir).filePath(relQ));
}

bool PackManager::isAnimatedSpriteUrl(const QUrl &url) {
    const QString path = localPathForSpriteUrl(url);
    if (!path.isEmpty() && QFileInfo::exists(path)) {
        QImageReader reader(path);
        reader.setDecideFormatFromContent(true);
        if (reader.canRead()) {
            if (!reader.supportsAnimation()) {
                return false;
            }
            const int frames = reader.imageCount();
            // imageCount() > 1 for multi-frame WebP/GIF; <= 0 when decoder streams without pre-counting.
            return frames > 1 || frames <= 0;
        }
    }
    return core::isAnimatedSpritePath(url.toString().toStdString());
}

PackManager::ImportResult PackManager::importPack(const QUrl &sourceUrl) {
    ImportResult result;
    const QString localPath = sourceUrl.isLocalFile() ? sourceUrl.toLocalFile() : sourceUrl.toString();
    const QFileInfo srcInfo(localPath);
    if (!srcInfo.exists()) {
        result.error = QStringLiteral("Selected path does not exist.");
        return result;
    }

    QTemporaryDir tempDir;
    QString stagingRoot;
    if (srcInfo.isDir()) {
        stagingRoot = locatePackRoot(srcInfo.absoluteFilePath());
    } else if (srcInfo.isFile()) {
        if (!tempDir.isValid()) {
            result.error = QStringLiteral("Failed to create temporary directory.");
            return result;
        }
        if (!extractZipSafely(srcInfo.absoluteFilePath(), tempDir.path(), result.error)) {
            return result;
        }
        stagingRoot = locatePackRoot(tempDir.path());
    }

    if (stagingRoot.isEmpty()) {
        result.error = QStringLiteral("No valid pack.json found at archive or folder root.");
        return result;
    }

    const auto parsed = loadPackFromDir(stagingRoot, false);
    if (!parsed.has_value()) {
        result.error = QStringLiteral("pack.json is invalid or missing sprites.");
        return result;
    }

    QString targetId = sanitizePackId(QString::fromStdString(parsed->id));
    if (targetId.isEmpty()) {
        targetId = sanitizePackId(srcInfo.baseName());
    }
    if (targetId.isEmpty()) {
        targetId = QStringLiteral("custom-pack");
    }

    // Avoid colliding with built-in pack IDs.
    const bool builtInCollision = std::ranges::any_of(kBuiltInPackIds, [&targetId](const char *id) {
        return targetId == QString::fromLatin1(id);
    });
    if (builtInCollision) {
        targetId += QStringLiteral("-custom");
    }

    if (!QDir().mkpath(m_userPacksDir)) {
        result.error = QStringLiteral("Could not create packs directory: ") + m_userPacksDir;
        return result;
    }

    const QString targetDir = QDir(m_userPacksDir).filePath(targetId);
    if (QDir(targetDir).exists()) {
        QDir(targetDir).removeRecursively();
    }

    if (!copyDirectoryRecursive(stagingRoot, targetDir, result.error)) {
        QDir(targetDir).removeRecursively();
        return result;
    }

    // If we had to disambiguate the ID, update pack.json in the copied folder.
    if (targetId.toStdString() != parsed->id) {
        QFile manifestFile(QDir(targetDir).filePath(QStringLiteral("pack.json")));
        if (manifestFile.open(QIODevice::ReadOnly)) {
            QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll());
            manifestFile.close();
            if (doc.isObject()) {
                QJsonObject obj = doc.object();
                obj.insert(QStringLiteral("id"), targetId);
                if (manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    manifestFile.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
                }
            }
        }
    }

    reload();
    result.ok = true;
    result.packId = targetId;
    result.packName = QString::fromStdString(parsed->name);
    for (const auto &w : parsed->unsupportedSpriteWarnings) {
        result.warnings.append(QString::fromStdString(w));
    }
    return result;
}

bool PackManager::removePack(const QString &id) {
    const auto found = findPack(id);
    if (!found.has_value() || found->isBuiltIn || found->id != id.toStdString()) {
        return false;
    }
    const QString packDir = QString::fromStdString(found->baseDir);
    if (!packDir.startsWith(m_userPacksDir)) {
        return false;
    }
    const bool removed = QDir(packDir).removeRecursively();
    reload();
    return removed;
}

std::optional<core::MascotPack> PackManager::loadPackFromDir(const QString &dirPath, bool isBuiltIn) {
    QFile manifestFile(dirPath + QStringLiteral("/pack.json"));
    if (!manifestFile.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }

    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return std::nullopt;
    }

    const QJsonObject root = doc.object();
    core::MascotPack pack;
    pack.id = root.value(QStringLiteral("id")).toString().trimmed().toStdString();
    pack.name = root.value(QStringLiteral("name")).toString().trimmed().toStdString();
    pack.author = root.value(QStringLiteral("author")).toString().trimmed().toStdString();
    pack.version = root.value(QStringLiteral("version")).toString(QStringLiteral("1.0")).trimmed().toStdString();
    pack.description = root.value(QStringLiteral("description")).toString().trimmed().toStdString();
    pack.pixelArt = root.value(QStringLiteral("pixelArt")).toBool(false);
    pack.isBuiltIn = isBuiltIn;
    pack.baseDir = dirPath.toStdString();

    if (pack.id.empty() || pack.name.empty()) {
        return std::nullopt;
    }

    const QJsonObject spritesObj = root.value(QStringLiteral("sprites")).toObject();
    for (auto it = spritesObj.constBegin(); it != spritesObj.constEnd(); ++it) {
        const QString relPath = spriteValueToRelPath(it.value());
        if (!core::isSafeRelativePackPath(relPath.toStdString())) {
            continue;
        }
        const bool isRebootKey = it.key().compare(QStringLiteral("reboot"), Qt::CaseInsensitive) == 0;
        core::Mood mood{};
        if (!isRebootKey && !core::parseMoodKey(it.key().toStdString(), mood)) {
            continue;
        }
        const QString fullPath = isBuiltIn
            ? (dirPath + QLatin1Char('/') + relPath)
            : QDir(dirPath).filePath(relPath);
        if (!QFileInfo::exists(fullPath)) {
            pack.unsupportedSpriteWarnings.push_back(
                QStringLiteral("%1 (%2): file not found in pack (won't show)")
                    .arg(it.key(), relPath)
                    .toStdString()
            );
            continue;
        }

        if (!isBuiltIn) {
            if (const QString warn = checkSpriteFormatWarning(it.key(), relPath, fullPath); !warn.isEmpty()) {
                pack.unsupportedSpriteWarnings.push_back(warn.toStdString());
            }
        }

        if (isRebootKey) {
            pack.rebootSprite = relPath.toStdString();
        } else {
            pack.sprites[mood] = relPath.toStdString();
        }
    }

    if (pack.sprites.empty() && pack.rebootSprite.empty()) {
        return std::nullopt;
    }

    auto parseLineList = [](const QJsonValue &val) -> std::vector<std::string> {
        std::vector<std::string> lines;
        if (val.isArray()) {
            const QJsonArray arr = val.toArray();
            for (const auto &v : arr) {
                const QString line = v.toString().trimmed();
                if (!line.isEmpty()) {
                    lines.push_back(line.toStdString());
                }
            }
        } else if (val.isString()) {
            const QString line = val.toString().trimmed();
            if (!line.isEmpty()) {
                lines.push_back(line.toStdString());
            }
        }
        return lines;
    };

    auto loadMoodLines = [&parseLineList](
                             const QJsonObject &obj,
                             std::map<core::Mood, std::vector<std::string>> &dest,
                             std::vector<std::string> &rebootDest
                         ) {
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            std::vector<std::string> lines = parseLineList(it.value());
            if (lines.empty()) {
                continue;
            }
            if (it.key().compare(QStringLiteral("reboot"), Qt::CaseInsensitive) == 0) {
                rebootDest = std::move(lines);
                continue;
            }
            core::Mood mood{};
            if (core::parseMoodKey(it.key().toStdString(), mood)) {
                dest[mood] = std::move(lines);
            }
        }
    };

    loadMoodLines(root.value(QStringLiteral("quips")).toObject(), pack.quips, pack.rebootQuips);
    loadMoodLines(root.value(QStringLiteral("headlines")).toObject(), pack.headlines, pack.rebootHeadlines);

    auto loadStringMap = [](const QJsonObject &obj, std::map<std::string, std::string> &dest) {
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            const QString key = it.key().trimmed();
            const QString val = it.value().toString().trimmed();
            if (!key.isEmpty() && !val.isEmpty()) {
                dest[key.toStdString()] = val.toStdString();
            }
        }
    };
    loadStringMap(root.value(QStringLiteral("colors")).toObject(), pack.colors);
    loadStringMap(root.value(QStringLiteral("labels")).toObject(), pack.labels);

    return pack;
}

QString PackManager::sanitizePackId(const QString &raw) {
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw.toLower()) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
            || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
            || ch == QLatin1Char('-')
            || ch == QLatin1Char('_')) {
            out.append(ch);
        } else if (ch == QLatin1Char(' ')) {
            out.append(QLatin1Char('-'));
        }
    }
    return out;
}

bool PackManager::copyDirectoryRecursive(const QString &srcDir, const QString &dstDir, QString &errorOut) {
    const QDir source(srcDir);
    if (!QDir().mkpath(dstDir)) {
        errorOut = QStringLiteral("Failed to create directory: ") + dstDir;
        return false;
    }
    QDirIterator it(srcDir, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString srcPath = it.next();
        const QString relPath = source.relativeFilePath(srcPath);
        if (!core::isSafeRelativePackPath(relPath.toStdString())) {
            errorOut = QStringLiteral("Unsafe relative path: ") + relPath;
            return false;
        }
        const QString dstPath = QDir(dstDir).filePath(relPath);
        if (it.fileInfo().isDir()) {
            if (!QDir().mkpath(dstPath)) {
                errorOut = QStringLiteral("Failed to create subdirectory: ") + dstPath;
                return false;
            }
        } else {
            if (!QDir().mkpath(QFileInfo(dstPath).absolutePath())) {
                errorOut = QStringLiteral("Failed to create parent directory for: ") + relPath;
                return false;
            }
            if (!QFile::copy(srcPath, dstPath)) {
                errorOut = QStringLiteral("Failed to copy file: ") + relPath;
                return false;
            }
        }
    }
    return true;
}

} // namespace fluctus::updater::backend
