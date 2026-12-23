#pragma once

#include <Plasma/Applet>
#include <Plasma/Containment>
#include <Plasma/Theme>
#include <QHash>
#include <QPointF>
#include <QPointer>
#include <KConfigWatcher>
#include <QElapsedTimer>
#include <QRect>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "core/DragIntentPolicy.hpp"
#include "core/Stack.hpp"
#include "core/StackStore.hpp"
#include "quick/StackDropPolicy.hpp"
#include "storage/StackAnchors.hpp"

#include <memory>
#include <optional>
#include <vector>

class KModifierKeyInfo;

class QDBusServiceWatcher;

namespace fluctus::quick {
class StackListModel;
class StackAppsModel;
class StackEditor;
class AppPickerModel;
}

namespace fluctus::storage {
class AnchorHealQueue;
class StackAnchorWatcher;
}

namespace fluctus::backend {

/// Compiled Plasma::Applet entry point for Fluctus Plasma.
/// Exposes clean C++ helpers to the thin QML shell (headroom math, attention status,
/// screen geometry tracking, SmartLauncher badges, Jump List actions, and global shortcuts).
class FluctusApplet final : public Plasma::Applet {
    Q_OBJECT

    Q_PROPERTY(QRect screenGeometry READ screenGeometry WRITE setScreenGeometry NOTIFY screenGeometryChanged)
    Q_PROPERTY(bool metaKeyPressed READ metaKeyPressed NOTIFY metaKeyPressedChanged)
    /// When true, switches the hosting panel to Plasma::Types::NoBackground (no panel frame,
    /// blur, contrast or shadow) and restores the original hints when turned off or removed.
    Q_PROPERTY(bool hidePanelBackground READ hidePanelBackground WRITE setHidePanelBackground NOTIFY panelBackgroundStateChanged)
    /// True when another widget in the same panel (Panel Colorizer) owns the panel background;
    /// Fluctus then leaves it untouched.
    Q_PROPERTY(bool panelBackgroundManagedExternally READ panelBackgroundManagedExternally NOTIFY panelBackgroundStateChanged)
    /// True when Fluctus currently hides the panel background.
    Q_PROPERTY(bool panelBackgroundHidden READ panelBackgroundHidden NOTIFY panelBackgroundStateChanged)
    /// Plasma's "Panel Height" (PanelView::thickness, logical px); 0 when not in a panel.
    Q_PROPERTY(int panelThickness READ panelThickness NOTIFY panelGeometryChanged)
    /// Plasma's panel "Opacity" (PanelView::opacityMode): 0 = Adaptive, 1 = Opaque,
    /// 2 = Translucent; -1 when not in a panel. In Adaptive (once a window touches the panel) and
    /// Opaque, Plasma draws the panel and its widgets' popups solid, which hides any blur or glass.
    Q_PROPERTY(int panelOpacityMode READ panelOpacityMode NOTIFY panelOpacityModeChanged)
    /// Cross-axis size the dock actually receives inside the panel (logical px), reported by QML.
    Q_PROPERTY(qreal dockCrossExtent READ dockCrossExtent WRITE setDockCrossExtent NOTIFY panelGeometryChanged)
    /// KWin's system-wide blur strength (Effect-blur/BlurStrength in kwinrc, 1..15). Writing it
    /// changes blur for the whole desktop and reloads the blur effect immediately.
    Q_PROPERTY(int systemBlurStrength READ systemBlurStrength WRITE setSystemBlurStrength NOTIFY systemBlurStrengthChanged)
    /// State of the best compositor glass provider, which Liquid Glass needs for real refraction.
    /// Detection order: Fluctus Glass (our KWin effect), then the third-party kwin-effects-glass.
    /// 0 = neither installed, 1 = installed but not running, 2 = running.
    Q_PROPERTY(int glassEffectState READ glassEffectState NOTIFY glassEffectStateChanged)
    /// Which provider glassEffectState describes: "fluctusglass", "glass" (kwin-effects-glass) or "".
    Q_PROPERTY(QString glassProvider READ glassProvider NOTIFY glassEffectStateChanged)
    /// True when Fluctus Glass global mode is on and KWin's stock Blur effect is still enabled
    /// (both from kwinrc), so the stock effect may be redundant.
    Q_PROPERTY(bool stockBlurRedundant READ stockBlurRedundant NOTIFY stockBlurRedundantChanged)
    /// Linux distribution family from /etc/os-release ("arch", "gentoo" or "other"),
    /// used to show the right install instructions.
    Q_PROPERTY(QString distroFamily READ distroFamily CONSTANT)
    /// True while the pointer is inside the registered popup window (tracked via QEvent::Enter/Leave).
    Q_PROPERTY(bool popupWindowHovered READ popupWindowHovered NOTIFY popupWindowHoveredChanged)
    /// True while the pointer is inside the registered tooltip popup window.
    Q_PROPERTY(bool tooltipPopupHovered READ tooltipPopupHovered NOTIFY tooltipPopupHoveredChanged)
    /// KDE system-wide AnimationDurationFactor from kdeglobals ([KDE], default 1.0; 0 = reduced motion).
    Q_PROPERTY(qreal systemAnimationDurationFactor READ systemAnimationDurationFactor NOTIFY systemAnimationSettingsChanged)
    /// True when system-wide animations are disabled (AnimationDurationFactor == 0).
    Q_PROPERTY(bool systemReducedMotion READ systemReducedMotion NOTIFY systemAnimationSettingsChanged)
    /// System-wide animation speed multiplier (1 / AnimationDurationFactor, or 0 when reduced motion).
    Q_PROPERTY(qreal systemAnimationSpeed READ systemAnimationSpeed NOTIFY systemAnimationSettingsChanged)
    /// True when systemd/switcheroo-control reports a dual-GPU setup.
    Q_PROPERTY(bool hasDualGpu READ hasDualGpu NOTIFY hasDualGpuChanged)
    /// Bumped when the application service database changes; stack tiles depend on it so a
    /// lookup that failed early (database still being built) is retried.
    Q_PROPERTY(int appServicesRevision READ appServicesRevision NOTIFY appServicesChanged)
    /// What the Stacks settings page edits: `stackListModel` is the live list of this dock's
    /// stacks, `stackEditor` applies create/rename/delete/apps changes and saves them at once.
    /// Bumped on every change to this dock's stacks (name, icon, apps, add, remove); stack tiles
    /// depend on it because `stackInfo()` and `ownsStack()` are plain invokables.
    Q_PROPERTY(int stacksRevision READ stacksRevision NOTIFY stacksChanged)
    /// The stack the settings dialog should show first (set by `editStack`, cleared by the page).
    Q_PROPERTY(QString stackToEdit MEMBER m_stackToEdit NOTIFY stackToEditChanged)
    Q_PROPERTY(QObject *stackEditor READ stackEditor CONSTANT)
    Q_PROPERTY(QObject *stackListModel READ stackListModel CONSTANT)

public:
    FluctusApplet(QObject *parent, const KPluginMetaData &data, const QVariantList &args);
    ~FluctusApplet() override;
    Q_DISABLE_COPY_MOVE(FluctusApplet)

