#pragma once

#include "core/AxisGeometry.hpp"
#include "core/BouncePhysics.hpp"
#include "core/DampedSpring.hpp"
#include "core/MagnificationCurves.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fluctus::core {

struct DockConfig {
    double baseIconSize{48.0};
    double iconSpacing{6.0};
    double maxScale{1.8};
    double influenceRadiusIcons{2.5}; // R = influenceRadiusIcons * (baseIconSize + iconSpacing)
    MagnificationCurve curve{MagnificationCurve::RaisedCosine};
    double hoverSpringOmega{22.0};
    double hoverSpringZeta{1.0};
    double slotSpringOmega{24.0};
    double slotSpringZeta{1.0};
    double bounceRatio{0.55};
    double animationSpeed{1.0};
    bool reducedMotion{false};
    double edgePadding{6.0};
    double pillPaddingPrimary{10.0};
    double pillPaddingCross{6.0};
    double topMargin{6.0};
    double devicePixelRatio{1.0};
    bool bounceEnabled{true};
    bool magnificationEnabled{true};
    bool editModeFrozen{false};
    bool autoScaleToPanel{false};
    double panelIconRatio{0.65};
    double maxZoomPanelRatio{1.0};
    double iconSpacingRatio{0.15};
    bool clampToContainer{true};
    AxisGeometry axis{};

    [[nodiscard]] double pitch() const noexcept {
        return baseIconSize + iconSpacing;
    }

    [[nodiscard]] double influenceRadius() const noexcept {
        return std::max(1.0, influenceRadiusIcons * pitch());
    }

    [[nodiscard]] double effectiveMaxScale() const noexcept {
        if (!magnificationEnabled || editModeFrozen || reducedMotion || maxScale <= 1.0) {
            return 1.0;
        }
        return maxScale;
    }

    [[nodiscard]] double delegateLogicalSize() const noexcept {
        return std::ceil(baseIconSize * std::max(1.0, maxScale));
    }

    [[nodiscard]] double sideSlack() const noexcept {
        return maxSideSlack(curve, std::max(1.0, maxScale), influenceRadius());
    }

    [[nodiscard]] int recommendedPanelThickness() const noexcept {
        return requiredPanelThickness(
            baseIconSize,
            std::max(1.0, maxScale),
            bounceEnabled ? bounceRatio : 0.0,
            edgePadding,
            topMargin
        );
    }
};

struct DockSlotLayout {
    std::uint64_t id{0};
    bool ghost{false};
    double weight{1.0};           // [0, 1] insertion/removal weight
    double restingStart{0.0};     // Canonical resting interval [a_i, b_i]
    double restingEnd{0.0};
    double displayStart{0.0};     // Canonical magnified interval [X(a_i), X(b_i)]
    double displayEnd{0.0};
    double primaryCenter{0.0};    // Container-space primary center
    double scale{1.0};            // Uniform visual scale S_i (>= 1.0)
    double delegateScale{1.0};    // Transform scale for fixed-size delegate: S_i / (delegateSize / s0)
    double bounceOffset{0.0};     // Cross-axis bounce offset (>= 0)
    Vec2 delegateTopLeft{};       // Container-space top-left for setPosition()
    Rect restingRect{};           // Container-space static resting rect (for KWin minimize geometry)
    Rect displayRect{};           // Container-space live visual rect (for hit-testing)
};

struct DockFrame {
    double restingLength{0.0};    // Sum of resting icon widths + gaps
    double implicitPrimary{0.0};  // Resting length + 2 * (pillPaddingPrimary + sideSlack)
    double implicitCross{0.0};    // Recommended panel thickness
    double hoverAlpha{0.0};       // Smoothed engagement factor in [0, 1]
    Rect pillRect{};              // Visible dock pill background rect in container space
    Rect hoverHullRect{};         // Active hover engagement hull in container space
    std::vector<DockSlotLayout> items;
};

