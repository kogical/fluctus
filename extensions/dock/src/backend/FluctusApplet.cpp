#include "backend/FluctusApplet.hpp"

#include "backend/AppCatalog.hpp"
#include "backend/ShortcutManager.hpp"
#include "backend/SmartLauncherBackend.hpp"
#include "backend/TaskBackend.hpp"
#include "core/BouncePhysics.hpp"
#include "core/PinEntry.hpp"
#include "core/StackPinSwap.hpp"
#include "backend/StackAppResolver.hpp"
#include "quick/AppPickerModel.hpp"
#include "quick/StackAppsModel.hpp"
#include "quick/StackEditor.hpp"
#include "quick/StackListModel.hpp"
#include "storage/AnchorHealQueue.hpp"
#include "storage/ConfigEntry.hpp"
#include "storage/JsonStackStore.hpp"
#include "storage/StackAnchorWatcher.hpp"

#include "FluctusGlass/GlassProtocol.hpp"
#include "FluctusGlass/GlassRequest.hpp"

#include <KConfigGroup>
#include <KConfigLoader>
#include <KModifierKeyInfo>
#include <KService>
#include <KSharedConfig>
#include <KSycoca>
#include <KWaylandExtras>
#include <KWindowEffects>
#include <KWindowSystem>
#include <kconfig_version.h>
#include <taskmanager/tasktools.h>
#include <QAction>
#include <QClipboard>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QEvent>
#include <QMouseEvent>
#include <QFile>
#include <QFuture>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPlatformSurfaceEvent>
#include <QProcess>
#include <QTimer>
#include <QUrlQuery>
#include <QWindow>

#include <algorithm>
#include <array>
#include <utility>

namespace {
// Warnings by default; enable the rest with QT_LOGGING_RULES="fluctus.dock.stacks.debug=true".
Q_LOGGING_CATEGORY(lcFluctusStacks, "fluctus.dock.stacks", QtWarningMsg)

// Widgets known to take ownership of the panel background; Fluctus defers to them.
constexpr std::array kPanelBackgroundOwners{
    QLatin1StringView("luisbocanegra.panel.colorizer"),
};

// Compositor glass providers in detection order: our own effect first, then kwin-effects-glass.
const QString kFluctusGlassId = QStringLiteral("fluctusglass");
const QString kThirdPartyGlassId = QStringLiteral("glass");

bool effectInstalled(const QString &id) {
    // KWin effect plugins live in <plugin dir>/kwin/effects/plugins/<id>.so.
    const QStringList pluginDirs = QCoreApplication::libraryPaths();
    for (const QString &dir : pluginDirs) {
        const QDir effects(dir + QStringLiteral("/kwin/effects/plugins"));
        if (!effects.entryList({id + QStringLiteral(".*")}, QDir::Files).isEmpty()) {
            return true;
        }
    }
    return false;
}

QDBusMessage effectsCall(const QString &method, const QString &id) {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"),
        method
    );
    message << id;
    return message;
}

/// (state, provider) from what is installed and loaded, in detection order.
std::pair<int, QString> detectGlass(bool fluctusLoaded, bool thirdPartyLoaded) {
    if (fluctusLoaded) {
        return {2, kFluctusGlassId};
    }
    if (thirdPartyLoaded) {
        return {2, kThirdPartyGlassId};
    }
    if (effectInstalled(kFluctusGlassId)) {
        return {1, kFluctusGlassId};
    }
    if (effectInstalled(kThirdPartyGlassId)) {
        return {1, kThirdPartyGlassId};
    }
    return {0, QString()};
}
} // namespace

