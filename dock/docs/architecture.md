# Fluctus Dock — Architecture & Engineering Standards

## 1. Core Architectural Principle: Compiled `Plasma::Applet` + C++-Owned Layout & Physics

All math, physics, delegate layout, and system integration live in **modern C++23**, compiled as a native `Plasma::Applet` (`plasma_add_applet`). QML is strictly a thin declarative shell for Plasma UI (delegate visuals, PipeWire tooltips, context menus, group dialog, and Kirigami config pages).

```mermaid
flowchart TD
    subgraph Applet["Compiled Plasma::Applet (plasma_add_applet)"]
        Fluctus["FluctusApplet : Plasma::Applet"]
    end

    subgraph QML["Thin QML Shell (embedded QML module)"]
        Main["main.qml (Plasmoid root + TasksModel + passive HoverHandler + DropArea)"]
        Del["TaskDelegate.qml (fixed logical size, mipmapped Icon, Badge, Reflection)"]
        UI["ToolTip / ContextMenu / GroupDialog / Config*.qml"]
    end

    subgraph CPP_Quick["C++ Qt Quick Layer (src/quick/)"]
        DockItem["DockLayoutItem : QQuickItem (owns delegates + GUI-thread ticker)"]
        Blur["BlurRegionController (rounded QRegion + PanelView re-apply)"]
    end

    subgraph CPP_Core["Pure C++23 Engine (src/core/ — zero QtQuick dep)"]
        Engine["DockPhysicsEngine"]
        Integral["ScaleDensityIntegral (closed-form curves)"]
        Spring["DampedSpring (exact 3-regime solver)"]
        Bounce["BouncePhysics (latched parabola)"]
        Axis["AxisGeometry (4-edge + RTL sign)"]
    end

    subgraph CPP_Backend["C++ Plasma/KF6 Backend (src/backend/)"]
        Backend["TaskBackend (JumpLists, Places, RecentDocs)"]
        Smart["SmartLauncherBackend (process singleton DBus)"]
        Keys["ShortcutManager (process-wide QPointer router)"]
    end

    Fluctus --> Main
    Main --> DockItem
    DockItem -->|"Owns lifecycle + setPosition/setScale only"| Del
    DockItem --> Engine
    DockItem --> Blur
    Engine --> Integral
    Engine --> Spring
    Engine --> Bounce
    Engine --> Axis
    Main --> Backend
    Main --> Smart
    Fluctus --> Keys
```

---

## 2. Key Qt Quick Design Rules (Preventing Frame Stutter & Thread Bugs)

1. **Strictly GUI-Thread Animation Loop (Never `beforeSynchronizing`):**
   - `QQuickWindow::beforeSynchronizing` runs on the **render thread** in `plasmashell`'s threaded render loop; mutating `QQuickItem` properties there is thread-unsafe.
   - `DockLayoutItem` drives physics strictly on the **GUI thread** using a `QAbstractAnimation` subclass (`duration() == -1`) stepped in `updateCurrentTime(int currentTime)` (deriving `dt` from the animation clock) — started on hover/bounce/model change and stopped immediately when `DockPhysicsEngine::isSettled()` is `true` (`0%` idle CPU/GPU).
2. **`DockLayoutItem` Owns Delegate Instantiation (No `Repeater`):**
   - `Repeater` destroys delegates immediately on `rowsRemoved` (breaking removal-weight animations) and desynchronizes `childItems()` order after `rowsMoved`.
   - `DockLayoutItem` exposes `model` (`QAbstractItemModel*`) and `delegate` (`QQmlComponent*`), instantiating delegates via `beginCreate` → `setInitialProperties` → `completeCreate`, tracked by `QPersistentModelIndex`.
   - Removed rows transition into **ghost slots** whose weight springs animate to `0` before `deleteLater()`.
   - **Invariant:** Delegates must never bind `x`, `y`, `width`, `height`, or `scale` in QML; debug builds assert/warn if any geometry binding is detected.
