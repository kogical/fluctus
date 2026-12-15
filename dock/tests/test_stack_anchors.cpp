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

        // Right name, wrong directory (an application dir).
        const QString apps = m_root.filePath(QStringLiteral("applications"));
        const QString elsewhere = apps + QStringLiteral("/fluctus-stack-") + kId1 + QStringLiteral(".desktop");
        write(elsewhere, body + "X-Fluctus-Stack-Id=" + kId1.toUtf8() + "\n");
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(elsewhere)).lookup, Lookup::NotStack);

        // Traversal into a sibling directory, subdirectory, other schemes, other names.
        const QString sibling = m_root.filePath(QStringLiteral("stacks-evil"));
        write(sibling + QStringLiteral("/fluctus-stack-") + kId1 + QStringLiteral(".desktop"), body);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/../stacks-evil/fluctus-stack-")
                                                      + kId1 + QStringLiteral(".desktop"))).lookup,
                 Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/sub/fluctus-stack-") + kId1
                                                      + QStringLiteral(".desktop"))).lookup,
                 Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl(QStringLiteral("applications:firefox.desktop"))).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl(QStringLiteral("https://example.org/") + kId1)).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl()).lookup, Lookup::NotStack);
        QCOMPARE(anchors.classify(QUrl::fromLocalFile(m_dir + QStringLiteral("/firefox.desktop"))).lookup,
                 Lookup::NotStack);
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

        // The parent `fluctus` dir going away too is also recovered.
        QVERIFY(QDir(m_root.filePath(QStringLiteral("w2/fluctus"))).removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(anchors.anchorExists(kId1), 3000);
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