namespace fluctus::backend {

FluctusApplet::FluctusApplet(
    QObject *parent,
    const KPluginMetaData &data,
    const QVariantList &args
)
    : Plasma::Applet(parent, data, args)
    , m_modifierKeyInfo(std::make_unique<KModifierKeyInfo>())
    , m_metaKeyPressed(m_modifierKeyInfo->isKeyPressed(Qt::Key_Meta)
          || m_modifierKeyInfo->isKeyPressed(Qt::Key_Super_L)
          || m_modifierKeyInfo->isKeyPressed(Qt::Key_Super_R)) {
    ShortcutManager::instance().registerApplet(this);

    // Stacks. The model and queues exist from construction; the stacks themselves are loaded
    // in `init()` (`initStacks()`), because they live in this applet's config, whose scheme is
    // only available from there. That still happens before any QML (and so TasksModel) reads
    // the pinned launcher list, so a missing anchor is healed before it could show as "?".
    m_stackModel = new fluctus::quick::StackListModel(this); // NOLINT(cppcoreguidelines-prefer-member-initializer)
    m_stackStore = std::make_unique<fluctus::storage::JsonStackStore>(
        [this] { return readConfigString(QStringLiteral("stacks")); },
        [this](const QString &json) { return writeConfigValue(QStringLiteral("stacks"), json); }
    );
    // Built here, not in the initializer list: it needs m_stackModel and m_stackStore first.
    m_stackEditor = new fluctus::quick::StackEditor(m_stackModel, m_stackStore.get(), this); // NOLINT(cppcoreguidelines-prefer-member-initializer)
    connect(m_stackEditor, &fluctus::quick::StackEditor::pinRequested, this, [this](const QString &stackId) {
        // The anchor must exist before it is pinned, or the new pin would show as "?" first.
        const auto stack = m_stackModel->stackById(stackId);
        if (stack && m_stackAnchors.writeAnchor(*stack)) {
            Q_EMIT stackPinRequested(QUrl::fromLocalFile(m_stackAnchors.anchorPath(stackId)));
        } else {
            qCWarning(lcFluctusStacks) << "could not write the anchor of the new stack" << stackId;
        }
    });
    connect(m_stackEditor, &fluctus::quick::StackEditor::unpinRequested, this, &FluctusApplet::stackUnpinRequested);

    // The anchor carries the stack's name and icon (what the dock shows for an empty stack), so
    // a rename or icon change must reach the file. writeAnchor skips identical content.
    connect(m_stackModel, &QAbstractItemModel::dataChanged, this,
        [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
            using Model = fluctus::quick::StackListModel;
            if (!roles.isEmpty() && !roles.contains(Qt::DisplayRole) && !roles.contains(Model::StackIconRole)) {
                return;
            }
            for (int row = first.row(); row <= last.row(); ++row) {
                if (const auto stack = m_stackModel->stackById(m_stackModel->stackIdAt(row))) {
                    static_cast<void>(m_stackAnchors.writeAnchor(*stack)); // best effort
                }
            }
        });
    // QML bindings that call `stackInfo()`/`ownsStack()` re-run on this.
    const auto bumpStacksRevision = [this] {
        ++m_stacksRevision;
        Q_EMIT stacksChanged();
    };
    connect(m_stackModel, &QAbstractItemModel::dataChanged, this, bumpStacksRevision);
    connect(m_stackModel, &QAbstractItemModel::rowsInserted, this, bumpStacksRevision);
    connect(m_stackModel, &QAbstractItemModel::rowsRemoved, this, bumpStacksRevision);
    connect(m_stackModel, &QAbstractItemModel::rowsMoved, this, bumpStacksRevision);
    connect(m_stackModel, &QAbstractItemModel::modelReset, this, bumpStacksRevision);
    // Per-stack models of a deleted stack are freed (QML references to them become null).
    connect(m_stackModel, &QAbstractItemModel::rowsRemoved, this, &FluctusApplet::pruneStackModels);
    connect(m_stackModel, &QAbstractItemModel::modelReset, this, &FluctusApplet::pruneStackModels);

    m_healQueue = new fluctus::storage::AnchorHealQueue(
        [this](const QString &stackId) {
            const auto stack = m_stackModel->stackById(stackId);
            return stack && m_stackAnchors.writeAnchor(*stack);
        },
        this
    );

    // Service database changes (e.g. first-run build of the cache) re-run stack tile lookups.
    connect(KSycoca::self(), &KSycoca::databaseChanged, this, [this] {
        for (const auto &model : std::as_const(m_stackAppsModels)) {
            if (model) {
                model->refresh();
            }
        }
        for (const auto &picker : std::as_const(m_appPickerModels)) {
            if (picker) {
                picker->refresh();
            }
        }
        ++m_appServicesRevision;
        Q_EMIT appServicesChanged();
    });

    // An anchor deleted while running never changes its pin's launcherUrl, so no lookup would
    // notice: watch the stacks dir and queue a heal for every stack whose anchor is missing.
    m_anchorWatcher = new fluctus::storage::StackAnchorWatcher(m_stackAnchors.dir(), 150, this); // NOLINT(cppcoreguidelines-prefer-member-initializer)
    connect(m_anchorWatcher, &fluctus::storage::StackAnchorWatcher::anchorsMayHaveChanged, this, [this] {
        for (const core::Stack &stack : m_stackModel->stacks()) {
            const QString id = QString::fromStdString(stack.id());
            if (fluctus::storage::StackAnchors::isValidStackId(id) && !m_stackAnchors.anchorExists(id)) {
                m_healQueue->request(id);
            }
        }
    });
    // Healing may recreate the stacks dir; watch it again.
    connect(m_healQueue, &fluctus::storage::AnchorHealQueue::healed, m_anchorWatcher,
            &fluctus::storage::StackAnchorWatcher::rewatch);

    connect(
        &SmartLauncherBackend::instance(),
        &SmartLauncherBackend::entryChanged,
        this,
        &FluctusApplet::smartLauncherUpdated
    );
    connect(
        m_modifierKeyInfo.get(),
        &KModifierKeyInfo::keyPressed,
        this,
        [this](Qt::Key key, bool /*pressed*/) {
            if (key != Qt::Key_Meta && key != Qt::Key_Super_L && key != Qt::Key_Super_R) {
                return;
            }
            const bool nowPressed = m_modifierKeyInfo->isKeyPressed(Qt::Key_Meta)
                || m_modifierKeyInfo->isKeyPressed(Qt::Key_Super_L)
                || m_modifierKeyInfo->isKeyPressed(Qt::Key_Super_R);
            if (m_metaKeyPressed != nowPressed) {
                m_metaKeyPressed = nowPressed;
                Q_EMIT metaKeyPressedChanged();
            }
        }
    );
}

FluctusApplet::~FluctusApplet() {
    restorePanelBackground();
    ShortcutManager::instance().unregisterApplet(this);
}

void FluctusApplet::init() {
    Plasma::Applet::init();
    initStacks();
    attachContainment();

    // Enabling/disabling desktop effects rewrites kwinrc [Plugins]; re-check the Glass effect.
    m_kwinConfigWatcher = KConfigWatcher::create(
        KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals)
    );
    connect(m_kwinConfigWatcher.data(), &KConfigWatcher::configChanged, this,
        [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("Plugins")) {
                refreshGlassEffectState();
            }
            if (group.name() == QLatin1String("Plugins") || group.name() == QLatin1String("Effect-fluctusglass")) {
                refreshStockBlurRedundant();
            }
        });

    // Watch KDE's global animation speed / reduced motion (kdeglobals [KDE] AnimationDurationFactor).
    m_kdeGlobalsWatcher = KConfigWatcher::create(
        KSharedConfig::openConfig(QStringLiteral("kdeglobals"))
    );
    connect(m_kdeGlobalsWatcher.data(), &KConfigWatcher::configChanged, this,
        [this](const KConfigGroup &group) {
            if (group.name() == QLatin1String("KDE")) {
                refreshSystemAnimationSettings();
            }
        });
    refreshSystemAnimationSettings();
    // PanelView rewrites the panel's blur on every theme change; have the dock put its own back.
    connect(&m_plasmaTheme, &Plasma::Theme::themeChanged, this, &FluctusApplet::panelBackgroundStateChanged);
    refreshDualGpuState();
    refreshStockBlurRedundant();
    // Our effect owns a D-Bus name while loaded: react to it instantly.
    m_fluctusGlassWatcher = std::make_unique<QDBusServiceWatcher>(
        QString(fluctus::glass::protocol::kService),
        QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForOwnerChange);
    connect(m_fluctusGlassWatcher.get(), &QDBusServiceWatcher::serviceOwnerChanged, this, &FluctusApplet::refreshGlassEffectState);
    // Seed from what is answered locally (Fluctus Glass owns a bus name, so a Fluctus Glass dock never
    // starts as Frosted), then ask KWin about third-party glass asynchronously: a blocking call here
    // stalled plasmashell's startup for up to half a second.
    const auto [state, provider] = detectGlass(fluctus::glass::GlassRequest::serviceRegistered(), false);
    m_glassEffectState = state;
    m_glassProvider = provider;
    if (state != 2) {
        refreshGlassEffectState();
    }
    // The containment can finish wiring its applets after init(); re-check once settled.
    QTimer::singleShot(0, this, &FluctusApplet::attachContainment);
}