    [[nodiscard]] QRect screenGeometry() const noexcept { return m_screenGeometry; }
    void setScreenGeometry(const QRect &geometry);
    [[nodiscard]] bool metaKeyPressed() const noexcept { return m_metaKeyPressed; }

    void init() override;

    [[nodiscard]] bool hidePanelBackground() const noexcept { return m_hidePanelBackground; }
    void setHidePanelBackground(bool hide);
    [[nodiscard]] bool panelBackgroundManagedExternally() const noexcept { return m_panelBgExternal; }
    [[nodiscard]] bool panelBackgroundHidden() const noexcept { return m_panelBgApplied; }

    [[nodiscard]] int panelThickness() const;
    [[nodiscard]] qreal dockCrossExtent() const noexcept { return m_dockCrossExtent; }
    void setDockCrossExtent(qreal extent);
    /// Registers the PanelView hosting the dock (called from main.qml with Window.window).
    Q_INVOKABLE void setPanelWindow(QObject *window);
    /// Sets Plasma's panel height; PanelView persists it itself. Returns false outside a panel.
    Q_INVOKABLE bool setPanelThickness(int thickness);
    [[nodiscard]] int panelOpacityMode() const;
    /// Sets Plasma's panel opacity mode; PanelView persists it itself. Returns false outside a panel.
    Q_INVOKABLE bool setPanelOpacityMode(int mode);

