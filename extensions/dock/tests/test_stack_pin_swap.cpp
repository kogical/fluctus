// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/StackPinSwap.hpp"

#include <QtTest/QtTest>

using namespace Qt::StringLiterals;
using fluctus::core::swapPinsForStack;

namespace {

// Real-looking launcher URLs. T = drop target, D = dragged app, S = the new stack's anchor.
const QString T = u"applications:org.kde.dolphin.desktop"_s;
const QString D = u"applications:firefox.desktop"_s;
const QString S = u"file:///home/dan/.local/share/fluctus/stacks/stack-1.desktop"_s;
const QString A = u"applications:org.kde.konsole.desktop"_s;
const QString B = u"file:///var/lib/flatpak/exports/share/applications/org.gimp.GIMP.desktop"_s;
const QString C = u"applications:systemsettings.desktop"_s;

// A refusal shows up as this one entry, so a refused swap can never compare equal to a real list.
const QString kRefused = u"<refused>"_s;

QStringList swap(const QStringList &launchers, const QString &target, const QString &dragged,
                 const QString &anchor) {
    std::vector<std::string> in;
    for (const QString &entry : launchers) {
        in.push_back(entry.toStdString());
    }
    const auto out = swapPinsForStack(in, target.toStdString(), dragged.toStdString(),
                                      anchor.toStdString());
    if (!out) {
        return {kRefused};
    }
    QStringList result;
    for (const std::string &entry : *out) {
        result << QString::fromStdString(entry);
    }
    return result;
}

// The whole list on one line, so a failure shows every entry, not just two sizes.
// A newline inside an entry (activity prefix) shows as \n; an empty entry shows as "".
QString shown(const QStringList &list) {
    QStringList parts;
    for (const QString &entry : list) {
        QString text = entry;
        text.replace(u'\n', u"\\n"_s);
        parts << (text.isEmpty() ? u"\"\""_s : text);
    }
    return u"["_s + parts.join(u" | "_s) + u"]"_s;
}

QString inActivities(const QString &activities, const QString &url) {
    return u"["_s + activities + u"]\n"_s + url;
}

} // namespace

class StackPinSwapTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void swapsBothPinsForTheAnchor_data() {
        QTest::addColumn<QStringList>("launchers");
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("dragged");
        QTest::addColumn<QStringList>("expected");

        QTest::newRow("dragged after target") << QStringList{A, T, B, D, C} << T << D
                                              << QStringList{A, S, B, C};
        QTest::newRow("dragged before target") << QStringList{A, D, B, T, C} << T << D
                                               << QStringList{A, B, S, C};
        QTest::newRow("neighbours, dragged just before") << QStringList{A, D, T, C} << T << D
                                                         << QStringList{A, S, C};
        QTest::newRow("neighbours, dragged just after") << QStringList{A, T, D, C} << T << D
                                                        << QStringList{A, S, C};
        QTest::newRow("target first, dragged last") << QStringList{T, A, B, D} << T << D
                                                    << QStringList{S, A, B};
        QTest::newRow("dragged first, target last") << QStringList{D, A, B, T} << T << D
                                                    << QStringList{A, B, S};
        QTest::newRow("only the two pins") << QStringList{D, T} << T << D << QStringList{S};
        QTest::newRow("target's activities kept, others untouched")
            << QStringList{inActivities(u"a1"_s, A), inActivities(u"a1,a2"_s, T),
                           inActivities(u"a3"_s, D), B}
            << T << D << QStringList{inActivities(u"a1"_s, A), inActivities(u"a1,a2"_s, S), B};
        QTest::newRow("dragged's activities dropped, global target stays global")
            << QStringList{T, inActivities(u"a3"_s, D), A} << T << D << QStringList{S, A};
        QTest::newRow("'[' without a newline is a plain URL")
            << QStringList{u"[odd"_s, A, D} << u"[odd"_s << D << QStringList{S, A};
    }
    void swapsBothPinsForTheAnchor() {
        QFETCH(QStringList, launchers);
        QFETCH(QString, target);
        QFETCH(QString, dragged);
        QFETCH(QStringList, expected);
        QCOMPARE(shown(swap(launchers, target, dragged, S)), shown(expected));
    }

    void refusesAndChangesNothing_data() {
        QTest::addColumn<QStringList>("launchers");
        QTest::addColumn<QString>("target");
        QTest::addColumn<QString>("dragged");
        QTest::addColumn<QString>("anchor");

        QTest::newRow("empty list") << QStringList{} << T << D << S;
        QTest::newRow("target not pinned") << QStringList{A, D, B} << T << D << S;
        QTest::newRow("dragged not pinned") << QStringList{A, T, B} << T << D << S;
        QTest::newRow("dropped on itself") << QStringList{A, T, B} << T << T << S;
        QTest::newRow("target pinned twice")
            << QStringList{inActivities(u"a1"_s, T), D, inActivities(u"a2"_s, T)} << T << D << S;
        QTest::newRow("dragged pinned twice") << QStringList{D, T, inActivities(u"a2"_s, D)} << T
                                              << D << S;
        QTest::newRow("anchor already pinned")
            << QStringList{T, D, inActivities(u"a1"_s, S)} << T << D << S;
        QTest::newRow("near miss is not a match")
            << QStringList{u"applications:org.kde.dolphin"_s, D} << T << D << S;
        QTest::newRow("empty anchor") << QStringList{T, D} << T << D << QString();
        QTest::newRow("empty target") << QStringList{QString(), D} << QString() << D << S;
        QTest::newRow("empty dragged") << QStringList{T, QString()} << T << QString() << S;
    }
    void refusesAndChangesNothing() {
        QFETCH(QStringList, launchers);
        QFETCH(QString, target);
        QFETCH(QString, dragged);
        QFETCH(QString, anchor);
        QCOMPARE(shown(swap(launchers, target, dragged, anchor)), shown(QStringList{kRefused}));
    }
};

QTEST_APPLESS_MAIN(StackPinSwapTest)
#include "test_stack_pin_swap.moc"