void FluctusApplet::attachContainment() {
    Plasma::Containment *c = containment();
    if (c == m_panelContainment) {
        syncPanelBackground();
        return;
    }
    if (m_panelContainment) {
        restorePanelBackground();
        disconnect(m_panelContainment, nullptr, this, nullptr);
    }
    m_panelContainment = c;
    if (c) {
        connect(c, &Plasma::Containment::appletAdded, this, &FluctusApplet::syncPanelBackground);
        connect(c, &Plasma::Containment::appletRemoved, this, [this](Plasma::Applet *removed) {
            if (removed == this) {
                restorePanelBackground();
                return;
            }
            QTimer::singleShot(0, this, &FluctusApplet::syncPanelBackground);
        });
        connect(c, &Plasma::Applet::backgroundHintsChanged, this, [this] {
            // Someone else (e.g. the user via another widget) changed the hints while we hold
            // them hidden: treat their value as the new baseline to restore.
            if (m_panelBgApplied && m_panelContainment
                && m_panelContainment->backgroundHints() != Plasma::Types::NoBackground) {
                m_savedPanelHints = m_panelContainment->backgroundHints();
                m_panelBgApplied = false;
                syncPanelBackground();
            }
        });
    }
    syncPanelBackground();
}

int FluctusApplet::panelThickness() const {
    if (!m_panelWindow) {
        return 0;
    }
    const QVariant value = m_panelWindow->property("thickness");
    return value.isValid() ? value.toInt() : 0;
}

void FluctusApplet::setDockCrossExtent(qreal extent) {
    if (qFuzzyCompare(m_dockCrossExtent + 1.0, extent + 1.0)) {
        return;
    }
    m_dockCrossExtent = extent;
    Q_EMIT panelGeometryChanged();
}

void FluctusApplet::setPanelWindow(QObject *window) {
    if (m_panelWindow == window) {
        return;
    }
    disconnect(m_thicknessConnection);
    disconnect(m_opacityModeConnection);
    m_panelWindow = nullptr;
    // Only PanelView exposes a "thickness" property; ignore desktop/other hosts.
    if (window && window->metaObject()->indexOfProperty("thickness") >= 0) {
        m_panelWindow = window;
        const int signalIndex = window->metaObject()->indexOfSignal("thicknessChanged()");
        if (signalIndex >= 0) {
            m_thicknessConnection = connect(
                window,
                window->metaObject()->method(signalIndex),
                this,
                metaObject()->method(metaObject()->indexOfSignal("panelGeometryChanged()"))
            );
        }
        const int opacitySignal = window->metaObject()->indexOfSignal("opacityModeChanged()");
        if (opacitySignal >= 0) {
            m_opacityModeConnection = connect(
                window,
                window->metaObject()->method(opacitySignal),
                this,
                metaObject()->method(metaObject()->indexOfSignal("panelOpacityModeChanged()"))
            );
        }
    }
    Q_EMIT panelGeometryChanged();
    Q_EMIT panelOpacityModeChanged();
}

int FluctusApplet::panelOpacityMode() const {
    if (!m_panelWindow) {
        return -1;
    }
    // PanelView::OpacityMode is a Q_ENUM, so it reads back as its int value.
    bool ok = false;
    const int mode = m_panelWindow->property("opacityMode").toInt(&ok);
    return ok ? mode : -1;
}

bool FluctusApplet::setPanelOpacityMode(int mode) {
    if (!m_panelWindow || mode < 0 || mode > 2) {
        return false;
    }
    return m_panelWindow->setProperty("opacityMode", mode);
}

bool FluctusApplet::setPanelThickness(int thickness) {
    if (!m_panelWindow || thickness <= 0) {
        return false;
    }
    return m_panelWindow->setProperty("thickness", thickness);
}

namespace {
constexpr int kDefaultBlurStrength = 10; // KWin's default
KConfigGroup kwinBlurGroup() {
    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals);
    config->reparseConfiguration();
    return config->group(QStringLiteral("Effect-blur"));
}
} // namespace

int FluctusApplet::systemBlurStrength() const {
    return std::clamp(kwinBlurGroup().readEntry("BlurStrength", kDefaultBlurStrength), 1, 15);
}

void FluctusApplet::setSystemBlurStrength(int strength) {
    const int clamped = std::clamp(strength, 1, 15);
    if (clamped == systemBlurStrength()) {
        return;
    }
    KConfigGroup group = kwinBlurGroup();
    group.writeEntry("BlurStrength", clamped, KConfig::Notify);
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    group.syncNow();
#else
    group.sync();
#endif
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/Effects"),
        QStringLiteral("org.kde.kwin.Effects"),
        QStringLiteral("reconfigureEffect")
    );
    message << QStringLiteral("blur");
    QDBusConnection::sessionBus().asyncCall(message);
    Q_EMIT systemBlurStrengthChanged();
}



void FluctusApplet::refreshGlassEffectState() {
    if (fluctus::glass::GlassRequest::serviceRegistered()) {
        applyGlassState(2, kFluctusGlassId);
        return;
    }
    if (!effectInstalled(kThirdPartyGlassId)) {
        const auto [state, provider] = detectGlass(false, false);
        applyGlassState(state, provider);
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(effectsCall(QStringLiteral("isEffectLoaded"), kThirdPartyGlassId)), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<bool> reply = *call;
        const auto [state, provider] = detectGlass(false, reply.isValid() && reply.value());
        applyGlassState(state, provider);
        call->deleteLater();
    });
}

void FluctusApplet::refreshStockBlurRedundant() {
    const KSharedConfig::Ptr kwinrc = KSharedConfig::openConfig(QStringLiteral("kwinrc"), KConfig::NoGlobals);
    kwinrc->reparseConfiguration();
    const bool globalMode = kwinrc->group(QStringLiteral("Effect-fluctusglass")).readEntry("GlobalMode", false);
    const bool blurEnabled = kwinrc->group(QStringLiteral("Plugins")).readEntry("blurEnabled", true);
    const bool redundant = globalMode && blurEnabled;
    if (redundant != m_stockBlurRedundant) {
        m_stockBlurRedundant = redundant;
        Q_EMIT stockBlurRedundantChanged();
    }
}