    [[nodiscard]] int systemBlurStrength() const;
    /// Invokable so QML can call it: the attached Plasmoid object is statically typed as
    /// Plasma::Applet, so assigning subclass properties from QML is silently ignored.
    Q_INVOKABLE void setSystemBlurStrength(int strength);

    [[nodiscard]] int glassEffectState() const noexcept { return m_glassEffectState; }
    [[nodiscard]] QString glassProvider() const { return m_glassProvider; }
    [[nodiscard]] bool stockBlurRedundant() const noexcept { return m_stockBlurRedundant; }
    /// Loads (or unloads) an installed KWin effect in the running session, e.g. "fluctusglass".
    Q_INVOKABLE void setKWinEffectEnabled(const QString &effectId, bool enabled) const;
    [[nodiscard]] QString distroFamily() const;
    /// Re-checks whether the Glass effect is installed and running (asynchronous).
    Q_INVOKABLE void refreshGlassEffectState();
    /// Opens System Settings on the Desktop Effects page.
    Q_INVOKABLE void openDesktopEffectsSettings() const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;
    /// Asks KWin's HighlightWindow effect to preview the given window UUIDs (empty list clears).
    Q_INVOKABLE void highlightWindows(const QStringList &windowIds) const;
    /// Registers a popup QWindow to track pointer Enter/Leave reliably on Wayland & X11.
    Q_INVOKABLE void setPopupWindow(QObject *window);
    /// Configures KWin's Sliding Popups animation on the registered popup window.
    Q_INVOKABLE void setPopupSlideAnimation(int dockEdge, bool animated);
    [[nodiscard]] bool popupWindowHovered() const noexcept { return m_popupWindowHovered; }
    /// Registers the hover tooltip popup QWindow for Wayland/X11 Enter/Leave tracking and slide animation.
    Q_INVOKABLE void setTooltipPopupWindow(QObject *window);
    /// Forget the tooltip popup's hover state, which goes stale while a menu holds the pointer;
    /// the next pointer motion over the popup sets it again.
    Q_INVOKABLE void resetTooltipPopupHovered();
    Q_INVOKABLE void setTooltipPopupSlideAnimation(int dockEdge, bool animated);
    /// Gives a popup keyboard focus. On Wayland this needs an activation token from KWin first;
    /// a plain requestActivate() from plasmashell is ignored.
    Q_INVOKABLE void activatePopupWindow(QObject *window);
    [[nodiscard]] bool tooltipPopupHovered() const noexcept { return m_tooltipPopupHovered; }
    [[nodiscard]] qreal systemAnimationDurationFactor() const noexcept { return m_systemAnimationDurationFactor; }
    [[nodiscard]] bool systemReducedMotion() const noexcept { return m_systemAnimationDurationFactor <= 0.001; }
    [[nodiscard]] qreal systemAnimationSpeed() const noexcept;
    [[nodiscard]] bool hasDualGpu() const noexcept { return m_hasDualGpu; }

    bool eventFilter(QObject *watched, QEvent *event) override;

    Q_INVOKABLE void setNeedsAttention(bool needsAttention);
    Q_INVOKABLE int recommendedPanelThickness(
        qreal baseIconSize,
        qreal maxScale,
        qreal bounceRatio,
        qreal edgePadding,
        qreal topMargin
    ) const;

