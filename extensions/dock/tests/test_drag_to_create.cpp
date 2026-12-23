// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

// Drag-to-create (#42): the decisions in package/contents/ui/DragToCreate.mjs, run in a plain
// QJSEngine (no Plasma, no QML items). The module path comes from CMake.

#include <QJSEngine>
#include <QJSValue>
#include <QVariantMap>
#include <QtTest/QtTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;

namespace {

// A valid target: every row below changes one field of it.
QVariantMap validTarget() {
    return {{u"enabled"_s, true},      {u"onStack"_s, false},     {u"draggedIsStack"_s, false},
            {u"draggedIsPinned"_s, true}, {u"hasSlotItem"_s, true}, {u"slotIsSelf"_s, false},
            {u"slotIsPinned"_s, true}, {u"slotIsStack"_s, false}, {u"offset"_s, 0.0}};
}

QVariantMap release(bool hasAppTarget, int appIntent, bool draggedOutside, bool hasStackCandidate,
                    bool draggedIsPinned, bool movedDuringDrag) {
    return {{u"hasAppTarget"_s, hasAppTarget},
            {u"appIntent"_s, appIntent},
            {u"draggedOutside"_s, draggedOutside},
            {u"hasStackCandidate"_s, hasStackCandidate},
            {u"draggedIsPinned"_s, draggedIsPinned},
            {u"movedDuringDrag"_s, movedDuringDrag}};
}

QString describe(const QVariantMap &map) {
    QStringList parts;
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        parts.append(it.key() + u'=' + it.value().toString());
    }
    return u'{' + parts.join(u", "_s) + u'}';
}

} // namespace

class DragToCreateTest : public QObject {
    Q_OBJECT

private:
    QJSEngine m_engine;
    QJSValue m_module;

    QJSValue call(const QString &name, const QJSValueList &args) {
        QJSValue function = m_module.property(name);
        if (!function.isCallable()) {
            qFatal("DragToCreate.mjs does not export a function named %s", qPrintable(name));
        }
        QJSValue result = function.call(args);
        if (result.isError()) {
            qFatal("%s threw: %s", qPrintable(name), qPrintable(result.toString()));
        }
        return result;
    }

private Q_SLOTS:
    void initTestCase() {
        m_module = m_engine.importModule(QStringLiteral(FLUCTUS_DRAG_TO_CREATE_MJS));
        QVERIFY2(!m_module.isError(), qPrintable(m_module.toString()));
    }

    void intentValues() {
        const QJSValue intent = m_module.property(u"Intent"_s);
        QCOMPARE(intent.property(u"Reorder"_s).toInt(), 0);
        QCOMPARE(intent.property(u"Wait"_s).toInt(), 1);
        QCOMPARE(intent.property(u"Arming"_s).toInt(), 2);
        QCOMPARE(intent.property(u"Ready"_s).toInt(), 3);
    }