3. **Scale-Only Per-Frame Updates (Never `setSize` Per Frame):**
   - Every delegate is sized once to fixed logical `ceil(s₀ · M)` (recomputed only when `iconSize`, `maxScale`, or `devicePixelRatio` changes).
   - Per-frame animation calls **`setPosition(...)` and `setScale(...)` only**, with `transformOrigin` set per `DockEdge` (`Bottom`, `Top`, `Left`, `Right`) so icons grow away from the screen edge.
4. **Structural-Only Implicit Sizing:**
   - `DockLayoutItem` updates `implicitWidth` / `implicitHeight` (including the exact `(M - 1) · R · W(1)` slack on each side of the primary axis) **only** on task count or config changes — never per frame — preventing Wayland panel surface resizes during hover.
5. **Unified Pointer & Drag Input:**
   - A single **passive `HoverHandler`** on the container feeds pointer coordinates to `DockLayoutItem` without being swallowed by child delegates.
   - During drag-and-drop, Wayland suppresses hover events; `DropArea.onPositionChanged` forwards drag coordinates into the same pointer entry point, while insertion-index calculation uses **resting coordinates** so A/B swaps never thrash under magnification.
6. **Multi-Instance, Edit Mode & Attention:**
   - Per-instance `screenGeometry` is fed from `Plasmoid.screenGeometry`.
   - `SmartLauncherBackend` and `ShortcutManager` are process-wide singletons shared across multi-screen dock instances (using `QPointer` registries).
   - When `Plasmoid.containment.corona.editMode` is `true`, magnification is disabled and layout length is frozen.
   - `unhideOnAttention` sets `FluctusApplet::setStatus(Plasma::Types::NeedsAttentionStatus)` so auto-hiding/dodging panels reveal the dock.

---

## 3. Axis-Agnostic 4-Edge + RTL Coordinate Model

`src/core/AxisGeometry.hpp` replaces all scattered orientation branches and WaveTask's `rotation: 180` hack:

```cpp
enum class DockEdge : std::uint8_t { Bottom, Top, Left, Right };
```

- **Primary axis (`p`):** Horizontal (`x`) for `Bottom`/`Top`; Vertical (`y`) for `Left`/`Right`.
- **Primary direction sign (`dir ∈ {+1, -1}`):** Set from `LayoutMirroring.enabled` (RTL) or `reverseMode`, natively reversing item order along `p` without rotating delegates.
- **Cross axis (`c`) & growth direction (`g ∈ {-1, +1}`):**
  - `Bottom`: grows `-Y` (`transformOrigin = Item.Bottom`)
  - `Top`: grows `+Y` (`transformOrigin = Item.Top`)
  - `Left`: grows `+X` (`transformOrigin = Item.Left`)
  - `Right`: grows `-X` (`transformOrigin = Item.Right`)

---

## 4. Source Layout

Paths are relative to `dock/`. The build is driven by the repository-wide CMake project, which
also provides the shared libraries the dock links (`libs/glassclient`, `libs/liquidglass`).

```text
dock/
├── CMakeLists.txt                   # fluctus_core, fluctus_quick, plasma_add_applet
├── justfile                         # build, test, test-san, install, uninstall, update, preview
├── docs/                            # this documentation
├── src/
│   ├── core/                        # Pure C++23 static lib (fluctus_core, zero QtQuick dep)
│   │   ├── AxisGeometry.hpp
│   │   ├── MagnificationCurves.hpp
│   │   ├── DampedSpring.hpp
│   │   ├── BouncePhysics.hpp
│   │   └── DockPhysicsEngine.{hpp,cpp}
│   ├── quick/                       # DockLayoutItem, DockAnimationDriver, BlurRegionController, DockIconItem,
│   │                                #   StackListModel, StackAppsModel, StackDropPolicy
│   ├── storage/                     # Stack persistence + anchors (fluctus_stacks_io: Qt Core + KF6 Config)
│   └── backend/                     # FluctusApplet, TaskBackend, SmartLauncherBackend, ShortcutManager
├── tests/                           # QtTest / CTest suite (label: dock)
├── package/
│   ├── metadata.json                # Id: com.kogical.fluctus.dock, Provides: org.kde.plasma.multitasking
│   └── contents/
│       ├── config/{config.qml,main.xml}
│       └── ui/                      # Thin QML shell (main.qml, TaskDelegate.qml, tooltips, menus, configs)
└── layout-templates/
    ├── metadata.json                # KPackageStructure: Plasma/LayoutTemplate
    └── contents/layout.js
```

