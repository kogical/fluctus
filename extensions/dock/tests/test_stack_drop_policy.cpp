// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "quick/StackDropPolicy.hpp"

#include <QtTest/QtTest>

using namespace Qt::StringLiterals;
using fluctus::quick::StackDropDecision;
using fluctus::quick::StackDropOffer;
using fluctus::quick::StackDropPolicy;

namespace {

const QStringList kInstalled = {
    u"firefox.desktop"_s,
    u"org.kde.kate.desktop"_s,
    u"org.kde.dolphin.desktop"_s,
    u"chrome-cadlkienfkclaiaibeoongdcgmdikeeg-Default.desktop"_s,
};

StackDropPolicy makePolicy() {
    return StackDropPolicy(
        [](const QString &id) { return kInstalled.contains(id); },
        {u"/usr/share/applications"_s, u"/home/dan/.local/share/applications"_s},
        {u"/usr/share/applications/"_s, u"/usr/local/share/applications/"_s, u"/var/lib/flatpak/"_s}
    );
}

StackDropOffer urlOffer(const QStringList &urls, Qt::DropActions supported, const QStringList &formats = {u"text/uri-list"_s}) {
    StackDropOffer offer;
    for (const QString &url : urls) {
        offer.urls.append(QUrl(url));
    }
    offer.supported = supported;
    offer.formats = formats;
    return offer;
}

} // namespace

class StackDropPolicyTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void resolve_data() {
        QTest::addColumn<QString>("link");
        QTest::addColumn<QString>("expected"); // empty = refused
        QTest::newRow("applications id") << "applications:firefox.desktop" << "firefox.desktop";
        QTest::newRow("bare id") << "org.kde.kate.desktop" << "org.kde.kate.desktop";
        QTest::newRow("system path") << "file:///usr/share/applications/org.kde.dolphin.desktop"
                                     << "org.kde.dolphin.desktop";
        QTest::newRow("user path") << "file:///home/dan/.local/share/applications/firefox.desktop" << "firefox.desktop";
        QTest::newRow("encoded path") << "file:///usr/share/applications/org.kde.kate.desktop" << "org.kde.kate.desktop";
        QTest::newRow("web app id verbatim")
            << "applications:chrome-cadlkienfkclaiaibeoongdcgmdikeeg-Default.desktop"
            << "chrome-cadlkienfkclaiaibeoongdcgmdikeeg-Default.desktop";
        QTest::newRow("padded") << "  applications:firefox.desktop \n" << "firefox.desktop";
        QTest::newRow("not installed") << "applications:nothing.desktop" << "";
        QTest::newRow("not desktop file") << "file:///usr/share/applications/readme.txt" << "";
        QTest::newRow("web link") << "https://example.com/firefox.desktop" << "";
        QTest::newRow("plain file") << "file:///home/dan/notes.txt" << "";
        QTest::newRow("folder") << "file:///usr/share/applications/" << "";
        QTest::newRow("outside app folders") << "file:///tmp/firefox.desktop" << "";
        QTest::newRow("outside, home") << "file:///home/dan/Downloads/firefox.desktop" << "";
        QTest::newRow("dot dot detour") << "file:///usr/share/applications/../../../tmp/firefox.desktop" << "";
        QTest::newRow("double slash") << "file:///usr/share//applications/firefox.desktop" << "";
        QTest::newRow("remote file host") << "file://otherhost/usr/share/applications/firefox.desktop" << "";
        QTest::newRow("bad id characters") << "applications:fire fox.desktop" << "";
        QTest::newRow("empty") << "" << "";
    }
    void resolve() {
        QFETCH(QString, link);
        QFETCH(QString, expected);
        QString reason;
        const auto id = makePolicy().resolve(link, &reason);
        if (expected.isEmpty()) {
            QVERIFY2(!id.has_value(), qPrintable(id.value_or(QString())));
            QVERIFY(!reason.isEmpty());
        } else {
            QVERIFY2(id.has_value(), qPrintable(reason));
            QCOMPARE(*id, expected);
        }
    }

    void linksOfPrefersUrlsThenTaskUrl() {
        StackDropOffer withUrls = urlOffer({u"applications:firefox.desktop"_s}, Qt::CopyAction);
        withUrls.taskUrls = {u"applications:org.kde.kate.desktop"_s};
        QCOMPARE(StackDropPolicy::linksOf(withUrls), (QStringList{u"applications:firefox.desktop"_s}));

        StackDropOffer task;
        task.formats = {QString::fromLatin1(StackDropPolicy::kTaskUrlFormat)};
        task.taskUrls = {u"  applications:firefox.desktop?iconData=abc  "_s, u""_s, u"applications:org.kde.kate.desktop"_s};
        QCOMPARE(
            StackDropPolicy::linksOf(task),
            (QStringList{u"applications:firefox.desktop"_s, u"applications:org.kde.kate.desktop"_s})
        );

        StackDropOffer nothing;
        nothing.taskUrls = {u"applications:firefox.desktop"_s}; // format not declared: ignored
        QVERIFY(StackDropPolicy::linksOf(nothing).isEmpty());
    }

    void taskUrlDropIsDecided() {
        StackDropOffer offer;
        offer.formats = {QString::fromLatin1(StackDropPolicy::kTaskUrlFormat)};
        offer.taskUrls = {u"applications:firefox.desktop?x=1"_s};
        offer.supported = Qt::CopyAction;
        const StackDropDecision d = makePolicy().decide(offer, {});
        QCOMPARE(d.action, Qt::CopyAction);
        QCOMPARE(d.added, (QStringList{u"firefox.desktop"_s}));
    }

    void copyPreferredThenLink() {
        const auto policy = makePolicy();
        const auto link = u"applications:firefox.desktop"_s;
        QCOMPARE(policy.decide(urlOffer({link}, Qt::CopyAction | Qt::MoveAction | Qt::LinkAction), {}).action, Qt::CopyAction);
        QCOMPARE(policy.decide(urlOffer({link}, Qt::LinkAction | Qt::MoveAction), {}).action, Qt::LinkAction);
    }

    void moveOnlyRefusedOutsideSystemFolders() {
        const auto policy = makePolicy();
        // Per-user folder: a "move" could delete the user's own file.
        auto d = policy.decide(urlOffer({u"file:///home/dan/.local/share/applications/firefox.desktop"_s}, Qt::MoveAction), {});
        QCOMPARE(d.action, Qt::IgnoreAction);
        QVERIFY(d.added.isEmpty());
        QVERIFY(!d.refused.isEmpty());

        // Detours are never system paths.
        d = policy.decide(urlOffer({u"file:///usr/share/applications/../../../home/dan/x/firefox.desktop"_s}, Qt::MoveAction), {});
        QCOMPARE(d.action, Qt::IgnoreAction);
        QVERIFY(d.added.isEmpty());

        // An applications: link has no file a move could remove, but it is also not a system
        // folder path: refused as a move-only drag.
        d = policy.decide(urlOffer({u"applications:firefox.desktop"_s}, Qt::MoveAction), {});
        QCOMPARE(d.action, Qt::IgnoreAction);
    }

    void moveOnlyAcceptedForSystemFolderAppsOnly() {
        const auto policy = makePolicy();
        auto d = policy.decide(urlOffer({u"file:///usr/share/applications/firefox.desktop"_s}, Qt::MoveAction), {});
        QCOMPARE(d.action, Qt::MoveAction);
        QCOMPARE(d.added, (QStringList{u"firefox.desktop"_s}));

        d = policy.decide(urlOffer({u"file:///var/lib/flatpak/exports/share/applications/org.kde.kate.desktop"_s}, Qt::MoveAction), {});
        // /var/lib/flatpak/exports/... is outside the injected appDirs here, so it is not an app.
        QCOMPARE(d.action, Qt::IgnoreAction);
    }

    void moveOnlyRefusedWhenAnyItemIsNotAnApp() {
        const auto policy = makePolicy();
        const auto d = policy.decide(
            urlOffer(
                {u"file:///usr/share/applications/firefox.desktop"_s, u"file:///usr/share/applications/readme.txt"_s},
                Qt::MoveAction
            ),
            {}
        );
        QCOMPARE(d.action, Qt::IgnoreAction);
        QVERIFY(d.added.isEmpty());
    }

    void moveOnlyRefusedWithExtraFormats() {
        const auto policy = makePolicy();
        const auto d = policy.decide(
            urlOffer(
                {u"file:///usr/share/applications/firefox.desktop"_s},
                Qt::MoveAction,
                {u"text/uri-list"_s, u"text/plain"_s}
            ),
            {}
        );
        QCOMPARE(d.action, Qt::IgnoreAction);
        QVERIFY(d.added.isEmpty());
    }

    void unnamedEmptyFormatIsTolerated() {
        const auto d = makePolicy().decide(
            urlOffer({u"file:///usr/share/applications/firefox.desktop"_s}, Qt::MoveAction, {u""_s, u"text/uri-list"_s}), {}
        );
        QCOMPARE(d.action, Qt::MoveAction);
    }

    void refusesNonAppsAndEmptyDrags() {
        const auto policy = makePolicy();
        auto d = policy.decide(urlOffer({u"file:///home/dan/notes.txt"_s}, Qt::CopyAction), {});
        QCOMPARE(d.action, Qt::IgnoreAction);
        QVERIFY(d.added.isEmpty());
        QCOMPARE(d.refused.size(), 1);

        d = policy.decide(StackDropOffer{}, {});
        QCOMPARE(d.action, Qt::IgnoreAction);
        QCOMPARE(d.refused.size(), 1);
    }

    void duplicatesBlockedBySameIdOnly() {
        const auto policy = makePolicy();
        // Same id in another form is a duplicate; a different app with a similar name is not.
        auto d = policy.decide(
            urlOffer({u"applications:Firefox.desktop"_s, u"applications:org.kde.kate.desktop"_s}, Qt::CopyAction),
            {u"firefox"_s}
        );
        // "Firefox.desktop" is not installed under that spelling, so it is refused as unknown...
        QVERIFY(d.added.contains(u"org.kde.kate.desktop"_s));
        QVERIFY(!d.added.contains(u"Firefox.desktop"_s));

        d = policy.decide(urlOffer({u"applications:firefox.desktop"_s}, Qt::CopyAction), {u"Firefox.Desktop"_s});
        QCOMPARE(d.action, Qt::IgnoreAction); // nothing new: refused
        QVERIFY(d.added.isEmpty());
        QVERIFY(d.refused.first().contains(u"already in the stack"_s));
    }

    void duplicatesInsideOneDropAreAddedOnce() {
        const auto d = makePolicy().decide(
            urlOffer(
                {u"applications:firefox.desktop"_s, u"file:///usr/share/applications/firefox.desktop"_s},
                Qt::CopyAction
            ),
            {}
        );
        QCOMPARE(d.added, (QStringList{u"firefox.desktop"_s}));
        QCOMPARE(d.refused.size(), 1);
        QCOMPARE(d.action, Qt::CopyAction);
    }

    void partialDropAddsTheValidOnes() {
        const auto d = makePolicy().decide(
            urlOffer({u"applications:org.kde.kate.desktop"_s, u"https://example.com"_s}, Qt::CopyAction), {}
        );
        QCOMPARE(d.action, Qt::CopyAction);
        QCOMPARE(d.added, (QStringList{u"org.kde.kate.desktop"_s}));
        QCOMPARE(d.refused.size(), 1);
    }

    void inSystemFolder_data() {
        QTest::addColumn<QString>("url");
        QTest::addColumn<bool>("expected");
        QTest::newRow("usr share") << "file:///usr/share/applications/a.desktop" << true;
        QTest::newRow("usr local") << "file:///usr/local/share/applications/a.desktop" << true;
        QTest::newRow("flatpak system") << "file:///var/lib/flatpak/exports/share/applications/a.desktop" << true;
        QTest::newRow("per-user") << "file:///home/dan/.local/share/applications/a.desktop" << false;
        QTest::newRow("user flatpak") << "file:///home/dan/.local/share/flatpak/exports/a.desktop" << false;
        QTest::newRow("dot dot") << "file:///usr/share/applications/../../../home/a.desktop" << false;
        QTest::newRow("dot segment") << "file:///usr/share/applications/./a.desktop" << false;
        QTest::newRow("double slash") << "file:///usr//share/applications/a.desktop" << false;
        QTest::newRow("prefix trick") << "file:///usr/share/applications-evil/a.desktop" << false;
        QTest::newRow("not file") << "applications:a.desktop" << false;
        QTest::newRow("remote host") << "file://host/usr/share/applications/a.desktop" << false;
    }
    void inSystemFolder() {
        QFETCH(QString, url);
        QFETCH(bool, expected);
        QCOMPARE(makePolicy().inSystemFolder(QUrl(url)), expected);
    }
};

QTEST_GUILESS_MAIN(StackDropPolicyTest)
#include "test_stack_drop_policy.moc"
