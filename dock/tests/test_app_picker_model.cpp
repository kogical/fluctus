// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/AppPickerModel.hpp"

#include <QtTest>

using fluctus::quick::AppEntry;
using fluctus::quick::AppPickerModel;

namespace {

AppEntry app(const QString &id, const QString &name, const QString &generic = {},
             const QStringList &keywords = {}, const QString &comment = {}) {
    return {id, name, generic, comment, QStringLiteral("icon-") + name.toLower(), keywords};
}

QList<AppEntry> sampleApps() {
    return {
        app(QStringLiteral("org.kde.kate.desktop"), QStringLiteral("Kate"), QStringLiteral("Text Editor"),
            {QStringLiteral("code"), QStringLiteral("programming")}),
        app(QStringLiteral("firefox.desktop"), QStringLiteral("Firefox"), QStringLiteral("Web Browser")),
        app(QStringLiteral("org.kde.konsole.desktop"), QStringLiteral("Konsole"), QStringLiteral("Terminal")),
        // Per-user and web apps as found in ~/.local/share/applications.
        app(QStringLiteral("chrome-abcdefghij-Default.desktop"), QStringLiteral("Calendar (web app)"), {}, {},
            QStringLiteral("A Chromium web app")),
        app(QStringLiteral("my-tool.desktop"), QStringLiteral("My Tool")),
        app(QStringLiteral("zeta.desktop"), QStringLiteral("zeta editor")),
    };
}

QStringList column(const AppPickerModel &m, int role) {
    QStringList out;
    for (int i = 0; i < m.rowCount(); ++i) {
        out.append(m.data(m.index(i), role).toString());
    }
    return out;
}

QStringList names(const AppPickerModel &m) {
    return column(m, Qt::DisplayRole);
}

} // namespace

class AppPickerModelTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void listsEverythingSortedByName() {
        AppPickerModel m(sampleApps);
        QCOMPARE(names(m), (QStringList{QStringLiteral("Calendar (web app)"), QStringLiteral("Firefox"),
                                        QStringLiteral("Kate"), QStringLiteral("Konsole"), QStringLiteral("My Tool"),
                                        QStringLiteral("zeta editor")}));
    }

    void perUserAndWebAppsAreListedWithTheirIds() {
        AppPickerModel m(sampleApps);
        const QStringList ids = column(m, AppPickerModel::StorageIdRole);
        QVERIFY(ids.contains(QStringLiteral("chrome-abcdefghij-Default.desktop")));
        QVERIFY(ids.contains(QStringLiteral("my-tool.desktop")));
    }

    void rolesCarryIconAndSubtitle() {
        AppPickerModel m(sampleApps);
        m.setFilterText(QStringLiteral("kate"));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.data(m.index(0), Qt::DecorationRole).toString(), QStringLiteral("icon-kate"));
        QCOMPARE(m.data(m.index(0), AppPickerModel::SubtitleRole).toString(), QStringLiteral("Text Editor"));
        m.setFilterText(QStringLiteral("calendar"));
        QCOMPARE(m.data(m.index(0), AppPickerModel::SubtitleRole).toString(), QStringLiteral("A Chromium web app"));
        QCOMPARE(m.storageIdAt(0), QStringLiteral("chrome-abcdefghij-Default.desktop"));
        QCOMPARE(m.storageIdAt(5), QString());
    }

    void filterIsCaseInsensitiveAndMatchesNames() {
        AppPickerModel m(sampleApps);
        m.setFilterText(QStringLiteral("FIRE"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("Firefox")}));
    }

    void filterMatchesGenericNameKeywordAndId() {
        AppPickerModel m(sampleApps);
        m.setFilterText(QStringLiteral("browser"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("Firefox")}));
        m.setFilterText(QStringLiteral("programming"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("Kate")}));
        m.setFilterText(QStringLiteral("abcdefghij"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("Calendar (web app)")}));
    }

    void namePrefixThenNameSubstringThenOtherFields() {
        AppPickerModel m(sampleApps);
        // "editor": zeta editor (name substring) before Kate (generic name "Text Editor").
        m.setFilterText(QStringLiteral("editor"));
        QCOMPARE(names(m), (QStringList{QStringLiteral("zeta editor"), QStringLiteral("Kate")}));
        // "e": names starting with it first (none), then names containing it, then other fields.
        m.setFilterText(QStringLiteral("ko"));
        QCOMPARE(names(m).first(), QStringLiteral("Konsole")); // name prefix beats the "org.kde.*" id hits
    }

    void noMatchAndClearingTheFilter() {
        AppPickerModel m(sampleApps);
        QSignalSpy count(&m, &AppPickerModel::countChanged);
        m.setFilterText(QStringLiteral("no such app anywhere"));
        QCOMPARE(m.rowCount(), 0);
        QCOMPARE(count.count(), 1);
        m.setFilterText(QString());
        QCOMPARE(m.rowCount(), 6);
        m.setFilterText(QStringLiteral("   "));
        QCOMPARE(m.rowCount(), 6);
    }

    void duplicatesByNormalisedIdCollapse() {
        AppPickerModel m([] {
            return QList<AppEntry>{app(QStringLiteral("Firefox.desktop"), QStringLiteral("Firefox")),
                                   app(QStringLiteral("firefox"), QStringLiteral("Firefox (copy)")),
                                   app(QString(), QStringLiteral("No id"))};
        });
        QCOMPARE(names(m), (QStringList{QStringLiteral("Firefox")}));
    }

    void excludedIdsMarkAlreadyAddedByNormalisedId() {
        AppPickerModel m(sampleApps);
        QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
        m.setExcludedIds({QStringLiteral("FIREFOX"), QStringLiteral("org.kde.kate")});
        QVERIFY(changed.count() >= 1);
        QStringList added;
        for (int i = 0; i < m.rowCount(); ++i) {
            if (m.data(m.index(i), AppPickerModel::AlreadyAddedRole).toBool()) {
                added.append(m.data(m.index(i), Qt::DisplayRole).toString());
            }
        }
        QCOMPARE(added, (QStringList{QStringLiteral("Firefox"), QStringLiteral("Kate")}));
        QCOMPARE(m.rowCount(), 6); // still listed, only marked
    }

    void refreshKeepsFilterAndExclusions() {
        QList<AppEntry> apps = sampleApps();
        AppPickerModel m([&apps] { return apps; });
        m.setFilterText(QStringLiteral("fire"));
        m.setExcludedIds({QStringLiteral("firefox.desktop")});
        apps.append(app(QStringLiteral("firedragon.desktop"), QStringLiteral("Firedragon")));
        m.refresh();
        QCOMPARE(names(m), (QStringList{QStringLiteral("Firedragon"), QStringLiteral("Firefox")}));
        QVERIFY(m.data(m.index(1), AppPickerModel::AlreadyAddedRole).toBool());
        QVERIFY(!m.data(m.index(0), AppPickerModel::AlreadyAddedRole).toBool());
    }

    void emptySourceIsAnEmptyList() {
        AppPickerModel m(fluctus::quick::AppSourceFn{});
        QCOMPARE(m.rowCount(), 0);
        m.setFilterText(QStringLiteral("x"));
        QCOMPARE(m.rowCount(), 0);
    }
};

QTEST_GUILESS_MAIN(AppPickerModelTest)
#include "test_app_picker_model.moc"