void FluctusApplet::applyGlassState(int state, const QString &provider) {
    if (state == m_glassEffectState && provider == m_glassProvider) {
        return;
    }
    m_glassEffectState = state;
    m_glassProvider = provider;
    Q_EMIT glassEffectStateChanged();
}

void FluctusApplet::setKWinEffectEnabled(const QString &effectId, bool enabled) const {
    // Only ever touches the effect the user asked for; the session's Blur effect is left alone.
    QDBusConnection::sessionBus().asyncCall(
        effectsCall(enabled ? QStringLiteral("loadEffect") : QStringLiteral("unloadEffect"), effectId));
}

QString FluctusApplet::distroFamily() const {
    QFile osRelease(QStringLiteral("/etc/os-release"));
    if (!osRelease.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QStringLiteral("other");
    }
    QString ids;
    while (!osRelease.atEnd()) {
        const QString line = QString::fromUtf8(osRelease.readLine()).trimmed();
        if (line.startsWith(QLatin1String("ID=")) || line.startsWith(QLatin1String("ID_LIKE="))) {
            ids += QLatin1Char(' ') + line.section(QLatin1Char('='), 1).remove(QLatin1Char('"'));
        }
    }
    const QStringList tokens = ids.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.contains(QLatin1String("arch"))) {
        return QStringLiteral("arch");
    }
    if (tokens.contains(QLatin1String("gentoo"))) {
        return QStringLiteral("gentoo");
    }
    return QStringLiteral("other");
}

void FluctusApplet::openDesktopEffectsSettings() const {
    QProcess::startDetached(QStringLiteral("systemsettings"), {QStringLiteral("kcm_kwin_effects")});
}