    void isAppTarget_data() {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<bool>("expected");
        QTest::newRow("valid target") << QString() << QVariant() << true;
        QTest::newRow("setting off") << u"enabled"_s << QVariant(false) << false;
        QTest::newRow("over a stack") << u"onStack"_s << QVariant(true) << false;
        QTest::newRow("dragging a stack") << u"draggedIsStack"_s << QVariant(true) << false;
        QTest::newRow("dragged not pinned") << u"draggedIsPinned"_s << QVariant(false) << false;
        QTest::newRow("no tile in the slot") << u"hasSlotItem"_s << QVariant(false) << false;
        QTest::newRow("own slot") << u"slotIsSelf"_s << QVariant(true) << false;
        QTest::newRow("target running, not pinned") << u"slotIsPinned"_s << QVariant(false) << false;
        QTest::newRow("target is a stack") << u"slotIsStack"_s << QVariant(true) << false;
        QTest::newRow("off the slot (NaN)")
            << u"offset"_s << QVariant(std::numeric_limits<double>::quiet_NaN()) << false;
        QTest::newRow("infinite offset")
            << u"offset"_s << QVariant(std::numeric_limits<double>::infinity()) << false;
        QTest::newRow("lower edge -0.5") << u"offset"_s << QVariant(-0.5) << true;
        QTest::newRow("higher edge 0.5") << u"offset"_s << QVariant(0.5) << true;
        QTest::newRow("near centre 0.1") << u"offset"_s << QVariant(0.1) << true;
    }
    void isAppTarget() {
        QFETCH(QString, field);
        QFETCH(QVariant, value);
        QFETCH(bool, expected);
        QVariantMap target = validTarget();
        if (!field.isEmpty()) {
            target.insert(field, value);
        }
        const bool actual = call(u"isAppTarget"_s, {m_engine.toScriptValue(target)}).toBool();
        QVERIFY2(actual == expected, qPrintable(u"input "_s + describe(target) + u" Actual: "_s
                                                + QVariant(actual).toString() + u" Expected: "_s
                                                + QVariant(expected).toString()));
    }

    void approachesFromLower_data() {
        QTest::addColumn<int>("dragged");
        QTest::addColumn<int>("slot");
        QTest::addColumn<bool>("expected");
        QTest::newRow("from above (2 -> 5)") << 2 << 5 << true;
        QTest::newRow("from below (5 -> 2)") << 5 << 2 << false;
        QTest::newRow("neighbour (3 -> 4)") << 3 << 4 << true;
        QTest::newRow("same slot") << 3 << 3 << false;
        QTest::newRow("from row 0") << 0 << 1 << true;
    }
    void approachesFromLower() {
        QFETCH(int, dragged);
        QFETCH(int, slot);
        QFETCH(bool, expected);
        QCOMPARE(call(u"approachesFromLower"_s, {dragged, slot}).toBool(), expected);
    }

    void holdsTilesAndTick_data() {
        QTest::addColumn<int>("intent");
        QTest::addColumn<bool>("holds");
        QTest::addColumn<bool>("tick");
        QTest::newRow("reorder") << 0 << false << false;
        QTest::newRow("wait") << 1 << true << true;
        QTest::newRow("arming") << 2 << true << true;
        QTest::newRow("ready") << 3 << true << false;
        QTest::newRow("unknown 4") << 4 << false << false;
        QTest::newRow("unknown -1") << -1 << false << false;
    }
    void holdsTilesAndTick() {
        QFETCH(int, intent);
        QFETCH(bool, holds);
        QFETCH(bool, tick);
        QCOMPARE(call(u"holdsTiles"_s, {intent}).toBool(), holds);
        QCOMPARE(call(u"needsTick"_s, {intent}).toBool(), tick);
    }

