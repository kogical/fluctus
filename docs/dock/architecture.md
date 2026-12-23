# Dock architecture

Verified: 2026-12-23 · Covers: `extensions/dock/src`, `extensions/dock/package/contents/ui/main.qml`, `extensions/dock/package/contents/ui/TaskDelegate.qml`, `extensions/dock/package/contents/ui/TaskGroupWindows.qml`, `extensions/dock/CMakeLists.txt`, `extensions/dock/tests`

How Fluctus Dock is split into layers, who owns the delegates, and the rules that keep the animation smooth.

## Layers

| Layer | Path | What it holds |
| --- | --- | --- |
| Core (`fluctus_core`) | `extensions/dock/src/core/` | Pure C++23 physics and layout: `DockPhysicsEngine`, `MagnificationCurves`, `DampedSpring`, `BouncePhysics`, `AxisGeometry`; plus the `Stack` and `StackOptions` types and the `StackStore` interface; `DragIntentPolicy` (whether a drag over an app tile reorders, waits or arms a new stack), `StackPinSwap` (the launcher list after drag-to-create) and `PinEntry` (the stored pin behind a tile). No Qt Quick or KDE; tested headless by `test_dock_physics`, `test_stacks`, `test_drag_intent_policy`, `test_stack_pin_swap` and `test_pin_entry`. |
| Qt Quick (`fluctus_quick`) | `extensions/dock/src/quick/` | `DockLayoutItem` (owns delegates, feeds the engine), `DockAnimationDriver` (the frame clock), `BlurRegionController` (KWindowEffects blur and contrast), `DockIconItem` (Lanczos-resampled icons at exact physical size), and the stack models: `StackListModel`, `StackAppsModel`, `StackEditor`, `StackDropPolicy`, `AppPickerModel`. Tested by `test_dock_layout_item` and the `test_stack_*` / `test_app_picker_model` tests. |
| Storage (`fluctus_stacks_io`) | `extensions/dock/src/storage/` | Stack persistence on Qt Core and KF6 Config only: `JsonStackStore`, `ConfigEntry`, `StackAnchors`, `StackAnchorWatcher`, `AnchorHealQueue`. |
| Backend | `extensions/dock/src/backend/` | `FluctusApplet` (the `Plasma::Applet`: panel window, opacity, glass detection, Meta state), `TaskBackend` (jump lists, places, recent documents), `SmartLauncherBackend` (badges, progress, urgency over D-Bus, one per process), `ShortcutManager` (Meta+1…9, one per process), `MprisTypes.hpp` (exposes `libs/mpris` to QML as `MprisModel` and `MprisPlayer`). |
| QML | `extensions/dock/package/contents/ui/` | A thin shell: `main.qml` (TasksModel, one passive `HoverHandler`, `DropArea`), `TaskDelegate.qml`, menus, tooltips, the group dialog and the `Config*.qml` pages. |

## Who owns what

- `DockLayoutItem` takes `model` and `delegate` and creates each delegate itself (`beginCreate`, initial properties, `completeCreate`), tracking rows by `QPersistentModelIndex`. A removed row becomes a ghost slot whose weight springs to zero before the item is deleted; a task that comes back revives its ghost.
- It positions delegates with `setPosition()`, `setScale()` and `setOpacity()` only. All delegates share one fixed logical size (`delegateLogicalSize()`), taken from the settled layout and changed only on structural events: config, container size, or a task added or removed while a full dock refits its icons. `configChanged` fires when the settled icon size (`effectiveBaseIconSize`) changes, so QML never keeps a stale size.
- `implicitWidth`/`implicitHeight` include the maximum magnification slack and change only with task count, config or container geometry, so the Wayland panel surface never resizes while you hover.
- `DockAnimationDriver` is a `QAbstractAnimation` on the GUI thread. It starts on hover, bounce or model change and stops as soon as `DockPhysicsEngine::isSettled()` is true, so the idle dock uses no CPU.
- In edit mode (`editModeFrozen`) magnification is off and the layout length frozen.

## Hard rules

1. Never bind `x`, `y`, `width`, `height` or `scale` in `TaskDelegate.qml`; `DockLayoutItem` drives them from C++.
2. Never replace `DockLayoutItem`'s delegate management with a `Repeater`; it breaks removal animations and ordering after `rowsMoved`.
3. Never call `setSize()` per frame.
4. Never mutate a `QQuickItem` from `QQuickWindow::beforeSynchronizing` (render thread).
5. Update implicit size only on structural changes, never on hover frames.
6. Compute drop positions with `DockLayoutItem::restingInsertionIndex(x, y)`, in resting coordinates, so reordering under magnification doesn't flip between neighbouring slots.
7. Never keep a TasksModel `QModelIndex` in QML across model changes. Rebuild it from the row with `tasksModel.makeModelIndex(row[, child])` when you use it, and read a group's windows through `TaskGroupWindows.qml`, never a `DelegateModel` rooted at a stored index.
8. Never clobber Plasma's own panel blur and contrast; see [plasma-panel.md](plasma-panel.md).