void FluctusApplet::copyToClipboard(const QString &text) const {
    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

void FluctusApplet::setHidePanelBackground(bool hide) {
    if (m_hidePanelBackground == hide) {
        return;
    }
    m_hidePanelBackground = hide;
    syncPanelBackground();
    Q_EMIT panelBackgroundStateChanged();
}

void FluctusApplet::syncPanelBackground() {
    Plasma::Containment *c = m_panelContainment;
    bool external = false;
    if (c) {
        const auto applets = c->applets();
        for (const Plasma::Applet *applet : applets) {
            if (applet == this) {
                continue;
            }
            const QString name = applet->pluginName();
            for (const auto owner : kPanelBackgroundOwners) {
                if (name == owner) {
                    external = true;
                }
            }
        }
    }
    const bool isPanel = c
        && (c->containmentType() == Plasma::Containment::Panel
            || c->containmentType() == Plasma::Containment::CustomPanel);
    const bool want = m_hidePanelBackground && isPanel && !external;

    if (want && !m_panelBgApplied) {
        m_savedPanelHints = c->backgroundHints();
        m_panelBgApplied = true; // set before the change so our own hint signal is ignored
        c->setBackgroundHints(Plasma::Types::NoBackground);
    } else if (!want && m_panelBgApplied) {
        restorePanelBackground();
    }

    if (m_panelBgExternal != external) {
        m_panelBgExternal = external;
    }
    Q_EMIT panelBackgroundStateChanged();
}

void FluctusApplet::restorePanelBackground() {
    if (!m_panelBgApplied) {
        return;
    }
    m_panelBgApplied = false;
    if (m_panelContainment && m_panelContainment->backgroundHints() == Plasma::Types::NoBackground) {
        m_panelContainment->setBackgroundHints(m_savedPanelHints);
    }
}

void FluctusApplet::setScreenGeometry(const QRect &geometry) {
    if (m_screenGeometry == geometry) {
        return;
    }
    m_screenGeometry = geometry;
    Q_EMIT screenGeometryChanged();
}

void FluctusApplet::setNeedsAttention(bool needsAttention) {
    setStatus(needsAttention ? Plasma::Types::NeedsAttentionStatus : Plasma::Types::ActiveStatus);
}

int FluctusApplet::recommendedPanelThickness(
    qreal baseIconSize,
    qreal maxScale,
    qreal bounceRatio,
    qreal edgePadding,
    qreal topMargin
) const {
    return core::requiredPanelThickness(
        baseIconSize,
        maxScale,
        bounceRatio,
        edgePadding,
        topMargin
    );
}

QString FluctusApplet::stackIdForLauncher(const QUrl &launcherUrl) const {
    const auto result = m_stackAnchors.classify(launcherUrl);
    if (result.lookup == fluctus::storage::StackAnchors::Lookup::Missing && m_healQueue) {
        if (m_stackModel->indexOfStack(result.stackId) >= 0) {
            m_healQueue->request(result.stackId); // deferred + deduped; nothing is written here
        }
    }
    return result.stackId;
}

bool FluctusApplet::ownsStack(const QString &stackId) const {
    return m_stackModel->indexOfStack(stackId) >= 0;
}

bool FluctusApplet::isStackPinned(const QString &stackId, const QStringList &launchers) const {
    for (const QString &entry : launchers) {
        const QString target = entry.mid(fluctus::storage::StackAnchors::activityPrefixLength(entry));
        const QUrl url = target.startsWith(QLatin1Char('/')) ? QUrl::fromLocalFile(target) : QUrl(target);
        if (m_stackAnchors.stackIdForUrl(url) == stackId) {
            return true;
        }
    }
    return false;
}

QVariantMap FluctusApplet::stackInfo(const QString &stackId) const {
    const auto stack = m_stackModel->stackById(stackId);
    if (!stack) {
        return {};
    }
    QStringList apps;
    for (const std::string &app : stack->apps()) {
        apps.append(QString::fromStdString(app));
    }
    return {
        {QStringLiteral("name"), QString::fromStdString(stack->name())},
        {QStringLiteral("icon"), QString::fromStdString(stack->iconName())},
        {QStringLiteral("apps"), apps},
        {QStringLiteral("options"), m_stackModel->data(m_stackModel->index(m_stackModel->indexOfStack(stackId)),
                                                       fluctus::quick::StackListModel::StackOptionsRole)},
    };
}

QObject *FluctusApplet::stackAppsModel(const QString &stackId) {
    if (m_stackModel->indexOfStack(stackId) < 0) {
        return nullptr;
    }
    QPointer<fluctus::quick::StackAppsModel> &slot = m_stackAppsModels[stackId];
    if (!slot) {
        slot = new fluctus::quick::StackAppsModel(m_stackModel, stackId, &StackAppResolver::resolve, this);
    }
    return slot;
}

QObject *FluctusApplet::stackEditor() const {
    return m_stackEditor;
}

QObject *FluctusApplet::stackListModel() const {
    return m_stackModel;
}

QObject *FluctusApplet::appPickerModel(const QString &stackId) {
    if (m_stackModel->indexOfStack(stackId) < 0) {
        return nullptr;
    }
    QPointer<fluctus::quick::AppPickerModel> &slot = m_appPickerModels[stackId];
    if (!slot) {
        auto *picker = new fluctus::quick::AppPickerModel(AppCatalog::source(), this);
        // Keep "already added" in step with the stack, whoever changes it (page or drag-in).
        const auto syncExcluded = [this, stackId, picker] { picker->setExcludedIds(m_stackModel->appsOf(stackId)); };
        connect(m_stackModel, &QAbstractItemModel::dataChanged, picker, syncExcluded);
        connect(m_stackModel, &QAbstractItemModel::modelReset, picker, syncExcluded);
        syncExcluded();
        slot = picker;
    }
    return slot;
}

bool FluctusApplet::launchStackApp(const QString &stackId, const QString &storageId) {
    const auto stack = m_stackModel->stackById(stackId);
    if (!stack || !stack->contains(storageId.toStdString())) {
        return false;
    }
    qCDebug(lcFluctusStacks) << "launch" << storageId << "from stack" << stackId;
    return StackAppResolver::launch(storageId);
}

bool FluctusApplet::removeAppFromStack(const QString &stackId, const QString &storageId) {
    // Through the editor, like the settings page: a failed save undoes the change.
    if (!m_stackEditor->removeApp(stackId, storageId)) {
        qCWarning(lcFluctusStacks) << "could not remove" << storageId << "from stack" << stackId << ":"
                                   << m_stackEditor->lastError();
        return false;
    }
    qCDebug(lcFluctusStacks) << "removed" << storageId << "from stack" << stackId;
    return true;
}

fluctus::quick::StackDropDecision FluctusApplet::decideStackDrop(
    const QString &stackId,
    const QVariantList &urls,
    int supportedActions,
    const QStringList &formats,
    const QStringList &taskUrls
) const {
    fluctus::quick::StackDropDecision refusal;
    const auto stack = m_stackModel->stackById(stackId);
    if (!stack) {
        refusal.refused.append(QStringLiteral("unknown stack"));
        return refusal;
    }
    fluctus::quick::StackDropOffer offer;
    for (const QVariant &url : urls) {
        offer.urls.append(url.toUrl());
    }
    offer.formats = formats;
    offer.taskUrls = taskUrls;
    offer.supported = Qt::DropActions::fromInt(supportedActions);

    QStringList existing;
    for (const std::string &app : stack->apps()) {
        existing.append(QString::fromStdString(app));
    }
    const auto policy = fluctus::quick::StackDropPolicy::forThisSystem([](const QString &id) {
        return !StackAppResolver::desktopFilePath(id).isEmpty();
    });
    return policy.decide(offer, existing);
}

namespace {
QVariantMap decisionToMap(const fluctus::quick::StackDropDecision &decision, const QStringList &added) {
    return {
        {QStringLiteral("action"), static_cast<int>(decision.action)},
        {QStringLiteral("added"), added},
        {QStringLiteral("refused"), decision.refused},
    };
}
} // namespace

QVariantMap FluctusApplet::stackDropVerdict(
    const QString &stackId,
    const QVariantList &urls,
    int supportedActions,
    const QStringList &formats,
    const QStringList &taskUrls
) const {
    const auto decision = decideStackDrop(stackId, urls, supportedActions, formats, taskUrls);
    return decisionToMap(decision, decision.added);
}

QVariantMap FluctusApplet::addAppsToStack(
    const QString &stackId,
    const QVariantList &urls,
    int supportedActions,
    const QStringList &formats,
    const QStringList &taskUrls
) {
    auto decision = decideStackDrop(stackId, urls, supportedActions, formats, taskUrls);
    QStringList added;
    if (decision.action != Qt::IgnoreAction) {
        // Through the editor, like the settings page: a failed save adds nothing.
        added = m_stackEditor->addApps(stackId, decision.added);
        for (const QString &id : std::as_const(decision.added)) {
            if (!added.contains(id.trimmed())) {
                decision.refused.append(id + QStringLiteral(": could not be added"));
            }
        }
        if (added.isEmpty() && !m_stackEditor->lastError().isEmpty()) {
            qCWarning(lcFluctusStacks) << "could not add to stack" << stackId << ":" << m_stackEditor->lastError();
        }
    }
    if (added.isEmpty()) {
        decision.action = Qt::IgnoreAction;
    }
    qCDebug(lcFluctusStacks) << "drop on stack" << stackId << "action" << static_cast<int>(decision.action) << "added" << added
                            << "refused" << decision.refused;
    return decisionToMap(decision, added);
}

int FluctusApplet::dragIntentUpdate(bool enabled, int targetKind, const QString &targetId,
                                    qreal pointerOffset, bool approachesFromLowerIndex) {
    if (!m_dragClock.isValid()) {
        m_dragClock.start();
    }
    fluctus::core::DragIntentParams params;
    params.enabled = enabled;
    fluctus::core::DragIntentInput input;
    switch (targetKind) {
    case 1:
        input.targetKind = fluctus::core::DragIntentInput::TargetKind::Self;
        break;
    case 2:
        input.targetKind = fluctus::core::DragIntentInput::TargetKind::App;
        break;
    case 3:
        input.targetKind = fluctus::core::DragIntentInput::TargetKind::Stack;
        break;
    default:
        input.targetKind = fluctus::core::DragIntentInput::TargetKind::None;
        break;
    }
    input.targetId = targetId.toStdString();
    input.pointerOffset = pointerOffset;
    input.approachesFromLowerIndex = approachesFromLowerIndex;
    input.nowMs = m_dragClock.elapsed();
    return static_cast<int>(m_dragIntent.update(params, input));
}

void FluctusApplet::resetDragIntent() {
    m_dragIntent.reset();
}

QVariantMap FluctusApplet::createStackFromLaunchers(const QUrl &targetUrl, const QUrl &draggedUrl,
                                                    const QString &name) {
    if (!m_stackAnchors.stackIdForUrl(targetUrl).isEmpty() || !m_stackAnchors.stackIdForUrl(draggedUrl).isEmpty()) {
        qCWarning(lcFluctusStacks) << "a stack cannot go into a new stack";
        return {};
    }
    const auto policy = fluctus::quick::StackDropPolicy::forThisSystem([](const QString &id) {
        return !StackAppResolver::desktopFilePath(id).isEmpty();
    });
    QString reason;
    const auto targetId = policy.resolve(targetUrl.toString(), &reason);
    if (!targetId) {
        qCWarning(lcFluctusStacks) << "could not resolve the target app:" << reason;
        return {};
    }
    reason.clear();
    const auto draggedId = policy.resolve(draggedUrl.toString(), &reason);
    if (!draggedId) {
        qCWarning(lcFluctusStacks) << "could not resolve the dragged app:" << reason;
        return {};
    }
    const QString id = m_stackEditor->createStackFromApps(*targetId, *draggedId, name);
    if (id.isEmpty()) {
        qCWarning(lcFluctusStacks) << "could not create stack from apps:" << m_stackEditor->lastError();
        return {};
    }
    const auto stack = m_stackModel->stackById(id);
    if (!stack || !m_stackAnchors.writeAnchor(*stack)) {
        qCWarning(lcFluctusStacks) << "could not write the anchor of the new stack" << id;
        static_cast<void>(m_stackEditor->deleteStack(id));
        return {};
    }
    return {{QStringLiteral("stackId"), id},
            {QStringLiteral("anchorUrl"), QUrl::fromLocalFile(m_stackAnchors.anchorPath(id))}};
}

QStringList FluctusApplet::launchersWithStackPin(const QStringList &launchers,
                                                 const QString &targetUrl,
                                                 const QString &draggedUrl,
                                                 const QString &anchorUrl) const {
    std::vector<std::string> entries;
    entries.reserve(static_cast<std::size_t>(launchers.size()));
    for (const QString &entry : launchers) {
        entries.push_back(entry.toStdString());
    }
    const auto swapped = fluctus::core::swapPinsForStack(entries, targetUrl.toStdString(),
                                                         draggedUrl.toStdString(),
                                                         anchorUrl.toStdString());
    QStringList result;
    if (!swapped) {
        return result;
    }
    result.reserve(static_cast<qsizetype>(swapped->size()));
    for (const std::string &entry : *swapped) {
        result.append(QString::fromStdString(entry));
    }
    return result;
}

namespace {

// What TasksModel's LauncherUrlWithoutIcon role reports for a pin stored as `storedUrl`.
std::string resolvedLauncherUrl(std::string_view storedUrl) {
    const QString stored = QString::fromUtf8(storedUrl.data(), static_cast<qsizetype>(storedUrl.size()));
    QUrl url = TaskManager::appDataFromUrl(QUrl(stored)).url;
    if (url.hasQuery()) {
        QUrlQuery query(url);
        query.removeQueryItem(QStringLiteral("iconData"));
        url.setQuery(query);
    }
    return url.toString().toStdString();
}

std::vector<std::string> toStdStrings(const QStringList &list) {
    std::vector<std::string> result;
    result.reserve(static_cast<std::size_t>(list.size()));
    for (const QString &item : list) {
        result.push_back(item.toStdString());
    }
    return result;
}

} // namespace

QString FluctusApplet::pinEntryFor(const QStringList &launchers, const QString &tileUrl) const {
    const auto entry =
        fluctus::core::findPinEntry(toStdStrings(launchers), tileUrl.toStdString(), resolvedLauncherUrl);
    return entry ? QString::fromStdString(*entry) : QString();
}

QStringList FluctusApplet::stackablePinUrls(const QStringList &launchers) const {
    QStringList result;
    for (const std::string &url : fluctus::core::uniquePinUrls(toStdStrings(launchers), resolvedLauncherUrl)) {
        result.append(QString::fromStdString(url));
    }
    return result;
}

void FluctusApplet::pruneStackModels() {
    const auto prune = [this](auto &models) {
        for (auto it = models.begin(); it != models.end();) {
            if (m_stackModel->indexOfStack(it.key()) < 0) {
                if (it.value()) {
                    it.value()->deleteLater();
                }
                it = models.erase(it);
            } else {
                ++it;
            }
        }
    };
    prune(m_stackAppsModels);
    prune(m_appPickerModels);
}

QString FluctusApplet::readConfigString(const QString &key) const {
    return fluctus::storage::readConfigEntry(configScheme(), key).toString();
}

QStringList FluctusApplet::readConfigStringList(const QString &key) const {
    return fluctus::storage::readConfigEntry(configScheme(), key).toStringList();
}

bool FluctusApplet::writeConfigValue(const QString &key, const QVariant &value) {
    // Through the config scheme, not the property map: saving the scheme also updates
    // `Plasmoid.configuration`, which QML reads, while a C++ insert into the map would not
    // reach the file. Entries are found by name: this scheme's items live under the applet's
    // full group path, so a (group, key) lookup finds nothing.
    return fluctus::storage::writeConfigEntry(configScheme(), key, value);
}

void FluctusApplet::initStacks() {
    m_stackModel->setStacks(m_stackStore->load());
    const QVariant rawStacks = fluctus::storage::readConfigEntry(configScheme(), QStringLiteral("stacks"));
    // Debug level: enable with QT_LOGGING_RULES="fluctus.dock.stacks.debug=true" to see what loaded.
    qCDebug(lcFluctusStacks) << "stacks loaded:" << m_stackModel->rowCount()
                            << "| config scheme" << (configScheme() ? "present" : "MISSING")
                            << "| 'stacks' entry" << (rawStacks.isValid() ? "present" : "MISSING")
                            << "| raw length" << rawStacks.toString().size();
    if (rawStacks.toString().trimmed().size() > 0 && m_stackModel->rowCount() == 0) {
        qCWarning(lcFluctusStacks) << "the 'stacks' config value is not empty but no stack could be read from it;"
                                   << "it is left untouched";
    }
    static_cast<void>(m_stackAnchors.healAll(m_stackModel->stacks())); // best effort: the count is not needed

    // A pin copied from another machine or home directory names an anchor path that does not
    // exist here. Point it at the local anchor, in place (the pin order is untouched), once,
    // before TasksModel reads the list. The rewrite is idempotent and the result is written
    // only when it differs, so a settled list is never written again: no write loop.
    const QStringList launchers = readConfigStringList(QStringLiteral("launchers"));
    const QStringList fixed = m_stackAnchors.rewriteLaunchers(launchers);
    if (fixed != launchers) {
        qCDebug(lcFluctusStacks) << "pointed foreign stack anchors at the local anchor directory;"
                                << launchers.size() << "->" << fixed.size() << "launchers";
        if (!writeConfigValue(QStringLiteral("launchers"), fixed)) {
            qCWarning(lcFluctusStacks) << "could not save the rewritten launcher list";
        }
    }
}

QVariant FluctusApplet::stackAppIconFor(const QString &storageId) const {
    if (storageId.trimmed().isEmpty()) {
        return {};
    }
    return QVariant::fromValue(StackAppResolver::resolve(storageId).themeIcon);
}

QVariantMap FluctusApplet::smartLauncherState(const QString &appId, const QUrl &launcherUrl) const {
    return SmartLauncherBackend::instance().stateForApp(appId, launcherUrl.toString());
}

void FluctusApplet::highlightWindows(const QStringList &windowIds) const {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.kde.KWin"),
        QStringLiteral("/org/kde/KWin/HighlightWindow"),
        QStringLiteral("org.kde.KWin.HighlightWindow"),
        QStringLiteral("highlightWindows")
    );
    message << windowIds;
    QDBusConnection::sessionBus().asyncCall(message);
}

