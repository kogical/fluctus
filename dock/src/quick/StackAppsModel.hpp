// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QAbstractListModel>
#include <QIcon>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <functional>

namespace fluctus::quick {

class StackListModel;

/// What the grid shows for one stored app id.
struct StackAppEntry {
    QString name; ///< Display name; the raw id when the app cannot be resolved.
    QString icon; ///< Icon name; a placeholder when the app cannot be resolved.
    /// The icon resolved through the platform icon theme (what TasksModel hands the dock). When
    /// set it is what `decoration` returns, because a bare name only finds icons that hicolor has.
    QIcon themeIcon = {};
    QString description = {}; ///< Generic name or comment, for the tooltip.
    QUrl url = {};            ///< The app's .desktop file, as a launcher URL (empty when unresolved).
};

/// Resolves a stored storage id to a name and icon. Injected so this model stays free of KDE
/// libraries (the real one, `StackAppResolver`, lives in `src/backend/`).
using StackAppResolverFn = std::function<StackAppEntry(const QString &storageId)>;

/// The apps of one stack, as a list model for the popup grid. Roles: `display` (name),
/// `decoration` (icon name), `storageId` (the stored id, verbatim). An id that does not
/// resolve is still listed (raw id as the name, placeholder icon): nothing is ever dropped
/// from view, because the grid is also how the user removes it.
///
/// Follows `StackListModel`: it re-reads when its stack's apps change, and empties when the
/// stack goes away. `refresh()` re-resolves every row (the service database changed).
class StackAppsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)
    Q_PROPERTY(QString stackId READ stackId CONSTANT FINAL)

public:
    // Unscoped on purpose: Qt item-model roles are plain ints (Qt::UserRole + n) in roleNames()/data().
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class)
        StorageIdRole = Qt::UserRole + 1,
        DescriptionRole,
        LauncherUrlRole,
    };

    StackAppsModel(StackListModel *stacks, QString stackId, StackAppResolverFn resolver, QObject *parent = nullptr);

    [[nodiscard]] QString stackId() const { return m_stackId; }

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    /// The stored id at `row`, or an empty string when out of range.
    Q_INVOKABLE [[nodiscard]] QString storageIdAt(int row) const;

    /// Re-resolves every app (e.g. after the service database changed).
    void refresh();

Q_SIGNALS:
    void countChanged();

private:
    void reload();

    QPointer<StackListModel> m_stacks;
    QString m_stackId;
    StackAppResolverFn m_resolver;
    QStringList m_ids;
    QList<StackAppEntry> m_entries;
};

} // namespace fluctus::quick