### Stacks

A stack is a named, ordered group of apps shown as one tile among the pins.

- **Data**: `core/Stack` (pure C++, per-stack dedupe by normalised storage id).
- **Storage**: stacks belong to a dock, like its pins. They live in the applet's own config, in
  the `stacks` entry of `main.xml` (a `String`, next to `launchers`): a JSON array
  `[{"id","name","icon","apps":[...]}]`, written by `storage/JsonStackStore`. The entry is owned
  by the C++ applet; QML never reads or writes it, so it has no `cfg_` property or settings
  binding (a deliberate deviation from AGENTS.md section 4, like `launchers`). The array order is
  the settings-page order only. The dock order of stack tiles is the order of their anchors in
  `Plasmoid.configuration.launchers`; the two are deliberately never synced. The old
  `~/.config/fluctus-stacksrc` is gone and is not migrated (the feature was never released).
- **Store API** (`core/StackStore`): `load()`, `save(list)` and `remove(id)`.
  - `save()` is an upsert: a stack missing from the list keeps its entry (an orphan), and JSON keys
    this version does not know stay on the entries it rewrites.
  - `save()` and `remove()` refuse (return false, write nothing) while the stored string is not a
    JSON array, so a damaged value is never replaced by a list that merely lost it; `load()`
    then returns an empty list. An empty string is simply no stacks.
  - `remove()` is the only way to delete a stack, for an explicit user action such as the
    settings page's "Delete stack"; unpinning never calls it.
  - The store is built from a read and a write function, so it runs without Plasma. The applet
    reads and writes through `configScheme()` (not by inserting into the property map), which
    keeps `Plasmoid.configuration` in step with the file.
  - The settings page uses the same model and store through `quick/StackEditor` (see
    **Settings page** below).
- **Anchors**: each stack is pinned through a `fluctus-stack-<uuid>.desktop` file in
  `~/.local/share/fluctus-dock/stacks/` (`GenericDataLocation`, outside the application dirs,
  `Exec=true`, `NoDisplay=true`, `X-Fluctus-Stack-Id=<uuid>`). TasksModel treats it as an
  ordinary file launcher, so ordering, persistence and drag reordering need no extra code, and
  `DockLayoutItem` stays model-agnostic. The anchors are a regenerable cache shared by every
  dock on the machine: a dock only writes the anchors of stacks it owns, atomically and only
  when the content changes. Name and icon shown by a tile come from the dock's own config.
- **Detection**: `FluctusApplet::stackIdForLauncher(url)` is a pure lookup (QML bindings call it
  often). A URL is a stack when its file name is `fluctus-stack-<uuid>.desktop` and the file's
  `X-Fluctus-Stack-Id` matches; the directory does not matter. Hand-made anchors like
  `fluctus-stack-test1.desktop` and files with a different id are not stacks.
- **Copied panels**: a pin copied from a machine with another home names an anchor that does
  not exist here. At startup (`initStacks()`, from `init()`, before TasksModel reads the list)
  `StackAnchors::rewriteLaunchers` points such entries at the local anchor path (only when that
  anchor exists, which `initStacks()` guarantees for the stacks this dock owns): in place, so the
  pin order is kept; the `[activity]\n` prefix and any query string stay; an entry that would
  duplicate an existing pin is dropped. It is idempotent and the list is written back only when
  it changed, so it cannot loop; it is never wired to a QML binding.