qreal FluctusApplet::systemAnimationSpeed() const noexcept {
    if (m_systemAnimationDurationFactor <= 0.001) {
        return 0.0;
    }
    return std::clamp(1.0 / m_systemAnimationDurationFactor, 0.1, 10.0);
}

void FluctusApplet::refreshSystemAnimationSettings() {
    auto cfg = KSharedConfig::openConfig(QStringLiteral("kdeglobals"));
    cfg->reparseConfiguration();
    const KConfigGroup kde(cfg, QStringLiteral("KDE"));
    const qreal factor = std::max(0.0, kde.readEntry(QStringLiteral("AnimationDurationFactor"), 1.0));
    if (!qFuzzyCompare(1.0 + m_systemAnimationDurationFactor, 1.0 + factor)) {
        m_systemAnimationDurationFactor = factor;
        Q_EMIT systemAnimationSettingsChanged();
    }
}

void FluctusApplet::setPopupWindow(QObject *window) {
    if (m_popupWindow == window) {
        return;
    }
    if (m_popupWindow) {
        m_popupWindow->removeEventFilter(this);
    }
    m_popupWindow = window;
    if (m_popupWindow) {
        m_popupWindow->installEventFilter(this);
    }
    if (m_popupWindowHovered) {
        m_popupWindowHovered = false;
        Q_EMIT popupWindowHoveredChanged();
    }
}

