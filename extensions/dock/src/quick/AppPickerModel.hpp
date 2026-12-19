// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <functional>
#include <vector>

namespace fluctus::quick {

/// One installed app as the picker shows it.
struct AppEntry {
    QString storageId;   ///< The id a stack stores (e.g. "org.kde.kate.desktop").
    QString name;
    QString genericName; ///< e.g. "Text Editor"; shown as the subtitle when set.
    QString comment;     ///< Fallback subtitle.
    QString iconName;
    QStringList keywords;
};

/// Where the entries come from. Injected so the model needs no KDE library (the real source,
/// `backend/AppCatalog`, asks KApplicationTrader).
using AppSourceFn = std::function<QList<AppEntry>()>;

/// A searchable, name-sorted list of installed apps for an "add apps" picker. Free of Fluctus and
/// stack types, so any widget can use it.
///
/// `filterText` matches case-insensitively as a substring of the name, generic name, keywords or
/// storage id; name matches come first (prefix before substring), then the rest, each group by
/// name. Entries are unique by normalised storage id (the first one wins), so "Firefox.desktop"
/// and "firefox" are one app. `excludedIds` marks apps that are already taken: they stay listed
/// with `alreadyAdded` true so the view can show them disabled.
class AppPickerModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged FINAL)
    Q_PROPERTY(QStringList excludedIds READ excludedIds WRITE setExcludedIds NOTIFY excludedIdsChanged FINAL)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged FINAL)

public:
    // Unscoped on purpose: Qt item-model roles are plain ints (Qt::UserRole + n) in roleNames()/data().
    enum Role : std::uint16_t { // NOLINT(cppcoreguidelines-use-enum-class)
        StorageIdRole = Qt::UserRole + 1,
        SubtitleRole,
        AlreadyAddedRole,
    };
    Q_ENUM(Role)

    explicit AppPickerModel(AppSourceFn source, QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    /// `display` (name), `decoration` (icon name), `storageId`, `subtitle`, `alreadyAdded`.
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString filterText() const { return m_filter; }
    void setFilterText(const QString &text);
    [[nodiscard]] QStringList excludedIds() const { return m_excluded; }
    void setExcludedIds(const QStringList &ids);

    /// Asks the source again (the application list changed), keeping the filter.
    Q_INVOKABLE void refresh();
    Q_INVOKABLE [[nodiscard]] QString storageIdAt(int row) const;

Q_SIGNALS:
    void filterTextChanged();
    void excludedIdsChanged();
    void countChanged();

private:
    struct Item {
        AppEntry entry;
        QString key; ///< Normalised storage id.
    };

    void rebuild();
    [[nodiscard]] bool isExcluded(const QString &key) const { return m_excludedKeys.contains(key); }

    AppSourceFn m_source;
    std::vector<Item> m_all;     ///< Deduped, sorted by name.
    std::vector<int> m_visible;  ///< Indices into `m_all` that match the filter, in display order.
    QString m_filter;
    QStringList m_excluded;
    QSet<QString> m_excludedKeys;
};

} // namespace fluctus::quick
