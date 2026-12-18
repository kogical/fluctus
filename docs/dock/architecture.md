# Dock architecture

Verified: 2026-12-17 · Covers: `dock/src`, `dock/package/contents/ui/main.qml`, `dock/package/contents/ui/TaskDelegate.qml`, `dock/package/contents/ui/TaskGroupWindows.qml`, `dock/CMakeLists.txt`, `dock/tests`

How Fluctus Dock is split into layers, who owns the delegates, and the rules that keep the animation smooth.

## Layers

| Layer | Path | What it holds |
| --- | --- | --- |
| Core (`fluctus_core`) | `dock/src/core/` | Pure C++23 physics and layout: `DockPhysicsEngine`, `MagnificationCurves`, `DampedSpring`, `BouncePhysics`, `AxisGeometry`. No Qt Quick or KDE; tested headless by `test_dock_physics`. |
| Qt Quick (`fluctus_quick`) | `dock/src/quick/` | `DockLayoutItem` (owns delegates, feeds the engine), `DockAnimationDriver` (the frame clock), `BlurRegionController` (KWindowEffects blur and contrast), `DockIconItem` (Lanczos-resampled icons at exact physical size). Tested by `test_dock_layout_item`. |
| Backend | `dock/src/backend/` | `FluctusApplet` (the `Plasma::Applet`: panel window, opacity, glass detection, Meta state), `TaskBackend` (jump lists, places, recent documents), `SmartLauncherBackend` (badges, progress, urgency over D-Bus, one per process), `ShortcutManager` (Meta+1…9, one per process), `MprisTypes.hpp` (exposes `libs/mpris` to QML as `MprisModel` and `MprisPlayer`). |
| QML | `dock/package/contents/ui/` | A thin shell: `main.qml` (TasksModel, one passive `HoverHandler`, `DropArea`), `TaskDelegate.qml`, menus, tooltips, the group dialog and the `Config*.qml` pages. |

## Who owns what

- `DockLayoutItem` takes `model` and `delegate` and creates each delegate itself (`beginCreate`, initial properties, `completeCreate`), tracking rows by `QPersistentModelIndex`. A removed row becomes a ghost slot whose weight springs to zero before the item is deleted; a task that comes back revives its ghost.
- It positions delegates with `setPosition()`, `setScale()` and `setOpacity()` only. Each delegate keeps one fixed logical size (`effectiveDelegateLogicalSize()`), changed only when config or the container size changes.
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

## Tests

`just dock test` runs `test_dock_physics`, `test_dock_layout_item` and `libs/mpris`'s `test_mpris` (CTest label `dock`); `just dock test-san` runs them under ASan + UBSan.