void FluctusApplet::setPopupSlideAnimation(int dockEdge, bool animated) {
    m_popupSlideEdge = dockEdge;
    m_popupSlideAnimated = animated;
    applyPopupSlideAnimation();
}

void FluctusApplet::activatePopupWindow(QObject *object) {
    QPointer<QWindow> window = qobject_cast<QWindow *>(object);
    if (!window) {
        return;
    }
    if (!KWindowSystem::isPlatformWayland()) {
        window->requestActivate();
        return;
    }
    KWaylandExtras::xdgActivationToken(window, QString()).then(this, [window](const QString &token) {
        if (!window || !window->isVisible()) {
            return;
        }
        KWindowSystem::setCurrentXdgActivationToken(token);
        KWindowSystem::activateWindow(window);
    });
}

void FluctusApplet::setTooltipPopupWindow(QObject *window) {
    if (m_tooltipPopupWindow == window) {
        return;
    }
    if (m_tooltipPopupWindow) {
        m_tooltipPopupWindow->removeEventFilter(this);
    }
    m_tooltipPopupWindow = window;
    if (m_tooltipPopupWindow) {
        m_tooltipPopupWindow->installEventFilter(this);
    }
    if (m_tooltipPopupHovered) {
        m_tooltipPopupHovered = false;
        Q_EMIT tooltipPopupHoveredChanged();
    }
}

void FluctusApplet::resetTooltipPopupHovered() {
    m_tooltipHoverNeedsMotion = true;
    m_tooltipHoverStalePos.reset();
    if (m_tooltipPopupHovered) {
        m_tooltipPopupHovered = false;
        Q_EMIT tooltipPopupHoveredChanged();
    }
}

void FluctusApplet::setTooltipPopupSlideAnimation(int dockEdge, bool animated) {
    m_tooltipPopupSlideEdge = dockEdge;
    m_tooltipPopupSlideAnimated = animated;
    applySlideAnimationForWindow(m_tooltipPopupWindow.data(), m_tooltipPopupSlideEdge, m_tooltipPopupSlideAnimated);
}

void FluctusApplet::applyPopupSlideAnimation() {
    applySlideAnimationForWindow(m_popupWindow.data(), m_popupSlideEdge, m_popupSlideAnimated);
}

void FluctusApplet::applySlideAnimationForWindow(QObject *windowObj, int dockEdge, bool animated) {
    auto *win = qobject_cast<QWindow *>(windowObj);
    if (!win || !win->handle()) {
        return;
    }
    KWindowEffects::SlideFromLocation loc = KWindowEffects::NoEdge;
    if (animated) {
        switch (dockEdge) {
        case 1:
            loc = KWindowEffects::TopEdge;
            break;
        case 2:
            loc = KWindowEffects::LeftEdge;
            break;
        case 3:
            loc = KWindowEffects::RightEdge;
            break;
        case 0:
        default:
            loc = KWindowEffects::BottomEdge;
            break;
        }
    }
    KWindowEffects::slideWindow(win, loc);
}

