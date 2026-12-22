// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

// Drag-to-create (#42): finding the stored pin behind a dock tile (core/PinEntry). The resolver
// is faked: preferred://browser resolves to the browser's URL, broken: to nothing, and every
// other URL to itself, which is what TaskManager::appDataFromUrl does for these cases.

#include "core/PinEntry.hpp"

#include <QtTest/QtTest>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace Qt::StringLiterals;
using fluctus::core::findPinEntry;
using fluctus::core::storedLauncherUrl;
using fluctus::core::uniquePinUrls;

namespace {

constexpr std::string_view kBrowser = "applications:opera-gx.desktop";

std::string fakeResolve(std::string_view stored) {
    if (stored == "preferred://browser") {
        return std::string(kBrowser);
    }
    if (stored.substr(0, 7) == "broken:") {
        return {};
    }
    return std::string(stored);
}

QString show(const std::vector<std::string> &list) {
    QStringList parts;
    for (const std::string &item : list) {
        parts.append(u'"' + QString::fromStdString(item).replace(u'\n', u"\\n"_s) + u'"');
    }
    return u'[' + parts.join(u", "_s) + u']';
}

QString show(const std::optional<std::string> &value) {
    return value ? u'"' + QString::fromStdString(*value) + u'"' : u"nullopt"_s;
}

std::vector<std::string> toStd(const QStringList &list) {
    std::vector<std::string> result;
    for (const QString &item : list) {
        result.push_back(item.toStdString());
    }
    return result;
}

} // namespace

class PinEntryTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void storedUrl_data() {
        QTest::addColumn<QString>("entry");
        QTest::addColumn<QString>("expected");
        QTest::newRow("plain") << u"applications:a.desktop"_s << u"applications:a.desktop"_s;
        QTest::newRow("activity prefix") << u"[act-1]\napplications:a.desktop"_s << u"applications:a.desktop"_s;
        QTest::newRow("two activities") << u"[act-1,act-2]\nfile:///x.desktop"_s << u"file:///x.desktop"_s;
        QTest::newRow("bracket, no newline") << u"[act-1]applications:a.desktop"_s << u"[act-1]applications:a.desktop"_s;
        QTest::newRow("newline without bracket") << u"x\napplications:a.desktop"_s << u"x\napplications:a.desktop"_s;
        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("bracket and newline only") << u"[\n"_s << QString();
        QTest::newRow("preferred kept as stored") << u"preferred://browser"_s << u"preferred://browser"_s;
    }
    void storedUrl() {
        QFETCH(QString, entry);
        QFETCH(QString, expected);
        const std::string input = entry.toStdString();
        const QString actual = QString::fromStdString(std::string(storedLauncherUrl(input)));
        QVERIFY2(actual == expected, qPrintable(u"entry \""_s + entry.replace(u'\n', u"\\n"_s) + u"\" Actual: \""_s
                                                + actual + u"\" Expected: \""_s + expected + u'"'));
    }

    void findPinEntry_data() {
        QTest::addColumn<QStringList>("launchers");
        QTest::addColumn<QString>("tileUrl");
        QTest::addColumn<QString>("expected"); // "<none>" means std::nullopt
        const QString none = u"<none>"_s;
        const QStringList dock = {u"preferred://browser"_s, u"applications:org.kde.dolphin.desktop"_s,
                                  u"file:///home/u/.local/share/fluctus-dock/stacks/fluctus-stack-1.desktop"_s,
                                  u"applications:Cider.desktop"_s, u"[act-1]\napplications:Mousai.desktop"_s};
        QTest::newRow("plain pin") << dock << u"applications:Cider.desktop"_s << u"applications:Cider.desktop"_s;
        QTest::newRow("preferred pin by its browser") << dock << QString::fromUtf8(kBrowser.data(), kBrowser.size())
                                                      << u"preferred://browser"_s;
        QTest::newRow("pin with activity prefix") << dock << u"applications:Mousai.desktop"_s
                                                  << u"applications:Mousai.desktop"_s;
        QTest::newRow("stack anchor") << dock << u"file:///home/u/.local/share/fluctus-dock/stacks/fluctus-stack-1.desktop"_s
                                      << u"file:///home/u/.local/share/fluctus-dock/stacks/fluctus-stack-1.desktop"_s;
        QTest::newRow("running app, not pinned") << dock << u"applications:firefox.desktop"_s << none;
        QTest::newRow("empty tile url") << dock << QString() << none;
        QTest::newRow("empty tile url, unresolvable pin") << QStringList{u"broken:x"_s} << QString() << none;
        QTest::newRow("stored url is not a tile url") << dock << u"preferred://browser"_s << none;
        QTest::newRow("no prefix matching") << dock << u"applications:Cider"_s << none;
        QTest::newRow("no case folding") << dock << u"applications:cider.desktop"_s << none;
        QTest::newRow("pinned twice") << QStringList{u"applications:a.desktop"_s, u"applications:a.desktop"_s}
                                      << u"applications:a.desktop"_s << none;
        QTest::newRow("pinned on two activities")
            << QStringList{u"[act-1]\napplications:a.desktop"_s, u"[act-2]\napplications:a.desktop"_s}
            << u"applications:a.desktop"_s << none;
        QTest::newRow("browser pinned twice, two ways")
            << QStringList{u"preferred://browser"_s, QString::fromUtf8(kBrowser.data(), kBrowser.size())}
            << QString::fromUtf8(kBrowser.data(), kBrowser.size()) << none;
        QTest::newRow("unresolvable pin is never found") << QStringList{u"broken:x"_s} << u"broken:x"_s << none;
        QTest::newRow("empty list") << QStringList{} << u"applications:a.desktop"_s << none;
    }
    void findPinEntry() {
        QFETCH(QStringList, launchers);
        QFETCH(QString, tileUrl);
        QFETCH(QString, expected);
        const std::vector<std::string> list = toStd(launchers);
        const std::optional<std::string> actual =
            fluctus::core::findPinEntry(list, tileUrl.toStdString(), fakeResolve);
        const std::optional<std::string> wanted =
            expected == u"<none>"_s ? std::nullopt : std::optional<std::string>(expected.toStdString());
        QVERIFY2(actual == wanted, qPrintable(u"launchers "_s + show(list) + u" tile \""_s + tileUrl
                                              + u"\" Actual: "_s + show(actual) + u" Expected: "_s + show(wanted)));
    }

    void uniquePinUrls_data() {
        QTest::addColumn<QStringList>("launchers");
        QTest::addColumn<QStringList>("expected");
        QTest::newRow("all unique, browser resolved")
            << QStringList{u"preferred://browser"_s, u"applications:a.desktop"_s, u"[act-1]\napplications:b.desktop"_s}
            << QStringList{QString::fromUtf8(kBrowser.data(), kBrowser.size()), u"applications:a.desktop"_s,
                           u"applications:b.desktop"_s};
        QTest::newRow("duplicate left out, order kept")
            << QStringList{u"applications:a.desktop"_s, u"applications:b.desktop"_s, u"applications:a.desktop"_s,
                           u"applications:c.desktop"_s}
            << QStringList{u"applications:b.desktop"_s, u"applications:c.desktop"_s};
        QTest::newRow("same app on two activities left out")
            << QStringList{u"[act-1]\napplications:a.desktop"_s, u"[act-2]\napplications:a.desktop"_s,
                           u"applications:b.desktop"_s}
            << QStringList{u"applications:b.desktop"_s};
        QTest::newRow("browser pinned two ways left out")
            << QStringList{u"preferred://browser"_s, QString::fromUtf8(kBrowser.data(), kBrowser.size()),
                           u"applications:a.desktop"_s}
            << QStringList{u"applications:a.desktop"_s};
        QTest::newRow("unresolvable left out") << QStringList{u"broken:x"_s, u"applications:a.desktop"_s}
                                               << QStringList{u"applications:a.desktop"_s};
        QTest::newRow("two unresolvable do not count as a duplicate")
            << QStringList{u"broken:x"_s, u"broken:y"_s} << QStringList{};
        QTest::newRow("empty list") << QStringList{} << QStringList{};
    }
    void uniquePinUrls() {
        QFETCH(QStringList, launchers);
        QFETCH(QStringList, expected);
        const std::vector<std::string> list = toStd(launchers);
        const std::vector<std::string> actual = fluctus::core::uniquePinUrls(list, fakeResolve);
        const std::vector<std::string> wanted = toStd(expected);
        QVERIFY2(actual == wanted, qPrintable(u"launchers "_s + show(list) + u" Actual: "_s + show(actual)
                                              + u" Expected: "_s + show(wanted)));
    }
};

QTEST_GUILESS_MAIN(PinEntryTest)
#include "test_pin_entry.moc"
