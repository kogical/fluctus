// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

// The applet's config scheme is built from the applet's own KConfigGroup inside
// plasma-org.kde.plasma.desktop-appletsrc, which changes how its items are named. These tests
// build exactly that, from the real main.xml, so the storage code is tested against the layout
// plasmashell really uses (a flat test file hides the difference).

#include "core/Stack.hpp"
#include "storage/ConfigEntry.hpp"
#include "storage/JsonStackStore.hpp"
#include "storage/StackAnchors.hpp"

#include <KConfigGroup>
#include <KConfigLoader>
#include <KSharedConfig>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <memory>

using fluctus::storage::JsonStackStore;
using fluctus::storage::readConfigEntry;
using fluctus::storage::StackAnchors;
using fluctus::storage::writeConfigEntry;

namespace {
const QString kId = QStringLiteral("11111111-1111-4111-8111-111111111111");
const QString kOldAnchor = QStringLiteral("file:///home/dan/.local/share/fluctus/stacks/fluctus-stack-")
    + kId + QStringLiteral(".desktop");

const QString kStacksJson = QStringLiteral(
    R"([{"id":"11111111-1111-4111-8111-111111111111","name":"Dev","icon":"folder-development",)"
    R"("apps":["org.kde.dolphin.desktop","org.kde.kate.desktop","org.kde.konsole.desktop","systemsettings.desktop"]}])");

/// One applet's configuration as plasmashell keeps it.
struct AppletConfig {
    KSharedConfigPtr file;
    KConfigGroup group;
    std::unique_ptr<KConfigLoader> loader;
};

QString mainXmlPath() {
    return QString::fromUtf8(QT_TESTCASE_SOURCEDIR) + QStringLiteral("/../package/contents/config/main.xml");
}

AppletConfig openApplet(const QString &path) {
    AppletConfig applet;
    applet.file = KSharedConfig::openConfig(path, KConfig::SimpleConfig);
    applet.group = applet.file->group(QStringLiteral("Containments")).group(QStringLiteral("7"))
                       .group(QStringLiteral("Applets")).group(QStringLiteral("12"))
                       .group(QStringLiteral("Configuration"));
    QFile xml(mainXmlPath());
    if (xml.exists()) { // the loader opens the device itself
        applet.loader = std::make_unique<KConfigLoader>(applet.group, &xml);
    }
    return applet;
}
} // namespace

class StackConfigEntryTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void init() {
        m_path = m_dir.filePath(QStringLiteral("appletsrc"));
        QFile::remove(m_path);
    }

    void mainXmlDeclaresTheEntries() {
        AppletConfig applet = openApplet(m_path);
        QVERIFY2(applet.loader, qPrintable(mainXmlPath()));
        QVERIFY(readConfigEntry(applet.loader.get(), QStringLiteral("stacks")).isValid());
        QCOMPARE(readConfigEntry(applet.loader.get(), QStringLiteral("stacks")).toString(), QString());
        QVERIFY(readConfigEntry(applet.loader.get(), QStringLiteral("launchers")).isValid());
    }

    void readsValuesSeededInTheAppletGroup() {
        seedFile(kStacksJson, kOldAnchor + QStringLiteral(",applications:systemsettings.desktop"));
        AppletConfig applet = openApplet(m_path);
        QVERIFY(applet.loader);

        QCOMPARE(readConfigEntry(applet.loader.get(), QStringLiteral("stacks")).toString(), kStacksJson);
        QCOMPARE(readConfigEntry(applet.loader.get(), QStringLiteral("launchers")).toStringList(),
                 (QStringList{kOldAnchor, QStringLiteral("applications:systemsettings.desktop")}));
    }

    void storeLoadsTheSeededStack() {
        seedFile(kStacksJson, kOldAnchor);
        AppletConfig applet = openApplet(m_path);
        QVERIFY(applet.loader);
        KConfigLoader *scheme = applet.loader.get();

        JsonStackStore store(
            [scheme] { return readConfigEntry(scheme, QStringLiteral("stacks")).toString(); },
            [scheme](const QString &json) { return writeConfigEntry(scheme, QStringLiteral("stacks"), json); });
        const auto stacks = store.load();
        QCOMPARE(stacks.size(), std::size_t{1});
        QCOMPARE(stacks[0].id(), kId.toStdString());
        QCOMPARE(stacks[0].name(), std::string("Dev"));
        QCOMPARE(stacks[0].apps().size(), std::size_t{4});
    }

    void seededPinIsHealedAndRewrittenToTheLocalAnchor() {
        // The whole startup path of the real-panel test: stack in the config, the old anchor
        // path in the launchers, nothing in the new anchor directory.
        seedFile(kStacksJson, kOldAnchor + QStringLiteral(",applications:systemsettings.desktop"));
        AppletConfig applet = openApplet(m_path);
        QVERIFY(applet.loader);
        KConfigLoader *scheme = applet.loader.get();

        JsonStackStore store(
            [scheme] { return readConfigEntry(scheme, QStringLiteral("stacks")).toString(); },
            [scheme](const QString &json) { return writeConfigEntry(scheme, QStringLiteral("stacks"), json); });
        const auto stacks = store.load();
        QCOMPARE(stacks.size(), std::size_t{1});

        const StackAnchors anchors(m_dir.filePath(QStringLiteral("fluctus-dock/stacks")));
        QCOMPARE(anchors.healAll(stacks), 1);
        QVERIFY(anchors.anchorExists(kId));

        const QStringList launchers = readConfigEntry(scheme, QStringLiteral("launchers")).toStringList();
        const QStringList fixed = anchors.rewriteLaunchers(launchers);
        QCOMPARE(fixed.size(), 2);
        QCOMPARE(fixed.at(0), QUrl::fromLocalFile(anchors.anchorPath(kId)).toString(QUrl::FullyEncoded));
        QCOMPARE(fixed.at(1), launchers.at(1));

        QVERIFY(writeConfigEntry(scheme, QStringLiteral("launchers"), fixed));
        // Written back: a second pass finds nothing to do.
        QCOMPARE(anchors.rewriteLaunchers(readConfigEntry(scheme, QStringLiteral("launchers")).toStringList()),
                 fixed);
    }

    void writesReachTheFileAndSurviveAReload() {
        seedFile(QString(), QStringLiteral("applications:a.desktop"));
        {
            AppletConfig applet = openApplet(m_path);
            QVERIFY(applet.loader);
            QVERIFY(writeConfigEntry(applet.loader.get(), QStringLiteral("stacks"), kStacksJson));
            QVERIFY(writeConfigEntry(applet.loader.get(), QStringLiteral("launchers"),
                                     QStringList{QStringLiteral("x"), QStringLiteral("y")}));
        }
        // A new reader of the same file (what the next plasmashell start sees).
        KSharedConfig::openConfig(m_path, KConfig::SimpleConfig)->reparseConfiguration();
        AppletConfig again = openApplet(m_path);
        QVERIFY(again.loader);
        QCOMPARE(readConfigEntry(again.loader.get(), QStringLiteral("stacks")).toString(), kStacksJson);
        QCOMPARE(readConfigEntry(again.loader.get(), QStringLiteral("launchers")).toStringList(),
                 (QStringList{QStringLiteral("x"), QStringLiteral("y")}));
        // Written under the applet's own group, where Plasmoid.configuration reads it.
        QCOMPARE(again.group.group(QStringLiteral("General")).readEntry("stacks", QString()), kStacksJson);
    }

    void failedSaveLeavesTheOldValueInMemory() {
        seedFile(QStringLiteral("[]"), QStringLiteral("applications:a.desktop"));
        AppletConfig applet = openApplet(m_path);
        QVERIFY(applet.loader);
        const QString before = readConfigEntry(applet.loader.get(), QStringLiteral("stacks")).toString();
        // No write access to the config directory: saving fails.
        const QString dir = QFileInfo(m_path).absolutePath();
        const auto original = QFile::permissions(dir);
        QVERIFY(QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        QFile::setPermissions(m_path, QFileDevice::ReadOwner);
        const bool written = writeConfigEntry(applet.loader.get(), QStringLiteral("stacks"), kStacksJson);
        QFile::setPermissions(dir, original);
        QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        if (written) {
            QSKIP("this environment lets a read-only config be written (running as root?)");
        }
        QCOMPARE(readConfigEntry(applet.loader.get(), QStringLiteral("stacks")).toString(), before);
    }

    void missingSchemeOrEntryIsHandled() {
        QVERIFY(!readConfigEntry(nullptr, QStringLiteral("stacks")).isValid());
        QVERIFY(!writeConfigEntry(nullptr, QStringLiteral("stacks"), QStringLiteral("x")));
        AppletConfig applet = openApplet(m_path);
        QVERIFY(applet.loader);
        QVERIFY(!readConfigEntry(applet.loader.get(), QStringLiteral("noSuchEntry")).isValid());
        QVERIFY(!writeConfigEntry(applet.loader.get(), QStringLiteral("noSuchEntry"), QStringLiteral("x")));
    }

private:
    void seedFile(const QString &stacksLine, const QString &launchers) {
        QFile f(m_path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[Containments][7][Applets][12][Configuration][General]\n");
        f.write("launchers=" + launchers.toUtf8() + "\n");
        if (!stacksLine.isEmpty()) {
            f.write("stacks=" + stacksLine.toUtf8() + "\n");
        }
    }

    QTemporaryDir m_dir;
    QString m_path;
};

QTEST_GUILESS_MAIN(StackConfigEntryTest)
#include "test_stack_config_entry.moc"