    Q_INVOKABLE QVariantMap smartLauncherState(const QString &appId, const QUrl &launcherUrl) const;
    Q_INVOKABLE QVariantList jumpListActions(const QUrl &launcherUrl) const;
    Q_INVOKABLE bool triggerJumpListAction(const QUrl &launcherUrl, const QString &actionName) const;
    Q_INVOKABLE QVariantList recentDocumentActions(const QUrl &launcherUrl) const;
    Q_INVOKABLE bool openRecentDocument(const QUrl &launcherUrl, const QUrl &documentUrl) const;
    Q_INVOKABLE bool forgetRecentDocuments(const QUrl &launcherUrl) const;
    /// Stack id when `launcherUrl` is one of our stack anchors, else an empty string. Safe to
    /// call from a QML binding: it never writes. A well-formed anchor whose file is missing
    /// only queues a deferred, deduplicated heal (see AnchorHealQueue).
    Q_INVOKABLE QString stackIdForLauncher(const QUrl &launcherUrl) const;
    /// True when THIS dock's config holds the stack. A pin whose anchor carries another id (e.g.
    /// copied from another dock) is an inert tile: it is never healed, adopted or opened.
    Q_INVOKABLE bool ownsStack(const QString &stackId) const;
    /// True when one of the given launcher entries (`Plasmoid.configuration.launchers`, with an
    /// optional `[activity]\n` prefix) is this stack's anchor. Pure: the caller passes the list,
    /// so a QML binding on it re-runs when the pins change.
    Q_INVOKABLE bool isStackPinned(const QString &stackId, const QStringList &launchers) const;
    /// `{name, icon, apps}` for a stack id (apps are storage ids); empty map when unknown.
    Q_INVOKABLE QVariantMap stackInfo(const QString &stackId) const;
    /// List model (`display`, `decoration`, `storageId`) of one stack's apps for the popup grid.
    /// One model per stack id, owned by the applet; null for an unknown stack.
    Q_INVOKABLE QObject *stackAppsModel(const QString &stackId);
    [[nodiscard]] QObject *stackEditor() const;
    [[nodiscard]] QObject *stackListModel() const;
    /// Searchable list of every installed app for the "add apps" picker of one stack; apps that
    /// stack already holds come with `alreadyAdded` true and follow its changes. One model per
    /// stack id, owned by the applet; null for an unknown stack.
    Q_INVOKABLE QObject *appPickerModel(const QString &stackId);
    /// Starts one app of a stack. False when the stack does not hold that id or it does not
    /// resolve. Launches the app only; no launcher or anchor is touched.
    Q_INVOKABLE bool launchStackApp(const QString &stackId, const QString &storageId);
    /// What dropping these links on a stack would do, without changing anything:
    /// `{action, added, refused}`. `action` is the Qt::DropAction to answer the source with
    /// (Copy or Link preferred; Move only for read-only system app folders; 0 = refuse).
    /// `supportedActions` are the actions the source offers; `formats` its MIME formats;
    /// `taskUrls` the lines of the task-manager link format when the drag has no URL list.
    Q_INVOKABLE QVariantMap stackDropVerdict(
        const QString &stackId,
        const QVariantList &urls,
        int supportedActions,
        const QStringList &formats,
        const QStringList &taskUrls
    ) const;
    /// Applies `stackDropVerdict`: adds the accepted app ids to the stack and saves. Only the
    /// stack's app list changes; no dropped file is opened, moved, deleted or rewritten, and no
    /// launcher is pinned or unpinned. Returns the same `{action, added, refused}`.
    Q_INVOKABLE QVariantMap addAppsToStack(
        const QString &stackId,
        const QVariantList &urls,
        int supportedActions,
        const QStringList &formats,
        const QStringList &taskUrls
    );
    /// Drag-to-create: one policy update for the drag in progress (only one drag at a time).
    /// targetKind: 0 none, 1 self, 2 app, 3 stack (anything else counts as none).
    /// Returns 0 reorder, 1 wait, 2 arming, 3 ready (fluctus::core::DragIntent).
    /// `enabled` is the stackDragToCreate setting; when false every app target gives 0.
    Q_INVOKABLE int dragIntentUpdate(bool enabled, int targetKind, const QString &targetId,
                                     qreal pointerOffset, bool approachesFromLowerIndex);
    /// Forgets the drag in progress. Call on release, cancel and drag start.
    Q_INVOKABLE void resetDragIntent();
    /// Drag-to-create: makes a new stack holding the target app then the dragged app, from their
    /// pinned launcher URLs (applications:, file:// in an app folder, or a bare id), writes its anchor
    /// and returns {stackId, anchorUrl}, or an empty map when nothing was created. Pins nothing.
    Q_INVOKABLE QVariantMap createStackFromLaunchers(const QUrl &targetUrl, const QUrl &draggedUrl,
                                                     const QString &name);
    /// Drag-to-create: `launchers` after the dragged pin and the target pin are replaced by the
    /// stack anchor in the target's place (fluctus::core::swapPinsForStack). An empty list means
    /// refused: change nothing.
    Q_INVOKABLE [[nodiscard]] QStringList launchersWithStackPin(const QStringList &launchers,
                                                                const QString &targetUrl,
                                                                const QString &draggedUrl,
                                                                const QString &anchorUrl) const;
    /// Drag-to-create: the stored URL of the one pin whose tile reports `tileUrl` (a pin stored as
    /// `preferred://browser` reports the browser's own URL), or an empty string when no pin or
    /// several do (fluctus::core::findPinEntry, resolved like TasksModel).
    Q_INVOKABLE [[nodiscard]] QString pinEntryFor(const QStringList &launchers, const QString &tileUrl) const;
    /// Drag-to-create: the tile URLs of the apps that are pinned exactly once, so a drag can make
    /// a stack with them (fluctus::core::uniquePinUrls, resolved like TasksModel).
    Q_INVOKABLE [[nodiscard]] QStringList stackablePinUrls(const QStringList &launchers) const;
    /// Removes one app from a stack and saves. Changes only the stack's `Apps` list: never the
    /// pinned launchers, the anchors or any installed app.
    Q_INVOKABLE bool removeAppFromStack(const QString &stackId, const QString &storageId);
    /// The stack app's icon as a `QIcon` resolved through the platform theme (like the dock's own
    /// icons), or the placeholder icon when the id does not resolve. Used by the tile preview.
    Q_INVOKABLE QVariant stackAppIconFor(const QString &storageId) const;
    [[nodiscard]] int appServicesRevision() const noexcept { return m_appServicesRevision; }
    [[nodiscard]] int stacksRevision() const noexcept { return m_stacksRevision; }
    Q_INVOKABLE bool canLaunchOnDiscreteGpu(const QUrl &launcherUrl) const;
    Q_INVOKABLE bool launchOnDiscreteGpu(const QUrl &launcherUrl) const;
    Q_INVOKABLE bool canConfigureApplet() const;
    Q_INVOKABLE void openConfigureDialog() const;
    /// Opens the settings dialog on the Stacks page with this stack selected.
    Q_INVOKABLE void editStack(const QString &stackId);
    Q_INVOKABLE bool canConfigurePanel() const;
    Q_INVOKABLE void togglePanelEditMode() const;

Q_SIGNALS:
    void screenGeometryChanged();
    void metaKeyPressedChanged();
    void activateTaskRequested(int index);
    void smartLauncherUpdated(const QString &normalizedAppId);
    void panelBackgroundStateChanged();
    void panelGeometryChanged();
    void panelOpacityModeChanged();
    void systemBlurStrengthChanged();
    void glassEffectStateChanged();
    void stockBlurRedundantChanged();
    void popupWindowHoveredChanged();
    void tooltipPopupHoveredChanged();
    void systemAnimationSettingsChanged();
    void hasDualGpuChanged();
    void stacksChanged();
    void stackToEditChanged();
    /// The settings page created a stack: `main.qml` pins this anchor through TasksModel (which
    /// owns the launcher list once it exists).
    void stackPinRequested(const QUrl &anchorUrl);
    /// The settings page deleted a stack: `main.qml` unpins every launcher that is its anchor.
    void stackUnpinRequested(const QString &stackId);
    void appServicesChanged();

private:
    void syncPanelBackground();
    void attachContainment();
    void restorePanelBackground();
    void refreshSystemAnimationSettings();
    void refreshDualGpuState();
    void applyPopupSlideAnimation();
    static void applySlideAnimationForWindow(QObject *windowObj, int dockEdge, bool animated);

