// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/Stack.hpp"
#include "storage/AnchorHealQueue.hpp"
#include "storage/StackAnchorWatcher.hpp"
#include "storage/StackAnchors.hpp"

#include <KConfig>
#include <KConfigGroup>
#include <QDir>
#include <QFileInfo>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest/QtTest>

using fluctus::core::Stack;
using fluctus::storage::AnchorHealQueue;
using fluctus::storage::StackAnchors;
using fluctus::storage::StackAnchorWatcher;
using Lookup = StackAnchors::Lookup;

namespace {
const QString kId1 = QStringLiteral("0b6f2a4e-1c3d-4e5f-8a9b-0c1d2e3f4a5b");
const QString kId2 = QStringLiteral("9a8b7c6d-5e4f-4a3b-b2c1-d0e9f8a7b6c5");

QStringList listing(const QString &dir) {
    return QDir(dir).entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
}

/// A pin as another machine would have stored it.
QString foreignUrl(const QString &id, const QString &home = QStringLiteral("/home/other")) {
    return QStringLiteral("file://") + home + QStringLiteral("/.local/share/fluctus-dock/stacks/fluctus-stack-")
        + id + QStringLiteral(".desktop");
}

/// The local anchors of two owned stacks (a dock heals these before it rewrites its pins).
bool seed(const StackAnchors &anchors) {
    return anchors.writeAnchor(Stack(kId1.toStdString(), "A", "folder"))
        && anchors.writeAnchor(Stack(kId2.toStdString(), "B", "folder"));
}

QString localUrl(const StackAnchors &anchors, const QString &id) {
    return QUrl::fromLocalFile(anchors.anchorPath(id)).toString(QUrl::FullyEncoded);
}
} // namespace

class StackAnchorsTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true); // safety net only; tests use explicit dirs
        QVERIFY(m_root.isValid());
    }

    void init() {
        m_dir = m_root.filePath(QStringLiteral("stacks"));
        QDir(m_dir).removeRecursively();
    }

    void defaultDirIsUnderTestDataLocation() {
        QVERIFY(StackAnchors::defaultDir().contains(QStringLiteral(".qttest")));
        QVERIFY(StackAnchors::defaultDir().endsWith(QStringLiteral("/fluctus-dock/stacks")));
    }

    void validIds() {
        QVERIFY(StackAnchors::isValidStackId(kId1));
        QVERIFY(!StackAnchors::isValidStackId(QStringLiteral("test1")));
        QVERIFY(!StackAnchors::isValidStackId(QStringLiteral("")));
        QVERIFY(!StackAnchors::isValidStackId(kId1.toUpper()));
        QVERIFY(!StackAnchors::isValidStackId(QLatin1Char('{') + kId1 + QLatin1Char('}')));
        QVERIFY(!StackAnchors::isValidStackId(kId1 + QStringLiteral("x")));
    }

    void anchorContentAndFile() {
        const StackAnchors anchors(m_dir);
        Stack s(kId1.toStdString(), "Dev\ntools", "applications-development");
        QVERIFY(anchors.writeAnchor(s));

        QFile f(anchors.anchorPath(kId1));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QFileInfo(f).absolutePath(), m_dir);
        QVERIFY(QFileInfo(f).fileName().startsWith(QStringLiteral("fluctus-stack-")));

        KConfig parsed(f.fileName(), KConfig::SimpleConfig);
        const KConfigGroup g = parsed.group(QStringLiteral("Desktop Entry"));
        QCOMPARE(g.readEntry("Type", QString()), QStringLiteral("Application"));
        QCOMPARE(g.readEntry("Name", QString()), QStringLiteral("Dev\ntools"));
        QCOMPARE(g.readEntry("Icon", QString()), QStringLiteral("applications-development"));
        QCOMPARE(g.readEntry("Exec", QString()), QStringLiteral("true"));
        QCOMPARE(g.readEntry("NoDisplay", false), true);
        QCOMPARE(g.readEntry("X-Fluctus-Stack-Id", QString()), kId1);
    }

    void emptyIconFallsBack() {
        const StackAnchors anchors(m_dir);
        QVERIFY(anchors.writeAnchor(Stack(kId1.toStdString(), "N", "")));
        KConfig parsed(anchors.anchorPath(kId1), KConfig::SimpleConfig);
        QCOMPARE(parsed.group(QStringLiteral("Desktop Entry")).readEntry("Icon", QString()),
                 QStringLiteral("folder"));
    }

    void rejectsInvalidId() {
        const StackAnchors anchors(m_dir);
        QVERIFY(!anchors.writeAnchor(Stack("test1", "N", "")));
        QVERIFY(!QDir(m_dir).exists());
    }

    void writeIsNoOpWhenUpToDate() {
        const StackAnchors anchors(m_dir);
        const Stack s(kId1.toStdString(), "Dev", "folder");
        QVERIFY(anchors.writeAnchor(s));
        const QString path = anchors.anchorPath(kId1);
        // Backdate the file; an up-to-date anchor must not be rewritten.
        const QDateTime old = QDateTime::currentDateTime().addDays(-3);
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        f.close();
        QVERIFY(anchors.writeAnchor(s));
        QCOMPARE(QFileInfo(path).lastModified().toSecsSinceEpoch(), old.toSecsSinceEpoch());

        // Changed content is rewritten.
        Stack renamed = s;
        renamed.setName("Other");
        QVERIFY(anchors.writeAnchor(renamed));
        QVERIFY(QFileInfo(path).lastModified() > old.addDays(1));
        QCOMPARE(KConfig(path, KConfig::SimpleConfig).group(QStringLiteral("Desktop Entry"))
                     .readEntry("Name", QString()), QStringLiteral("Other"));
        QCOMPARE(listing(m_dir).size(), 1); // no stray temp files
    }

    void healAllRecreatesOnlyMissing() {
        const StackAnchors anchors(m_dir);
        const Stack a(kId1.toStdString(), "A", "folder");
        const Stack b(kId2.toStdString(), "B", "folder");
        const Stack bad("test1", "Bad", "");
        QCOMPARE(anchors.healAll({a, b, bad}), 2);
        QCOMPARE(listing(m_dir).size(), 2);

        QVERIFY(QFile::remove(anchors.anchorPath(kId2)));
        QCOMPARE(anchors.healAll({a, b, bad}), 1);
        QVERIFY(anchors.anchorExists(kId2));
        QCOMPARE(anchors.healAll({a, b, bad}), 0);
    }

    void classifyAcceptsOwnAnchors() {
        const StackAnchors anchors(m_dir);
        QVERIFY(anchors.writeAnchor(Stack(kId1.toStdString(), "A", "")));
        const auto r = anchors.classify(QUrl::fromLocalFile(anchors.anchorPath(kId1)));
        QCOMPARE(r.lookup, Lookup::Present);
        QCOMPARE(r.stackId, kId1);
        QCOMPARE(anchors.stackIdForUrl(QUrl::fromLocalFile(anchors.anchorPath(kId1))), kId1);
        // A path that only normalises into the stacks dir is still that file.
        QCOMPARE(anchors.stackIdForUrl(QUrl::fromLocalFile(m_dir + QStringLiteral("/sub/../")
                                                           + QFileInfo(anchors.anchorPath(kId1)).fileName())),
                 kId1);
    }

    void classifyMissingAnchor() {
        const StackAnchors anchors(m_dir);
        const auto r = anchors.classify(QUrl::fromLocalFile(anchors.anchorPath(kId1)));
        QCOMPARE(r.lookup, Lookup::Missing);
        QCOMPARE(r.stackId, kId1);
    }

    void classifyRejects() {
        const StackAnchors anchors(m_dir);
        QVERIFY(QDir().mkpath(m_dir));
        auto write = [](const QString &path, const QByteArray &data) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        const QByteArray body = "[Desktop Entry]\nType=Application\nName=x\nExec=true\n";

        // Hand-made, non-UUID anchor: intentionally not a stack.
        write(m_dir + QStringLiteral("/fluctus-stack-test1.desktop"), body);
        QVERIFY(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/fluctus-stack-test1.desktop")))
                    .lookup == Lookup::NotStack);

        // UUID name but no (or mismatching) X-Fluctus-Stack-Id key.
        write(anchors.anchorPath(kId1), body);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(anchors.anchorPath(kId1))).lookup, Lookup::NotStack);
        write(anchors.anchorPath(kId2), body + "X-Fluctus-Stack-Id=" + kId1.toUtf8() + "\n");
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(anchors.anchorPath(kId2))).lookup, Lookup::NotStack);

        // Detection goes by file name and header, not by directory: the right name with the
        // right header is a stack wherever it lives, with a wrong header it is not.
        const QString apps = m_root.filePath(QStringLiteral("applications"));
        const QString elsewhere = apps + QStringLiteral("/fluctus-stack-") + kId1 + QStringLiteral(".desktop");
        write(elsewhere, body + "X-Fluctus-Stack-Id=" + kId1.toUtf8() + "\n");
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(elsewhere)).lookup, Lookup::Present);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(elsewhere)).stackId, kId1);

        // A sibling directory's file without the header, other schemes, other names.
        const QString sibling = m_root.filePath(QStringLiteral("stacks-evil"));
        write(sibling + QStringLiteral("/fluctus-stack-") + kId1 + QStringLiteral(".desktop"), body);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/../stacks-evil/fluctus-stack-")
                                                      + kId1 + QStringLiteral(".desktop"))).lookup,
                 Lookup::NotStack);
        // A well-formed name that does not exist anywhere is Missing, in any directory.
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/sub/fluctus-stack-") + kId1
                                                      + QStringLiteral(".desktop"))).lookup,
                 Lookup::Missing);
        QCOMPARE(anchors.classify(QUrl(QStringLiteral("applications:firefox.desktop"))).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl(QStringLiteral("https://example.org/") + kId1)).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl()).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/firefox.desktop"))).lookup,
                 Lookup::NotStack);
    }

    // --- launcher rewrite ----------------------------------------------------------------

    void rewriteForeignHome() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        QCOMPARE(anchors.rewriteLauncher(foreignUrl(kId1)), localUrl(anchors, kId1));
        // Plain absolute path form.
        QCOMPARE(anchors.rewriteLauncher(QStringLiteral("/home/other/x/fluctus-stack-") + kId1
                                         + QStringLiteral(".desktop")),
                 anchors.anchorPath(kId1));
    }

    void rewriteHandlesSpacesAndPercentEncoding() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        QCOMPARE(anchors.rewriteLauncher(foreignUrl(kId1, QStringLiteral("/home/my%20user"))),
                 localUrl(anchors, kId1));

        // A local directory with a space is written percent-encoded and decodes back.
        const StackAnchors spaced(m_root.filePath(QStringLiteral("sp ace/stacks")));
        QVERIFY(seed(spaced));
        const QString result = spaced.rewriteLauncher(foreignUrl(kId1));
        QVERIFY2(result.contains(QStringLiteral("sp%20ace")), qPrintable(result));
        QCOMPARE(QUrl(result).toLocalFile(), spaced.anchorPath(kId1));
        QCOMPARE(spaced.rewriteLauncher(result), result); // and is then stable
    }

    void rewriteKeepsActivityPrefixAndQuery() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        const QString prefix = QStringLiteral("[act-1,act-2]\n");
        QCOMPARE(anchors.rewriteLauncher(prefix + foreignUrl(kId1)), prefix + localUrl(anchors, kId1));
        QCOMPARE(anchors.rewriteLauncher(foreignUrl(kId1) + QStringLiteral("?iconData=abc")),
                 localUrl(anchors, kId1) + QStringLiteral("?iconData=abc"));
        QCOMPARE(anchors.rewriteLauncher(prefix + foreignUrl(kId1) + QStringLiteral("?iconData=abc")),
                 prefix + localUrl(anchors, kId1) + QStringLiteral("?iconData=abc"));
    }

    void rewriteLeavesEverythingElseAlone() {
        const StackAnchors anchors(m_dir);
        const QStringList untouched{
            localUrl(anchors, kId1),
            anchors.anchorPath(kId1),
            QStringLiteral("[act]\n") + localUrl(anchors, kId1),
            QStringLiteral("applications:firefox.desktop"),
            QStringLiteral("preferred://browser"),
            QStringLiteral("file:///usr/share/applications/org.kde.kate.desktop"),
            QStringLiteral("file:///home/other/fluctus-stack-test1.desktop"),
            QStringLiteral("file:///home/other/fluctus-stack-") + kId1.toUpper() + QStringLiteral(".desktop"),
            QStringLiteral("https://example.org/fluctus-stack-") + kId1 + QStringLiteral(".desktop"),
            QStringLiteral("[broken"),
            QString(),
        };
        for (const QString &entry : untouched) {
            QCOMPARE(anchors.rewriteLauncher(entry), entry);
        }
        QCOMPARE(anchors.rewriteLaunchers(untouched), untouched);
    }

    void rewriteSkipsAnExistingFileThatIsNotTheAnchor() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        const QByteArray body = "[Desktop Entry]\nType=Application\nName=x\nExec=true\n";
        auto write = [](const QString &path, const QByteArray &data) {
            QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        // Same name, but not our file (no matching header): left alone.
        const QString stranger = m_root.filePath(QStringLiteral("stranger/fluctus-stack-")) + kId1
            + QStringLiteral(".desktop");
        write(stranger, body);
        const QString strangerUrl = QUrl::fromLocalFile(stranger).toString();
        QCOMPARE(anchors.rewriteLauncher(strangerUrl), strangerUrl);

        // Same name and the right header, in another directory on this machine: moved here.
        const QString genuine = m_root.filePath(QStringLiteral("old-location/fluctus-stack-")) + kId2
            + QStringLiteral(".desktop");
        write(genuine, body + "X-Fluctus-Stack-Id=" + kId2.toUtf8() + "\n");
        QCOMPARE(anchors.rewriteLauncher(QUrl::fromLocalFile(genuine).toString()), localUrl(anchors, kId2));
    }

    void rewriteListKeepsPinOrder() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        const QStringList in{
            QStringLiteral("applications:a.desktop"),
            foreignUrl(kId1),
            QStringLiteral("preferred://browser"),
            foreignUrl(kId2, QStringLiteral("/home/x")),
            QStringLiteral("file:///usr/share/applications/c.desktop"),
        };
        const QStringList expected{
            in.at(0),
            localUrl(anchors, kId1),
            in.at(2),
            localUrl(anchors, kId2),
            in.at(4),
        };
        QCOMPARE(anchors.rewriteLaunchers(in), expected);
    }

    void rewriteListIsIdempotent() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        const QStringList in{
            foreignUrl(kId1),
            QStringLiteral("[a]\n") + foreignUrl(kId2) + QStringLiteral("?iconData=z"),
            localUrl(anchors, kId1),
            QStringLiteral("applications:a.desktop"),
            foreignUrl(kId2, QStringLiteral("/home/x")),
        };
        const QStringList once = anchors.rewriteLaunchers(in);
        QVERIFY(once != in);
        // Writing the result back and running again changes nothing: no write loop.
        QCOMPARE(anchors.rewriteLaunchers(once), once);
    }

    void rewriteLeavesPinsForStacksWithoutALocalAnchor() {
        // A stack this dock does not own is never healed, so there is nothing local to point at:
        // the pin stays exactly as stored (and no file is created).
        const StackAnchors anchors(m_dir);
        const QStringList in{foreignUrl(kId1), QStringLiteral("[a]\n") + foreignUrl(kId2)};
        QCOMPARE(anchors.rewriteLaunchers(in), in);
        QVERIFY(!QDir(m_dir).exists());

        // Once the anchor exists (owned stack, or another dock wrote the shared cache) it moves.
        QVERIFY(anchors.writeAnchor(Stack(kId1.toStdString(), "A", "")));
        const QStringList out = anchors.rewriteLaunchers(in);
        QCOMPARE(out.at(0), localUrl(anchors, kId1));
        QCOMPARE(out.at(1), in.at(1));
    }

    void rewriteListDropsDuplicatesItWouldCreate() {
        const StackAnchors anchors(m_dir);
        QVERIFY(seed(anchors));
        const QString local = localUrl(anchors, kId1);
        const QString browser = QStringLiteral("preferred://browser");
        // The local pin is already there, before or after the foreign copy.
        QCOMPARE(anchors.rewriteLaunchers({foreignUrl(kId1), local}), (QStringList{local}));
        QCOMPARE(anchors.rewriteLaunchers({local, browser, foreignUrl(kId1)}), (QStringList{local, browser}));
        // Two foreign spellings of one anchor collapse to one pin, at the first one's place.
        QCOMPARE(anchors.rewriteLaunchers({foreignUrl(kId1), browser, foreignUrl(kId1, QStringLiteral("/home/x"))}),
                 (QStringList{local, browser}));
    }

    void rewrittenPinClassifiesAsAStack() {
        const StackAnchors anchors(m_dir);
        QVERIFY(anchors.writeAnchor(Stack(kId1.toStdString(), "A", "")));
        QCOMPARE(anchors.classify(QUrl(foreignUrl(kId1))).lookup, Lookup::Missing); // before
        const QString fixed = anchors.rewriteLauncher(foreignUrl(kId1));
        const auto result = anchors.classify(QUrl(fixed));
        QCOMPARE(result.lookup, Lookup::Present);
        QCOMPARE(result.stackId, kId1);
    }

    void lookupsNeverWrite() {
        const StackAnchors anchors(m_dir);
        // Directory does not exist, anchor missing: repeated lookups create nothing.
        const QUrl missing = QUrl::fromLocalFile(anchors.anchorPath(kId1));
        for (int i = 0; i < 50; ++i) {
            QCOMPARE(anchors.classify(missing).lookup, Lookup::Missing);
            QCOMPARE(anchors.stackIdForUrl(missing), kId1);
        }
        QVERIFY(!QDir(m_dir).exists());

        // Existing anchor: repeated lookups leave the file untouched.
        QVERIFY(anchors.writeAnchor(Stack(kId2.toStdString(), "B", "")));
        const QString path = anchors.anchorPath(kId2);
        const QDateTime old = QDateTime::currentDateTime().addDays(-5);
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(old, QFileDevice::FileModificationTime));
        f.close();
        const QStringList before = listing(m_dir);
        for (int i = 0; i < 50; ++i) {
            QCOMPARE(anchors.classify(QUrl::fromLocalFile(path)).lookup, Lookup::Present);
        }
        QCOMPARE(listing(m_dir), before);
        QCOMPARE(QFileInfo(path).lastModified().toSecsSinceEpoch(), old.toSecsSinceEpoch());
    }

    void healQueueIsDeferredAndDeduped() {
        const StackAnchors anchors(m_dir);
        const Stack s(kId1.toStdString(), "A", "");
        int calls = 0;
        AnchorHealQueue queue([&](const QString &id) {
            ++calls;
            return id == kId1 && anchors.writeAnchor(s);
        });
        QSignalSpy healed(&queue, &AnchorHealQueue::healed);

        QVERIFY(queue.request(kId1));
        QVERIFY(!queue.request(kId1)); // deduped while pending
        QVERIFY(!queue.request(kId1));
        QCOMPARE(queue.pendingCount(), 1);
        QCOMPARE(calls, 0);                  // nothing written synchronously
        QVERIFY(!anchors.anchorExists(kId1));

        QTRY_COMPARE(healed.count(), 1);
        QCOMPARE(calls, 1);
        QVERIFY(anchors.anchorExists(kId1));
        QCOMPARE(queue.pendingCount(), 0);
        QCOMPARE(healed.first().first().toString(), kId1);
    }

    void healQueueDoesNotRetryFailures() {
        int calls = 0;
        AnchorHealQueue queue([&](const QString &) {
            ++calls;
            return false;
        });
        QVERIFY(queue.request(kId1));
        QTRY_COMPARE(calls, 1);
        QCOMPARE(queue.pendingCount(), 0);
        QVERIFY(!queue.request(kId1)); // failed once this session: no retry storm
        QVERIFY(!queue.request(QString()));
        QTest::qWait(20);
        QCOMPARE(calls, 1);
    }

    // --- StackAnchorWatcher: runtime heal after a delete ---------------------------------

    void watcherHealsDeletedAnchor() {
        const QString dir = m_root.filePath(QStringLiteral("w1/fluctus/stacks"));
        const StackAnchors anchors(dir);
        const Stack s(kId1.toStdString(), "A", "folder");
        QVERIFY(anchors.writeAnchor(s));

        AnchorHealQueue queue([&](const QString &) { return anchors.writeAnchor(s); });
        StackAnchorWatcher watcher(dir, 30);
        QObject::connect(&watcher, &StackAnchorWatcher::anchorsMayHaveChanged, [&] {
            if (!anchors.anchorExists(kId1)) {
                queue.request(kId1);
            }
        });

        QVERIFY(QFile::remove(anchors.anchorPath(kId1)));
        QTRY_VERIFY_WITH_TIMEOUT(anchors.anchorExists(kId1), 3000);

        // And again: the watch survives a heal.
        QVERIFY(QFile::remove(anchors.anchorPath(kId1)));
        QTRY_VERIFY_WITH_TIMEOUT(anchors.anchorExists(kId1), 3000);
    }

    void watcherHealsWhenWholeDirIsRemoved() {
        const QString dir = m_root.filePath(QStringLiteral("w2/fluctus/stacks"));
        const StackAnchors anchors(dir);
        const Stack s(kId1.toStdString(), "A", "folder");
        QVERIFY(anchors.writeAnchor(s));

        AnchorHealQueue queue([&](const QString &) { return anchors.writeAnchor(s); });
        StackAnchorWatcher watcher(dir, 30);
        QObject::connect(&watcher, &StackAnchorWatcher::anchorsMayHaveChanged, [&] {
            if (!anchors.anchorExists(kId1)) {
                queue.request(kId1);
            }
        });

        QVERIFY(QDir(dir).removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(anchors.anchorExists(kId1), 3000);

        // And again: the recreated dir is watched.
        QVERIFY(QDir(dir).removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(anchors.anchorExists(kId1), 3000);
    }

    void watcherIgnoresTheDataHome() {
        const QString dir = m_root.filePath(QStringLiteral("w4/fluctus/stacks"));
        QVERIFY(QDir().mkpath(dir));
        StackAnchorWatcher watcher(dir, 30);
        QSignalSpy spy(&watcher, &StackAnchorWatcher::anchorsMayHaveChanged);
        QFile unrelated(m_root.filePath(QStringLiteral("w4/recently-used.xbel")));
        QVERIFY(unrelated.open(QIODevice::WriteOnly));
        QTest::qWait(200);
        QCOMPARE(spy.count(), 0);
    }

    void watcherDebouncesBursts() {
        const QString dir = m_root.filePath(QStringLiteral("w3/fluctus/stacks"));
        QVERIFY(QDir().mkpath(dir));
        StackAnchorWatcher watcher(dir, 80);
        QSignalSpy spy(&watcher, &StackAnchorWatcher::anchorsMayHaveChanged);
        for (int i = 0; i < 10; ++i) {
            QFile f(dir + QStringLiteral("/f%1").arg(i));
            QVERIFY(f.open(QIODevice::WriteOnly));
        }
        QTRY_VERIFY_WITH_TIMEOUT(spy.count() >= 1, 3000);
        QTest::qWait(250);
        QVERIFY2(spy.count() <= 2, qPrintable(QString::number(spy.count())));
    }

private:
    QTemporaryDir m_root;
    QString m_dir;
};

QTEST_GUILESS_MAIN(StackAnchorsTest)
#include "test_stack_anchors.moc"