## Input

- The passive `HoverHandler` on the container gets pointer moves even over delegates. During drag and drop Wayland sends no hover events, so `DropArea.onPositionChanged` feeds the same entry point.
- Layout direction is one sign along the main axis, from `LayoutMirroring.enabled` and the `reverseMode` setting (`reversePrimary`); nothing is rotated. `AxisGeometry` maps the four screen edges to a main axis, a cross axis and a growth direction away from the edge.

## Stacks

A stack is a named, ordered group of apps shown as one tile among the pins. Clicking the tile (or its name tooltip) opens a grid of its apps, grown out of the tooltip (`TaskToolTipDialog.qml`, `StackGrid.qml`); the tile never launches anything itself.

- Storage: stacks belong to a dock, like its pins: a JSON array in the applet's `stacks` config entry, next to `launchers`. Only C++ reads and writes it (`JsonStackStore`), so it has no `cfg_` binding. Saving keeps unknown JSON keys, `remove(id)` is the only way to delete a stack (unpinning never does), and saves refuse to overwrite a value that isn't a valid JSON array.
- One write path: the applet owns one `StackListModel`. Every change (settings page, a drop on a tile, "Remove from Stack") goes through `StackEditor`, which addresses stacks and apps by id, saves the whole model and undoes the change when the save fails.
- Options: the dock-wide stack settings are the `stack*` entries in `main.xml`. Each stack can override any of them in its own `options` object (`core::StackOptions`, where -1 means "use the default").
- Anchors: each stack is pinned as an ordinary file launcher pointing at `~/.local/share/fluctus-dock/stacks/fluctus-stack-<uuid>.desktop` (`NoDisplay=true`, `X-Fluctus-Stack-Id`), so TasksModel handles ordering, persistence and drag reordering. A launcher is a stack when its file name and `X-Fluctus-Stack-Id` agree. Anchors are a cache shared by every dock: a dock only writes those of stacks it owns and recreates missing ones at startup and when the folder changes (`StackAnchorWatcher`, `AnchorHealQueue`).
- Tile order on the dock is the anchors' order in `launchers`; the order in `stacks` is only the settings-page order.
- Copied panels: at startup, before TasksModel reads the list, a pin whose anchor path comes from another home directory is pointed at the local anchor, keeping its position. It is the only direct write of `launchers`.
- Foreign stacks: a stack pin whose id isn't in this dock's config stays pinned but inert: never opened, healed, adopted or deleted, so two docks never share one stack.
- Drops: `StackDropPolicy` decides every drop onto a tile. It accepts app ids and `.desktop` files in application folders and prefers Copy or Link; Move is accepted only from read-only system app folders, so a source told "moved" never deletes a user file. An app may be in several stacks, but only once in each.
- Drag-to-create (off by default): resting a dragged pin on the middle of another pinned app makes a stack of both in the target's place and opens the rename window. `TaskDelegate.qml` asks `dragIntentUpdate` on a timer while the pointer rests, because the policy only advances when asked. `createStackFromDrag` in `main.qml` runs through `Qt.callLater` because removing the dragged pin destroys its delegate; it checks the swap with a probe anchor before creating, so a refusal leaves no stack, and pins the stack one launcher at a time through TasksModel, because writing the whole list would reorder the dock around running apps. The preview fades in once and out once, and on a drop `DockLayoutItem::handOverTile` reuses the target's tile for the stack, so the preview becomes it in place. The decisions are plain functions in `DragToCreate.mjs`, tested through `QJSEngine` by `test_drag_to_create`. Pins are matched by the URL they resolve to, like TasksModel does (`core/PinEntry`), so a `preferred://browser` pin can make a stack too. A pin of the dragged app on other activities goes too.
- Sizing: `StackTile.qml` gets the same box as a regular icon at rest and the zoom icon's box while magnifying, so it never drifts from its neighbours.
- Meta+number on a stack's slot opens it with keyboard focus; 1–9 then launch its apps and Esc closes it.
- Settings page (`ConfigStacks.qml`): a stack's name, icon and apps save as they change (`StackEditorPane.qml`), because a drop on a tile can change them while the dialog is open and staging would lose one of the two. Default settings and per-stack overrides wait for Apply like any other setting. `stackDragToCreate` is dock-wide, so its checkbox shows only under Default Settings.
- `StackGrid.qml`, `AppPicker.qml`, `StackEditorPane.qml`, `StackEditor` and `AppPickerModel` have no dock dependencies, so a desktop widget could reuse them.

## Tests

`just dock test` runs the tests in `extensions/dock/tests/` and `libs/mpris`'s `test_mpris` (CTest label `dock`); `just dock test-san` runs them under ASan + UBSan.