    QRect m_screenGeometry;
    QPointer<Plasma::Containment> m_panelContainment;
    QPointer<QObject> m_panelWindow;
    QPointer<QObject> m_popupWindow;
    bool m_popupWindowHovered{false};
    int m_popupSlideEdge{0};
    bool m_popupSlideAnimated{true};
    QPointer<QObject> m_tooltipPopupWindow;
    bool m_tooltipPopupHovered{false};
    // After resetTooltipPopupHovered(): Enter is ignored (Qt synthesizes one at the stale
    // cursor position when a menu closes) and only motion away from the first seen position counts.
    bool m_tooltipHoverNeedsMotion{false};
    std::optional<QPointF> m_tooltipHoverStalePos;
    int m_tooltipPopupSlideEdge{0};
    bool m_tooltipPopupSlideAnimated{true};
    KConfigWatcher::Ptr m_kdeGlobalsWatcher;
    Plasma::Theme m_plasmaTheme;
    qreal m_systemAnimationDurationFactor{1.0};
    QMetaObject::Connection m_thicknessConnection;
    QMetaObject::Connection m_opacityModeConnection;
    qreal m_dockCrossExtent{0.0};
    void applyGlassState(int state, const QString &provider);
    void refreshStockBlurRedundant();
    /// Frees the per-stack popup and picker models of stacks that no longer exist.
    void pruneStackModels();
    /// Loads this dock's stacks, heals their anchors and rewrites foreign anchor paths in the
    /// launcher list. Runs from `init()`: the config scheme does not exist before that, and QML
    /// (so TasksModel) is only created after it.
    void initStacks();
    /// Raw access to a string entry of the applet's config scheme (group General).
    [[nodiscard]] QString readConfigString(const QString &key) const;
    [[nodiscard]] QStringList readConfigStringList(const QString &key) const;
    bool writeConfigValue(const QString &key, const QVariant &value);
    /// Shared by `stackDropVerdict` and `addAppsToStack`.
    [[nodiscard]] fluctus::quick::StackDropDecision decideStackDrop(
        const QString &stackId,
        const QVariantList &urls,
        int supportedActions,
        const QStringList &formats,
        const QStringList &taskUrls
    ) const;

