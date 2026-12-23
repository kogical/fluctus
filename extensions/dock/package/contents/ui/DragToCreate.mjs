// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

// Drag-to-create (#42): the decisions of a pin drag over the dock, as plain functions of plain
// values, so they are tested without Plasma (tests/test_drag_to_create.cpp). TaskDelegate.qml
// calls them; they never touch a QML item, the model or the config.

/// FluctusApplet::dragIntentUpdate's answers.
export const Intent = Object.freeze({ Reorder: 0, Wait: 1, Arming: 2, Ready: 3 });

/// Whether the tile under the pointer is a drag-to-create target. `t` holds: enabled (the
/// stackDragToCreate setting), onStack, draggedIsStack, draggedIsPinned, hasSlotItem, slotIsSelf,
/// slotIsPinned, slotIsStack (booleans) and offset (restingSlotOffset: a number, NaN off a slot).
export function isAppTarget(t) {
    if (!t.enabled || t.onStack || t.draggedIsStack || !t.draggedIsPinned) {
        return false;
    }
    if (!t.hasSlotItem || t.slotIsSelf || !t.slotIsPinned || t.slotIsStack) {
        return false;
    }
    return Number.isFinite(t.offset);
}

/// Whether the dragged tile comes from the lower-index side of the target's slot.
export function approachesFromLower(draggedIndex, targetSlot) {
    return draggedIndex < targetSlot;
}

/// Whether the tiles hold still (no live reorder) for this policy answer: wait, arming or ready.
export function holdsTiles(intent) {
    return intent === Intent.Wait || intent === Intent.Arming || intent === Intent.Ready;
}

/// Whether the policy must be asked again while the pointer rests: wait or arming.
export function needsTick(intent) {
    return intent === Intent.Wait || intent === Intent.Arming;
}

/// What a release does. `r` holds: hasAppTarget, appIntent, draggedOutside, hasStackCandidate,
/// draggedIsPinned, movedDuringDrag. Returns "create" (make a stack of the two apps), "stack"
/// (drop into the stack tile), "settle" (released on an app before its stack was ready: finish
/// the reorder the held tiles skipped, then save it), "unpin", "sync" (save the live reorder) or
/// "none".
export function releaseAction(r) {
    if (r.hasAppTarget && !r.draggedOutside && r.appIntent === Intent.Ready) {
        return "create";
    }
    if (!r.draggedOutside && r.hasStackCandidate) {
        return "stack";
    }
    if (r.hasAppTarget && !r.draggedOutside && holdsTiles(r.appIntent)) {
        return "settle";
    }
    if (r.draggedOutside && r.draggedIsPinned) {
        return "unpin";
    }
    return r.movedDuringDrag ? "sync" : "none";
}

/// The row to move the dragged tile back to after a live reorder, or -1 for no move.
export function undoMoveTarget(currentIndex, originIndex, count, moved) {
    if (!moved || currentIndex < 0 || count <= 0) {
        return -1;
    }
    const target = Math.min(Math.max(originIndex, 0), count - 1);
    return target === currentIndex ? -1 : target;
}

/// The size of one StackTile cell, as a fraction of the tile.
export const PreviewCell = 0.875 * 0.42;
/// The point that stays put when the whole icon shrinks into the first cell: that cell starts at
/// (1 - 2 * PreviewCell) / 2.
export const PreviewIconOrigin = (0.5 - PreviewCell) / (1 - PreviewCell);

/// How the target's own icon turns into the first app of the stack preview, for `reveal` from 0
/// (plain icon) to 1 (full preview). The icon shrinks about `iconOrigin` (a fraction of its size)
/// into the first cell of StackTile's 2 x 2 grid and is replaced by that cell's icon near the end,
/// while the stack fades in around it.
export function previewMotion(reveal) {
    const progress = Number.isFinite(reveal) ? Math.min(Math.max(reveal, 0), 1) : 0;
    return {
        stackOpacity: progress,
        iconOpacity: 1 - Math.max(0, (progress - 0.6) / 0.4),
        iconScale: 1 - (1 - PreviewCell) * progress
    };
}

/// Opacity of a tile that cannot take the drag in progress (see dimsDuringDrag).
export const DimOpacity = 0.45;

/// Whether a tile dims while a pin is dragged. `d` holds: enabled (the stackDragToCreate
/// setting), dragging (a pin drag is in progress), draggedIsValidPin (the dragged app is pinned
/// exactly once, so it can make a stack), isSelf (this is the dragged tile), isStack and
/// isValidPin (this tile's app is pinned exactly once, so it can take the drag). Stacks, the
/// dragged tile and valid pins never dim; nothing dims when the dragged app cannot make a stack.
export function dimsDuringDrag(d) {
    if (!d.enabled || !d.dragging || !d.draggedIsValidPin) {
        return false;
    }
    return !d.isSelf && !d.isStack && !d.isValidPin;
}