- **Foreign stacks**: a stack pin whose id is not in this dock's config (copied from another
  dock) stays pinned but inert. It swallows clicks (the anchor is never launched), opens no popup,
  and is never healed, adopted or deleted; nothing is written for it. Unpinning it is the user's
  choice. Adopting a foreign stack would let two docks fight over one anchor file, so a future
  "import" must create a new id.
- **Healing**: missing anchors of owned stacks are recreated in `init()` (before TasksModel reads
  the launcher list), and at runtime through `AnchorHealQueue`, which defers the write to the
  event loop, dedupes per id and does not retry a failed id in the same session.
- **Orphans**: unpinning a stack removes only the launcher. The stack's entry in the config and
  the anchor file stay, because no dock action may delete user data. Pinning the same anchor
  again restores the stack. There is no cleanup UI.
- **Source of truth**: the applet owns one `quick/StackListModel`, loaded from the store in
  `init()`. Every mutation (`removeAppFromStack`, `addAppsToStack`) goes through it and then
  calls `persistStacks()`, which saves with the upsert-only store.
- **Clicks and popup**: a stack tile never calls `requestActivate`/launch on its anchor. A click
  (or its shortcut) toggles `StackPopup.qml`, a `PlasmaCore.Dialog` (Plasma theme background, or
  the Liquid Glass backdrop when popup glass is on, like `GroupDialog`) around `StackGrid.qml`.
  The grid is reusable (no Fluctus imports): it shows a `quick/StackAppsModel` (`display`,
  `decoration`, `storageId`; names and icons resolved by `backend/StackAppResolver` through
  KService, an unresolved id stays listed with the raw id and a placeholder icon) and emits
  `launchRequested(row)` and `removeRequested(storageId)`. Esc or a click outside closes it.
  Launching starts the app only; "Remove from stack" edits only that stack's `Apps` list. Neither
  touches launchers, anchors or installed apps.
- **Dropping apps in**: `quick/StackDropPolicy` (pure rules, KDE lookup injected) decides every
  drop; the QML never uses `acceptProposedAction` on a stack. Accepted links: `applications:<id>`,
  a bare desktop id, and `file://` paths inside an application folder (anything else, including a
  `.desktop` outside the application folders, web links, folders and other files, is refused).
  Ids are stored verbatim. Copy or Link is preferred; a Move-only source is accepted only when every
  item is an app in a read-only system folder (`/usr/share/applications`,
  `/usr/local/share/applications`, `/var/lib/flatpak`) and the drag carries nothing but the URL
  list, so a source told "moved" can never delete a user file. A duplicate is the same normalised id
  in the same stack; the same app may be in several stacks and still pinned. Hit-testing uses
  `DockLayoutItem::restingSlotAt` (resting coordinates, immune to magnification). A dock pin
  dragged over a stack tile lights it instead of sliding it aside, and releasing adds the app while
  the pin stays pinned where it is; a stack never nests into a stack. Pin-drops onto non-stack
  slots are unchanged.
