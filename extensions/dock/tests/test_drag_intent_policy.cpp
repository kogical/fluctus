// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "core/DragIntentPolicy.hpp"

#include <QtTest/QtTest>

#include <cstdint>

using fluctus::core::DragIntent;
using fluctus::core::DragIntentInput;
using fluctus::core::DragIntentParams;
using fluctus::core::DragIntentPolicy;

namespace fluctus::core {

// Print intents by name in QCOMPARE failures ("Reorder" instead of "0").
// QtTest finds this overload through argument-dependent lookup.
inline char *toString(const DragIntent &intent)
{
    switch (intent) {
    case DragIntent::Reorder:
        return qstrdup("Reorder");
    case DragIntent::Wait:
        return qstrdup("Wait");
    case DragIntent::Arming:
        return qstrdup("Arming");
    case DragIntent::Ready:
        return qstrdup("Ready");
    }
    return qstrdup("DragIntent(unknown)");
}

} // namespace fluctus::core

namespace {

constexpr double kCenterZone = 0.4;
constexpr double kExitZone = 0.5;
constexpr int kDwellMs = 350;

DragIntentParams enabledParams()
{
    DragIntentParams params;
    params.enabled = true;
    return params;
}

DragIntentInput appInput(const std::string &targetId, double offset, std::int64_t nowMs)
{
    DragIntentInput input;
    input.targetKind = DragIntentInput::TargetKind::App;
    input.targetId = targetId;
    input.pointerOffset = offset;
    // Default: approaching from the higher-index side, so negative offsets
    // are the near side. Tests that need the other side set this explicitly.
    input.approachesFromLowerIndex = false;
    input.nowMs = nowMs;
    return input;
}

} // namespace

class DragIntentPolicyTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void disabledAlwaysReorders()
    {
        // Disabled is byte-for-byte today's behaviour: every App update,
        // wherever the pointer is, gives Reorder.
        DragIntentPolicy policy;
        const DragIntentParams params; // enabled defaults to false
        for (double offset : {-0.5, -0.21, 0.0, 0.21, 0.5}) {
            QCOMPARE(policy.update(params, appInput("firefox", offset, 0)),
                     DragIntent::Reorder);
        }
    }

    void neverArmsOnStackSelfOrNone()
    {
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        for (auto kind : {DragIntentInput::TargetKind::Stack,
                          DragIntentInput::TargetKind::Self,
                          DragIntentInput::TargetKind::None}) {
            DragIntentInput input = appInput("firefox", 0.0, 0);
            input.targetKind = kind;
            QCOMPARE(policy.update(params, input), DragIntent::Reorder);
        }
    }

    void nearSideOutsideCentreZoneWaits()
    {
        // Default approach (from the higher-index side): positive offsets are
        // near; beyond the centre zone they wait.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.45, 0)), DragIntent::Wait);
        QCOMPARE(policy.update(params, appInput("firefox", 0.21, 10)), DragIntent::Wait);
    }

    void farSideOutsideCentreZoneReorders()
    {
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        // Negative offsets are the far side: reorder.
        QCOMPARE(policy.update(params, appInput("firefox", -0.21, 0)), DragIntent::Reorder);
        QCOMPARE(policy.update(params, appInput("firefox", -0.5, 10)), DragIntent::Reorder);
    }

    void centreZoneArmsThenReadies()
    {
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        // |offset| <= centerZone/2 = 0.2 is inside the centre zone.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.1, 100)), DragIntent::Arming);
        // Dwell not done yet at 349 ms.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 349)), DragIntent::Arming);
        // Done at exactly dwellMs.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 350)), DragIntent::Ready);
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 1000)), DragIntent::Ready);
    }

    void dwellResetsOnTargetChange()
    {
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        // Same target keeps the dwell running.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 349)), DragIntent::Arming);
        // A different target restarts from zero, even mid-dwell.
        QCOMPARE(policy.update(params, appInput("dolphin", 0.0, 350)), DragIntent::Wait);
        QCOMPARE(policy.update(params, appInput("dolphin", 0.0, 400)), DragIntent::Arming);
        // The old target's elapsed time must not leak into the new one.
        QCOMPARE(policy.update(params, appInput("dolphin", 0.0, 749)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("dolphin", 0.0, 750)), DragIntent::Ready);
    }

    void noFlickerBetweenCentreAndExitZone()
    {
        // Once armed inside the centre zone, staying anywhere inside exitZone
        // (even outside the centre zone) keeps Arming/Ready; only leaving
        // exitZone drops it.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        // Inside the centre zone (|offset| <= 0.2) but past the first sample:
        // still Arming while the dwell runs.
        QCOMPARE(policy.update(params, appInput("firefox", 0.15, 10)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.05, 20)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 360)), DragIntent::Ready);
        // Leaving exitZone drops the intent; re-entry restarts the dwell.
        QCOMPARE(policy.update(params, appInput("firefox", 0.55, 370)), DragIntent::Wait);
        QCOMPARE(policy.update(params, appInput("firefox", 0.1, 380)), DragIntent::Arming);
    }

    void leavingTargetResetsDwell()
    {
        // Moving to a non-App target (e.g. the dock background) clears state.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        DragIntentInput none = appInput("", 0.0, 10);
        none.targetKind = DragIntentInput::TargetKind::None;
        QCOMPARE(policy.update(params, none), DragIntent::Reorder);
        // Back on an app: dwell starts over, not resumed.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 20)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 369)), DragIntent::Arming);
    }

    void resetClearsEverything()
    {
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        policy.reset();
        // After reset the same pointer position re-arms from scratch.
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 10)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 359)), DragIntent::Arming);
    }

    void invalidParamsAreClamped()
    {
        // exitZone < centerZone is clamped up to centerZone: the pointer can
        // never be inside the centre zone but outside the exit zone.
        DragIntentPolicy policy;
        DragIntentParams params = enabledParams();
        params.centerZone = 0.4;
        params.exitZone = 0.1;
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        // exitZone clamped up to centerZone (boundary 0.2): 0.15 is inside
        // the centre zone, so the dwell keeps running even though the raw
        // exitZone would have dropped it.
        QCOMPARE(policy.update(params, appInput("firefox", 0.15, 10)), DragIntent::Arming);
        // Beyond the clamped exit zone (boundary 0.2), the intent drops.
        QCOMPARE(policy.update(params, appInput("firefox", 0.45, 20)), DragIntent::Wait);

        // Negative dwellMs is clamped to 0: a zero dwell is done the moment the
        // pointer enters the centre zone, so the very first update is Ready.
        // (Reviewer: corrected from Arming-then-Ready.)
        DragIntentPolicy policy2;
        params = enabledParams();
        params.dwellMs = -100;
        QCOMPARE(policy2.update(params, appInput("firefox", 0.0, 0)), DragIntent::Ready);
        QCOMPARE(policy2.update(params, appInput("firefox", 0.0, 1)), DragIntent::Ready);
    }

    void approachFromHigherIndexSide()
    {
        // Approaching from the upper-index side flips which half is "near".
        DragIntentPolicy policy;
        DragIntentParams params = enabledParams();
        DragIntentInput input = appInput("firefox", 0.45, 0);
        input.approachesFromLowerIndex = false;
        QCOMPARE(policy.update(params, input), DragIntent::Wait);
        input.pointerOffset = 0.1;
        QCOMPARE(policy.update(params, input), DragIntent::Arming);
        input.pointerOffset = -0.3;
        QCOMPARE(policy.update(params, input), DragIntent::Reorder);
    }

    // ---- Reviewer-written tests (Dan + Claude). The policy must make these
    // pass; do not edit them to match the code. ----

    void approachFromLowerIndexSide()
    {
        // Approaching from the lower-index side: negative offsets are near.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        DragIntentInput input = appInput("firefox", -0.45, 0);
        input.approachesFromLowerIndex = true;
        QCOMPARE(policy.update(params, input), DragIntent::Wait);
        input.pointerOffset = 0.45;
        input.nowMs = 10;
        QCOMPARE(policy.update(params, input), DragIntent::Reorder);
    }

    void wholeCentreZoneArmsFromEitherDirection()
    {
        // The centre zone is the drop target as a whole: dead centre and the
        // far half of the zone must arm too, from both directions.
        const DragIntentParams params = enabledParams();
        for (bool fromLower : {true, false}) {
            for (double offset : {-0.1, 0.0, 0.1}) {
                DragIntentPolicy policy;
                DragIntentInput input = appInput("firefox", offset, 0);
                input.approachesFromLowerIndex = fromLower;
                QCOMPARE(policy.update(params, input), DragIntent::Arming);
            }
        }
    }

    void wobbleAcrossCentreStaysArmed()
    {
        // A hand resting on the target drifts across the centre line; that
        // must not reset the dwell or fall back to Reorder.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.05, 0)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", -0.05, 10)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", -0.1, 360)), DragIntent::Ready);
    }

    void exitBandKeepsArmingOnBothSides()
    {
        // Between centerZone/2 (0.2) and exitZone/2 (0.25) an armed policy
        // stays armed on either side; leaving it on the far side reorders.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", 0.22, 10)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", -0.22, 20)), DragIntent::Arming);
        QCOMPARE(policy.update(params, appInput("firefox", -0.3, 30)), DragIntent::Reorder);
    }

    void exitBandDoesNotArmOnItsOwn()
    {
        // The band only holds an existing arm; entering it unarmed waits.
        DragIntentPolicy policy;
        const DragIntentParams params = enabledParams();
        QCOMPARE(policy.update(params, appInput("firefox", 0.22, 0)), DragIntent::Wait);
    }

    void zeroDwellIsReadyImmediately()
    {
        DragIntentPolicy policy;
        DragIntentParams params = enabledParams();
        params.dwellMs = 0;
        QCOMPARE(policy.update(params, appInput("firefox", 0.0, 0)), DragIntent::Ready);
    }
};

QTEST_GUILESS_MAIN(DragIntentPolicyTest)
#include "test_drag_intent_policy.moc"
