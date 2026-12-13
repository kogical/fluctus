// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/UpdaterTypes.hpp"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <optional>
#include <vector>

namespace fluctus::updater::backend {

/// Discovers built-in and user-imported mascot packs, resolves sprite URLs and quips for the
/// current mood, and safely imports custom `.zip` or folder packs into user data storage.
class PackManager final : public QObject {
    Q_OBJECT

public:
    struct ImportResult {
        bool ok{false};
        QString packId;
        QString packName;
        QString error;
        QStringList warnings;
    };

    explicit PackManager(QObject *parent = nullptr);
    explicit PackManager(QString userPacksDir, QObject *parent = nullptr);

    void reload();

    [[nodiscard]] const std::vector<core::MascotPack> &packs() const noexcept { return m_packs; }
    [[nodiscard]] std::optional<core::MascotPack> findPack(const QString &id) const;
    [[nodiscard]] QVariantList packsVariantList() const;

    /// Resolves the QML-loadable URL (`qrc:/...` or `file://...`) for `pack` and `mood`.
    [[nodiscard]] static QUrl spriteUrlForMood(const core::MascotPack &pack, core::Mood mood);

    /// Resolves the QML-loadable URL for the reboot-waiting state (falls back to `fallbackMood`).
    [[nodiscard]] static QUrl spriteUrlForReboot(
        const core::MascotPack &pack,
        core::Mood fallbackMood = core::Mood::Celebrating
    );

    /// Returns true when the resolved sprite is genuinely multi-frame animated (e.g. animated WebP/GIF).
    /// Static `.webp` files return false so QML renders them with crisp mipmapping.
    [[nodiscard]] static bool isAnimatedSpriteUrl(const QUrl &url);

    /// Imports a custom mascot pack from a local `.zip` archive or directory containing `pack.json`.
    [[nodiscard]] ImportResult importPack(const QUrl &sourceUrl);

    /// Deletes a user-imported pack (refuses built-in packs).
    [[nodiscard]] bool removePack(const QString &id);

    [[nodiscard]] QString userPacksDir() const { return m_userPacksDir; }

Q_SIGNALS:
    void packsChanged();

private:
    static QString defaultUserPacksDir();
    static std::optional<core::MascotPack> loadPackFromDir(
        const QString &dirPath,
        bool isBuiltIn
    );
    static QString sanitizePackId(const QString &raw);
    static bool copyDirectoryRecursive(const QString &srcDir, const QString &dstDir, QString &errorOut);

    QString m_userPacksDir;
    std::vector<core::MascotPack> m_packs;
};

} // namespace fluctus::updater::backend