    void releaseAction_data() {
        QTest::addColumn<QVariantMap>("input");
        QTest::addColumn<QString>("expected");
        // release(hasAppTarget, appIntent, draggedOutside, hasStackCandidate, draggedIsPinned, moved)
        QTest::newRow("ready on an app") << release(true, 3, false, false, true, true) << u"create"_s;
        QTest::newRow("ready, not moved") << release(true, 3, false, false, true, false) << u"create"_s;
        // Released on an app before ready: the reorder the held tiles skipped is finished, moved or not.
        QTest::newRow("arming on an app, moved") << release(true, 2, false, false, true, true) << u"settle"_s;
        QTest::newRow("arming on an app, not moved") << release(true, 2, false, false, true, false) << u"settle"_s;
        QTest::newRow("waiting on an app, moved") << release(true, 1, false, false, true, true) << u"settle"_s;
        QTest::newRow("waiting on an app, not moved") << release(true, 1, false, false, true, false) << u"settle"_s;
        QTest::newRow("waiting, then dragged off") << release(true, 1, true, false, true, true) << u"unpin"_s;
        QTest::newRow("reorder answer on an app") << release(true, 0, false, false, true, true) << u"sync"_s;
        QTest::newRow("ready but no target") << release(false, 3, false, false, true, false) << u"none"_s;
        QTest::newRow("ready, then dragged off") << release(true, 3, true, false, true, true) << u"unpin"_s;
        QTest::newRow("on a stack") << release(false, 0, false, true, true, true) << u"stack"_s;
        QTest::newRow("on a stack, unpinned app") << release(false, 0, false, true, false, false) << u"stack"_s;
        QTest::newRow("stack, then dragged off") << release(false, 0, true, true, true, false) << u"unpin"_s;
        QTest::newRow("dragged off, pinned") << release(false, 0, true, false, true, false) << u"unpin"_s;
        QTest::newRow("dragged off, unpinned, moved") << release(false, 0, true, false, false, true) << u"sync"_s;
        QTest::newRow("dragged off, unpinned, still") << release(false, 0, true, false, false, false) << u"none"_s;
        QTest::newRow("plain reorder") << release(false, 0, false, false, true, true) << u"sync"_s;
        QTest::newRow("click-like drag") << release(false, 0, false, false, true, false) << u"none"_s;
    }
    void releaseAction() {
        QFETCH(QVariantMap, input);
        QFETCH(QString, expected);
        const QString actual = call(u"releaseAction"_s, {m_engine.toScriptValue(input)}).toString();
        QVERIFY2(actual == expected, qPrintable(u"input "_s + describe(input) + u" Actual: "_s + actual
                                                + u" Expected: "_s + expected));
    }

    void undoMoveTarget_data() {
        QTest::addColumn<int>("current");
        QTest::addColumn<int>("origin");
        QTest::addColumn<int>("count");
        QTest::addColumn<bool>("moved");
        QTest::addColumn<int>("expected");
        QTest::newRow("not moved") << 5 << 2 << 8 << false << -1;
        QTest::newRow("moved back already") << 2 << 2 << 8 << true << -1;
        QTest::newRow("moved down") << 5 << 2 << 8 << true << 2;
        QTest::newRow("moved up") << 1 << 6 << 8 << true << 6;
        QTest::newRow("origin below 0") << 3 << -1 << 8 << true << 0;
        QTest::newRow("origin past the end") << 3 << 9 << 8 << true << 7;
        QTest::newRow("origin past the end, already last") << 7 << 9 << 8 << true << -1;
        QTest::newRow("no row") << -1 << 2 << 8 << true << -1;
        QTest::newRow("empty model") << 0 << 2 << 0 << true << -1;
    }
    void undoMoveTarget() {
        QFETCH(int, current);
        QFETCH(int, origin);
        QFETCH(int, count);
        QFETCH(bool, moved);
        QFETCH(int, expected);
        QCOMPARE(call(u"undoMoveTarget"_s, {current, origin, count, moved}).toInt(), expected);
    }

    void crossFade_data() {
        QTest::addColumn<double>("breath");
        QTest::addColumn<bool>("animate");
        QTest::addColumn<double>("stack");
        QTest::addColumn<double>("icon");
        QTest::newRow("at rest") << 1.0 << true << 0.35 << 0.95;
        QTest::newRow("top of the breath") << 1.055 << true << 0.95 << 0.30;
        QTest::newRow("half way") << 1.0275 << true << 0.65 << 0.625;
        QTest::newRow("below rest clamps") << 0.9 << true << 0.35 << 0.95;
        QTest::newRow("above the top clamps") << 1.2 << true << 0.95 << 0.30;
        QTest::newRow("NaN is rest") << std::numeric_limits<double>::quiet_NaN() << true << 0.35 << 0.95;
        QTest::newRow("no animation, at rest") << 1.0 << false << 0.75 << 0.35;
        QTest::newRow("no animation, mid breath") << 1.03 << false << 0.75 << 0.35;
    }
    void crossFade() {
        QFETCH(double, breath);
        QFETCH(bool, animate);
        QFETCH(double, stack);
        QFETCH(double, icon);
        const QJSValue result = call(u"crossFade"_s, {breath, animate});
        const double actualStack = result.property(u"stack"_s).toNumber();
        const double actualIcon = result.property(u"icon"_s).toNumber();
        QVERIFY2(std::abs(actualStack - stack) < 1e-9 && std::abs(actualIcon - icon) < 1e-9,
                 qPrintable(u"breath %1 animate %2 Actual: stack %3 icon %4 Expected: stack %5 icon %6"_s
                                .arg(breath)
                                .arg(animate ? u"true"_s : u"false"_s)
                                .arg(actualStack)
                                .arg(actualIcon)
                                .arg(stack)
                                .arg(icon)));
    }