    int m_glassEffectState{0};
    QString m_glassProvider;
    std::unique_ptr<QDBusServiceWatcher> m_fluctusGlassWatcher;
    KConfigWatcher::Ptr m_kwinConfigWatcher;
    bool m_stockBlurRedundant{false};
    Plasma::Types::BackgroundHints m_savedPanelHints{Plasma::Types::StandardBackground};
    bool m_hidePanelBackground{false};
    bool m_panelBgApplied{false};
    bool m_panelBgExternal{false};
    std::unique_ptr<KModifierKeyInfo> m_modifierKeyInfo;
    bool m_metaKeyPressed{false};
    bool m_hasDualGpu{false};
    QStringList m_discreteGpuEnv;

    // Stacks: persisted in this applet's config (`stacks`, JSON), pinned in the dock as anchor
    // launchers. The model is the single in-memory source of truth; every change goes through
    // `m_stackEditor`, which saves it through `m_stackStore` and undoes it when the save fails.
    fluctus::quick::StackListModel *m_stackModel{nullptr};
    std::unique_ptr<fluctus::core::StackStore> m_stackStore;
    QHash<QString, QPointer<fluctus::quick::StackAppsModel>> m_stackAppsModels;
    fluctus::quick::StackEditor *m_stackEditor{nullptr};
    QHash<QString, QPointer<fluctus::quick::AppPickerModel>> m_appPickerModels;
    fluctus::storage::StackAnchors m_stackAnchors;
    fluctus::storage::AnchorHealQueue *m_healQueue{nullptr};
    fluctus::storage::StackAnchorWatcher *m_anchorWatcher{nullptr};
    fluctus::core::DragIntentPolicy m_dragIntent;
    QElapsedTimer m_dragClock;
    int m_appServicesRevision{0};
    int m_stacksRevision{0};
    QString m_stackToEdit;
};

} // namespace fluctus::backend