/// Pure C++23 macOS dock physics and layout engine.
/// Zero QtQuick dependency — fully testable in headless unit tests.
class DockPhysicsEngine {
public:
    DockPhysicsEngine() = default;

    void setConfig(const DockConfig &config) noexcept;
    [[nodiscard]] const DockConfig &config() const noexcept { return m_config; }

    /// Structural slot management (active slots + ghost slots on removal).
    /// Returns the assigned stable slot ID.
    std::uint64_t insertSlot(std::size_t activeIndex, bool animate = true);
    void removeSlot(std::size_t activeIndex, bool animate = true);
    bool removeSlotById(std::uint64_t slotId, bool animate = true);
    bool reviveSlotById(std::uint64_t slotId, bool snapWeight = false);
    void moveSlot(
        std::size_t fromActiveIndex,
        std::size_t toActiveIndex,
        double containerWidth = 0.0,
        double containerHeight = 0.0
    );
    void reorderActiveSlots(
        const std::vector<std::uint64_t> &orderedActiveIds,
        double containerWidth = 0.0,
        double containerHeight = 0.0
    );
    void clearSlots();

    void setSlotBouncing(std::size_t activeIndex, bool bouncing);
    void setSlotBouncingById(std::uint64_t slotId, bool bouncing);

    [[nodiscard]] std::size_t activeSlotCount() const noexcept;
    [[nodiscard]] std::size_t totalSlotCount() const noexcept { return m_slots.size(); }

    /// Pointer / drag interaction in container coordinates.
    void updatePointer(Vec2 containerPoint, double containerWidth, double containerHeight);
    void clearPointer();
    [[nodiscard]] bool isPointerEngaged() const noexcept { return m_pointerEngaged; }

    /// Compute the resting-space insertion index for drag-and-drop (immune to zoom thrashing).
    [[nodiscard]] std::size_t restingInsertionIndex(
        Vec2 containerPoint,
        double containerWidth,
        double containerHeight
    ) const noexcept;

    /// Active slot index whose resting icon square contains `containerPoint`, or -1 when the
    /// point is in a gap between icons, outside the row, or the dock is empty. Pure resting
    /// geometry (same layout as `restingInsertionIndex`, so magnification and ghost slots never
    /// shift the hit zones); the cross axis spans the resting icon, `edgePadding` from the edge.
    /// `coreFraction` (0..1] narrows the hit zone along the dock to the middle of the icon.
    [[nodiscard]] int restingSlotAt(
        Vec2 containerPoint,
        double containerWidth,
        double containerHeight,
        double coreFraction = 1.0
    ) const noexcept;

    /// Pointer offset from the centre of the resting slot under it, in icon widths:
    /// -0.5 at the slot's lower-index edge, 0 at its centre, +0.5 at its higher-index edge.
    /// Same hit test as `restingSlotAt` with coreFraction 1.0; NaN where that returns -1
    /// (gaps, outside the row, outside the icon square across the dock).
    [[nodiscard]] double restingSlotOffset(
        Vec2 containerPoint,
        double containerWidth,
        double containerHeight
    ) const noexcept;

    /// Compute the drag-reorder target slot index with boundary hysteresis so dragging
    /// across slot boundaries never oscillates back and forth.
    [[nodiscard]] std::size_t restingDragTargetIndex(
        Vec2 containerPoint,
        double containerWidth,
        double containerHeight,
        int currentIndex
    ) const noexcept;

    /// Compute a thin indicator rect at the resting insertion boundary `insertionIndex`
    /// for rendering a visual drop/reorder guide.
    [[nodiscard]] Rect insertionIndicatorRect(
        std::size_t insertionIndex,
        double containerWidth,
        double containerHeight
    ) const noexcept;

    /// Advance springs and bounce physics by `dt` seconds.
    /// Returns true if any visual state changed or animations are still active.
    bool step(double dt, double containerWidth, double containerHeight);