    void dimOpacity() {
        const double value = m_module.property(u"DimOpacity"_s).toNumber();
        QVERIFY2(std::abs(value - 0.45) < 1e-9, qPrintable(u"Actual: %1 Expected: 0.45"_s.arg(value)));
    }

    void dimsDuringDrag_data() {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<bool>("expected");
        // The base row is an invalid tile (a running app that is not pinned) during a valid drag.
        QTest::newRow("running app dims") << QString() << QVariant() << true;
        QTest::newRow("setting off") << u"enabled"_s << QVariant(false) << false;
        QTest::newRow("no drag") << u"dragging"_s << QVariant(false) << false;
        QTest::newRow("dragged app cannot make a stack") << u"draggedIsValidPin"_s << QVariant(false) << false;
        QTest::newRow("the dragged tile itself") << u"isSelf"_s << QVariant(true) << false;
        QTest::newRow("a stack takes drops") << u"isStack"_s << QVariant(true) << false;
        QTest::newRow("a valid pin") << u"isValidPin"_s << QVariant(true) << false;
    }
    void dimsDuringDrag() {
        QFETCH(QString, field);
        QFETCH(QVariant, value);
        QFETCH(bool, expected);
        QVariantMap input{{u"enabled"_s, true},   {u"dragging"_s, true}, {u"draggedIsValidPin"_s, true},
                          {u"isSelf"_s, false},   {u"isStack"_s, false}, {u"isValidPin"_s, false}};
        if (!field.isEmpty()) {
            input.insert(field, value);
        }
        const bool actual = call(u"dimsDuringDrag"_s, {m_engine.toScriptValue(input)}).toBool();
        QVERIFY2(actual == expected, qPrintable(u"input "_s + describe(input) + u" Actual: "_s
                                                + QVariant(actual).toString() + u" Expected: "_s
                                                + QVariant(expected).toString()));
    }

    void pulseScale_data() {
        QTest::addColumn<double>("breath");
        QTest::addColumn<double>("expected");
        QTest::newRow("at rest") << 1.0 << 1.0;
        QTest::newRow("mid breath") << 1.03 << 1.03;
        QTest::newRow("top of the breath") << 1.055 << 1.055;
        QTest::newRow("below rest clamps") << 0.8 << 1.0;
        QTest::newRow("above the top clamps") << 1.3 << 1.055;
        QTest::newRow("NaN is rest") << std::numeric_limits<double>::quiet_NaN() << 1.0;
        QTest::newRow("infinity is rest") << std::numeric_limits<double>::infinity() << 1.0;
    }
    void pulseScale() {
        QFETCH(double, breath);
        QFETCH(double, expected);
        const double actual = call(u"pulseScale"_s, {breath}).toNumber();
        QVERIFY2(std::abs(actual - expected) < 1e-9,
                 qPrintable(u"breath %1 Actual: %2 Expected: %3"_s.arg(breath).arg(actual).arg(expected)));
    }
};

QTEST_GUILESS_MAIN(DragToCreateTest)
#include "test_drag_to_create.moc"