- **Settings page** (`ConfigStacks.qml`, category "Stacks"): create, rename, icon, delete, add,
  remove and reorder apps. Edits are **live, not staged**: stacks are C++-owned and also change
  while the dialog is open (a drag onto a tile), so Apply/Cancel would either lose one side or
  overwrite the other. The page has no `cfg_` properties and keeps no copy of the data; it views
  the applet's `stackListModel` and calls `stackEditor` (`quick/StackEditor`, free of Plasma and
  KDE so a desktop widget can reuse it). Every call addresses a stack by id and an app by storage
  id (never by row), changes the live model, then saves the whole current model, so it cannot
  write stale data; a failed save undoes the change and sets `lastError`.
  - **Delete** calls `StackStore::remove(id)` first (on failure nothing changes), then drops the
    stack from the model and asks `main.qml` to unpin it. The anchor file stays on disk (a
    regenerable cache shared by docks). No app is ever uninstalled or touched.
  - **Pinning**: `StackEditor` only emits `pinRequested`/`unpinRequested`. The applet writes the
    anchor and emits `stackPinRequested(url)`/`stackUnpinRequested(id)`; `main.qml` calls
    `tasksModel.requestAddLauncher` (end of the pins) or removes every launcher whose
    `stackIdForLauncher` matches. TasksModel stays the only writer of `launchers`.
  - **App picker**: `quick/AppPickerModel` (injected source, name-sorted, case-insensitive search
    over name, generic name, keywords and id, apps already in the stack marked `alreadyAdded`)
    fed by `backend/AppCatalog` (`KApplicationTrader`, public API, so per-user and web apps in
    `~/.local/share/applications` are listed). `AppPicker.qml` and `StackEditorPane.qml` have no
    Fluctus imports.
- **Tile**: `StackTile.qml` is a plain child of the delegate (own continuous-corner square, 2x2
  pixel-exact cells). Breathing, bounce and shake animate the tile only and are skipped when
  animations are off.

---

## 5. Modern C++23 & Memory-Safety Standards

1. **Ownership & Lifetime:**
   - Non-`QObject` heap allocations use `std::unique_ptr` exclusively; no raw `new`/`delete`.
   - `QObject` trees use Qt parent-child ownership; all non-owning observers (`QQuickItem*`, `QWindow*`, `FluctusApplet*`) use `QPointer<T>` and check validity before dereference.
2. **Views & Bounds:**
   - Use `std::span`, `std::array`, `std::vector`, `std::optional`, `std::expected`, `std::clamp`; avoid C-style arrays and raw pointer arithmetic.
   - Mark pure math structs/functions `constexpr` and `[[nodiscard]]`.
3. **Compiler, Sanitizers & Static Analysis:**
   - `CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`.
   - Strict warnings on our targets: `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor` (omitting `-Wnull-dereference` due to `-O2` false positives, and including Qt/KF6 headers as `SYSTEM` so `-Wconversion` stays clean).
   - `debug-asan-ubsan` CMake preset (`-fsanitize=address,undefined -fno-omit-frame-pointer`) for running `ctest`.
   - `.clang-tidy` enabling `bugprone-*`, `modernize-*`, `performance-*`, and `cppcoreguidelines-*` (with `cppcoreguidelines-owning-memory` tuned for Qt parent-ownership factories).

---

## 6. `justfile` Command Design

The dock's recipes live in `dock/justfile` and are also reachable from the root as `just dock <recipe>`.
The shared machinery (one CMake tree per preset, install manifests, sudo only when the prefix is not
writable) is described in [the development guide](../../docs/development.md#justfiles).

| Command | Behavior |
| --- | --- |
| `just build` | Configures the `release` preset once, then builds only the `com.kogical.fluctus.dock` target, **never under `sudo`**. |
| `just test` / `just test-san` | Builds the dock's test binaries and runs the CTest tests labelled `dock` (Release, or Debug + ASan/UBSan). |
| `just install` | Removes the files of the previous install, runs `cmake --install --component dock` (with `sudo` only when needed) and keeps the manifest in `$XDG_STATE_HOME/fluctus/dock.manifest`. |
| `just uninstall` | Deletes the files in that manifest (it survives `just clean`) and prunes empty directories **only under `com.kogical.*` paths**, never parent system directories. |
| `just update [restart=ask]` | Installs, removes leftovers of the legacy `com.kogical.fluctus` applet, then restarts `plasmashell` according to `restart` (`ask`, `yes`, `no`). Panels still using the legacy id are moved to `com.kogical.fluctus.dock` while `plasmashell` is stopped (a backup of the appletsrc is kept). Uses `systemctl --user` when systemd manages `plasmashell`, else `kquitapp6` / `kstart`. |
| `just preview` | Opens the installed applet in a standalone `plasmawindowed` window. |