    /// True when all springs and bounces have settled and the animation loop can stop (0% idle CPU).
    [[nodiscard]] bool isSettled() const noexcept;

    /// Compute the current frame layout for the given container dimensions.
    [[nodiscard]] DockFrame computeFrame(double containerWidth, double containerHeight) const;

    /// Evaluate the continuous resting-space density integral X(r) at canonical coordinate r.
    [[nodiscard]] double mapCanonicalCoordinate(double r, double pointerCanonical, double alpha) const noexcept;

    /// Effective icon base size and delegate logical size for a given container size
    /// (accounts for autoScaleToPanel and panel cross/primary clamping).
    [[nodiscard]] double effectiveBaseIconSize(double containerWidth, double containerHeight) const noexcept;
    [[nodiscard]] double effectiveIconSpacing(double containerWidth, double containerHeight) const noexcept;
    [[nodiscard]] double effectiveMaxScaleForContainer(double containerWidth, double containerHeight) const noexcept;
    [[nodiscard]] double effectiveDelegateLogicalSize(double containerWidth, double containerHeight) const noexcept;

    /// The same metrics once every slot spring has reached its target. They change only on
    /// structural events (slot inserted or removed, config, container), never per frame.
    [[nodiscard]] double settledBaseIconSize(double containerWidth, double containerHeight) const noexcept;
    [[nodiscard]] double settledDelegateLogicalSize(double containerWidth, double containerHeight) const noexcept;

    /// The logical size the delegates were actually given (0: assume the live metrics).
    /// computeFrame() scales and positions every delegate for this size.
    void setDelegateBoxSize(double size) noexcept;
    [[nodiscard]] double delegateBoxSize() const noexcept { return m_delegateBoxSize; }

private:
    struct ResolvedMetrics {
        double baseIconSize{48.0};
        double iconSpacing{6.0};
        double maxScale{1.8};
        double influenceRadius{135.0};
        double delegateLogicalSize{87.0};
    };

    struct InternalSlot {
        std::uint64_t id{0};
        bool ghost{false};
        DampedSpring weightSpring{};
        DampedSpring reorderOffsetSpring{};
        BounceState bounce{};
    };

    enum class WeightSource : std::uint8_t {
        Live,    // current spring values (layout of the frame being drawn)
        Settled, // spring targets (the layout the dock is heading to)
    };

    [[nodiscard]] double totalSlotWeight(WeightSource source) const noexcept;
    [[nodiscard]] ResolvedMetrics resolveMetrics(
        double containerWidth,
        double containerHeight,
        WeightSource source = WeightSource::Live
    ) const noexcept;
    [[nodiscard]] double mapCanonicalCoordinateWith(
        double r,
        double pointerCanonical,
        double alpha,
        const ResolvedMetrics &metrics
    ) const noexcept;
    [[nodiscard]] double computeRestingLength(const ResolvedMetrics &metrics) const noexcept;
    [[nodiscard]] double dockOriginPrimary(double containerPrimary, double restingLength) const noexcept;
    [[nodiscard]] double availableBounceHeadroom(double containerCross, const ResolvedMetrics &metrics) const noexcept;
    [[nodiscard]] std::size_t findActiveInternalIndex(std::size_t activeIndex) const noexcept;

    DockConfig m_config{};
    std::vector<InternalSlot> m_slots;
    std::uint64_t m_nextId{1};

    DampedSpring m_hoverSpring{};
    bool m_pointerEngaged{false};
    double m_pointerCanonical{0.0};
    bool m_hasPointerCanonical{false};
    bool m_dirty{true};
    // Container of the last step(): isSettled() resolves the same metrics (and so the same settle
    // thresholds) as step(), or the driver could stop with the hover spring just short of rest.
    double m_lastContainerWidth{0.0};
    double m_lastContainerHeight{0.0};
    double m_delegateBoxSize{0.0};
};

} // namespace fluctus::core