bool FluctusApplet::eventFilter(QObject *watched, QEvent *event) {
    const bool isGroupPopup = watched && watched == m_popupWindow;
    const bool isTooltipPopup = watched && watched == m_tooltipPopupWindow;
    if (isGroupPopup || isTooltipPopup) {
        const int slideEdge = isGroupPopup ? m_popupSlideEdge : m_tooltipPopupSlideEdge;
        const bool slideAnimated = isGroupPopup ? m_popupSlideAnimated : m_tooltipPopupSlideAnimated;
        bool &hoveredFlag = isGroupPopup ? m_popupWindowHovered : m_tooltipPopupHovered;

        switch (event->type()) {
        case QEvent::PlatformSurface: {
            const auto *pse = dynamic_cast<const QPlatformSurfaceEvent *>(event);
            if (pse && pse->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
                applySlideAnimationForWindow(watched, slideEdge, slideAnimated);
            }
            break;
        }
        case QEvent::Show: {
            applySlideAnimationForWindow(watched, slideEdge, slideAnimated);
            // PlasmaQuick::Dialog::showEvent() may set its own slide hint after our filter runs;
            // re-assert our setting right after showEvent completes.
            QPointer<QObject> target(watched);
            QTimer::singleShot(0, this, [this, target, isGroupPopup]() {
                if (!target) {
                    return;
                }
                applySlideAnimationForWindow(
                    target.data(),
                    isGroupPopup ? m_popupSlideEdge : m_tooltipPopupSlideEdge,
                    isGroupPopup ? m_popupSlideAnimated : m_tooltipPopupSlideAnimated
                );
            });
            break;
        }
        case QEvent::Expose: {
            if (auto *win = qobject_cast<QWindow *>(watched); win && win->isExposed()) {
                applySlideAnimationForWindow(watched, slideEdge, slideAnimated);
            }
            break;
        }
        case QEvent::Enter:
        case QEvent::MouseMove:
            if (isTooltipPopup && m_tooltipHoverNeedsMotion) {
                // Real motion only: a synthesized Enter or a move at the stale position is ignored.
                if (event->type() != QEvent::MouseMove) {
                    break;
                }
                const auto *move = dynamic_cast<const QMouseEvent *>(event);
                if (!move) {
                    break;
                }
                const QPointF pos = move->position();
                if (!m_tooltipHoverStalePos) {
                    m_tooltipHoverStalePos = pos;
                    break;
                }
                if (*m_tooltipHoverStalePos == pos) {
                    break;
                }
                m_tooltipHoverNeedsMotion = false;
            } else if (event->type() == QEvent::MouseMove) {
                break; // plain motion is no news while Enter/Leave track hover
            }
            if (!hoveredFlag) {
                hoveredFlag = true;
                if (isGroupPopup) {
                    Q_EMIT popupWindowHoveredChanged();
                } else {
                    Q_EMIT tooltipPopupHoveredChanged();
                }
            }
            break;
        case QEvent::Leave:
        case QEvent::Hide:
            if (isTooltipPopup && event->type() == QEvent::Hide) {
                m_tooltipHoverNeedsMotion = false;
            }
            if (hoveredFlag) {
                hoveredFlag = false;
                if (isGroupPopup) {
                    Q_EMIT popupWindowHoveredChanged();
                } else {
                    Q_EMIT tooltipPopupHoveredChanged();
                }
            }
            break;
        default:
            break;
        }
    }
    return Plasma::Applet::eventFilter(watched, event);
}

QVariantList FluctusApplet::jumpListActions(const QUrl &launcherUrl) const {
    return TaskBackend::jumpListActions(launcherUrl);
}

bool FluctusApplet::triggerJumpListAction(const QUrl &launcherUrl, const QString &actionName) const {
    return TaskBackend::triggerJumpListAction(launcherUrl, actionName);
}

QVariantList FluctusApplet::recentDocumentActions(const QUrl &launcherUrl) const {
    return TaskBackend::recentDocumentActions(launcherUrl);
}

bool FluctusApplet::openRecentDocument(const QUrl &launcherUrl, const QUrl &documentUrl) const {
    return TaskBackend::openRecentDocument(launcherUrl, documentUrl);
}

bool FluctusApplet::forgetRecentDocuments(const QUrl &launcherUrl) const {
    return TaskBackend::forgetRecentDocuments(launcherUrl);
}

void FluctusApplet::refreshDualGpuState() {
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("net.hadess.SwitcherooControl"),
        QStringLiteral("/net/hadess/SwitcherooControl"),
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("GetAll")
    );
    message << QStringLiteral("net.hadess.SwitcherooControl");

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message),
        this
    );
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        const QDBusPendingReply<QVariantMap> reply = *call;
        call->deleteLater();
        if (!reply.isValid()) {
            return;
        }
        const QVariantMap props = reply.value();
        const bool dualGpu = props.value(QStringLiteral("HasDualGpu")).toBool();
        QStringList envPairs;
        if (dualGpu) {
            const QVariant gpusVar = props.value(QStringLiteral("GPUs"));
            if (gpusVar.canConvert<QDBusArgument>()) {
                const auto arg = gpusVar.value<QDBusArgument>();
                arg.beginArray();
                while (!arg.atEnd()) {
                    QVariantMap gpu;
                    arg >> gpu;
                    if (!gpu.value(QStringLiteral("Default"), false).toBool()) {
                        envPairs = gpu.value(QStringLiteral("Environment")).toStringList();
                        break;
                    }
                }
                arg.endArray();
            }
        }
        m_discreteGpuEnv = envPairs;
        if (m_hasDualGpu != dualGpu) {
            m_hasDualGpu = dualGpu;
            Q_EMIT hasDualGpuChanged();
        }
    });
}

bool FluctusApplet::canLaunchOnDiscreteGpu(const QUrl &launcherUrl) const {
    return m_hasDualGpu && TaskBackend::canLaunchOnDiscreteGpu(launcherUrl);
}

bool FluctusApplet::launchOnDiscreteGpu(const QUrl &launcherUrl) const {
    if (!m_hasDualGpu) {
        return false;
    }
    return TaskBackend::launchOnDiscreteGpu(launcherUrl, m_discreteGpuEnv);
}

bool FluctusApplet::canConfigureApplet() const {
    const QAction *act = internalAction(QStringLiteral("configure"));
    return act && act->isEnabled() && act->isVisible();
}

void FluctusApplet::openConfigureDialog() const {
    if (QAction *act = internalAction(QStringLiteral("configure")); act && act->isEnabled()) {
        act->trigger();
    }
}

void FluctusApplet::editStack(const QString &stackId) {
    m_stackToEdit = stackId;
    Q_EMIT stackToEditChanged();
    openConfigureDialog();
}

bool FluctusApplet::canConfigurePanel() const {
    if (!m_panelContainment) {
        return false;
    }
    const QAction *act = m_panelContainment->internalAction(QStringLiteral("configure"));
    return act && act->isEnabled() && act->isVisible();
}

void FluctusApplet::togglePanelEditMode() const {
    if (!m_panelContainment) {
        return;
    }
    if (QAction *act = m_panelContainment->internalAction(QStringLiteral("configure")); act && act->isEnabled()) {
        act->trigger();
    }
}

K_PLUGIN_CLASS_WITH_JSON(FluctusApplet, "../../package/metadata.json")

} // namespace fluctus::backend

#include "FluctusApplet.moc"
