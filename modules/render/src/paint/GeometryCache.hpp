#pragma once

/// @file
/// @brief detail::GeometryCache: brings the retained geometry of a frame's panels up to date before it is drawn, and
/// says what that changed on screen (the damage) and which shaders the frame needs.

#include "paint/Renderer.hpp"
#include "paint/RetainedGeometry.hpp"

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace affresco {

class Panel;

namespace detail {

/// @brief What refreshing a frame's geometry found.
struct Refreshed {
	std::optional<Rect> damage; ///< What changed on screen, in window units, besides what the window reported.
	bool shapes = false;        ///< A shown panel draws shapes: the frame needs the shader with shapes.
	bool color = false;         ///< A shown panel uses colour pages: the frame needs the shader with colour glyphs.
	bool transformed = false;   ///< A shown panel has a transform: the frame may clip with the stencil.
};

/// @brief Keeps each panel's recorded drawing up to date, frame after frame.
///
/// It visits only the panels that changed (their paint dirty bits) and those a layout pass laid out since the last
/// refresh (their pass stamp): a panel the pass skipped, and its subtree, can't have moved. A visited panel is recorded
/// again when it changed or when what its drawing depends on (its frame, bounds, clip, scroll) did; its old and new
/// areas (bounds and what it drew) are damage. A panel no longer shown is damage where it was. Which shaders the frame
/// needs is gathered from the whole tree, so a frame drawn only where it changed uses the shaders a full frame would.
///
/// One per renderer; main thread only. Panels own their geometry (Panel::geometry_), so a panel that is gone takes
/// its geometry with it (the window reports where it was).
class GeometryCache {
public:
	/// @brief Brings a frame's geometry up to date.
	/// @param frame The frame, laid out.
	/// @param pixelScale Framebuffer pixels per window unit of what it is drawn into: text is recorded from its fonts'
	/// rasters at that scale (Font::rasterAt()), and a frame at another raster scale records every panel again.
	/// @return The damage it found, and the shaders the frame needs.
	Refreshed refresh(const Frame& frame, float pixelScale = 1.0f);

private:
	/// @brief Refreshes a root (the tree, an overlay or the tooltip) if it needs a visit.
	/// @param root The root.
	/// @param window The window's area, which clips it.
	void refreshRoot(Panel& root, const Rect& window);
	/// @brief Adds the shaders a root's subtree draws with.
	/// @param result Where they go.
	/// @param root The root, refreshed.
	static void addShaders(Refreshed& result, const Panel& root) noexcept;
	/// @brief A panel's geometry, made with a new id the first time.
	/// @param panel The panel.
	/// @return Its geometry.
	static PanelGeometry& geometryOf(Panel& panel);
	/// @brief Whether a visited panel must be recorded again, or at least checked: everything is, it moved, it changed
	/// or was laid out since the last refresh, or it was never recorded.
	/// @param panel The panel.
	/// @param geometry Its geometry.
	/// @param moved Its place on screen changed.
	[[nodiscard]] bool needsRecord(const Panel& panel, const PanelGeometry& geometry, bool moved) const noexcept;
	/// @brief Refreshes a panel, then the children that need it, and gathers the subtree's shaders.
	/// @param panel The panel.
	/// @param outerClip What clips it: its parent's bounds, or the window for roots and overlays (in its layout space).
	/// @param parentWorld Where its parent's drawing goes on screen (the identity for roots and overlays).
	/// @param moved An ancestor's place on screen changed: every panel below is visited.
	void refreshTree(Panel& panel, const Rect& outerClip, const Affine2& parentWorld, bool moved);
	/// @brief Refreshes a shown panel's children that need it, and gathers its subtree's shaders.
	/// @param panel The panel.
	/// @param geometry Its geometry, refreshed.
	/// @param moved Its place on screen changed: every child is visited.
	void refreshChildren(Panel& panel, PanelGeometry& geometry, bool moved);
	/// @brief Refreshes a child's subtree, clipped by its parent's bounds.
	/// @param parent The parent.
	/// @param child The child.
	/// @param parentWorld Where the parent's drawing goes on screen.
	/// @param moved The parent's place on screen changed.
	void refreshChild(const Panel& parent, Panel& child, const Affine2& parentWorld, bool moved);
	/// @brief Records a panel again if it changed, or what its drawing depends on did; moves it if only its place on
	/// screen did.
	/// @param panel The panel.
	/// @param outerClip What clips it.
	/// @param geometry Its geometry.
	/// @param world Where its drawing goes on screen now.
	void refreshPanel(Panel& panel, const Rect& outerClip, PanelGeometry& geometry, const Affine2& world);
	/// @brief Whether a panel needs a visit: it or a descendant changed, or a layout pass laid it out since the last
	/// refresh.
	/// @param panel The panel.
	/// @return true if so.
	[[nodiscard]] bool needsVisit(const Panel& panel) const noexcept;
	/// @brief Adds the old areas of the overlays and the tooltip when the set drawn above the tree changed (one closed,
	/// another opened, their order).
	/// @param frame The frame.
	void compareOverlays(const Frame& frame);

	std::uint64_t lastPass_ = 0;        ///< The layout pass at the last refresh: panels laid out after it are visited.
	std::uint64_t generation_ = 0;      ///< The paint generation at the last refresh.
	bool all_ = true;                   ///< This refresh visits and records everything (a new generation).
	std::optional<Rect> damage_;        ///< This refresh's damage.
	std::uint64_t frameGeneration_ = 0; ///< This refresh's generation, for the panels' keys.
	float scale_ = 1.0f;                ///< The raster scale of the last refresh (Font::rasterScaleFor()).
	std::uint64_t changes_ = 0; ///< Panels recorded again or hidden, counted: tells cached subtrees they changed.
	/// @brief The overlays and tooltip drawn last time, in order, with the area they took (never dereferenced).
	std::vector<std::pair<const Panel*, Rect>> above_;
};

/// @brief What a panel can reach on screen: its bounds (its children are clipped to them) and what it drew (its shadow
/// may fall outside its bounds).
/// @param bounds Its bounds.
/// @param record What it drew.
/// @return The area.
[[nodiscard]] Rect reachOf(const Rect& bounds, const PaintRecord& record) noexcept;

/// @brief What a panel can reach on screen, through its transform: the bounding box of reachOf() when it is drawn
/// turned, scaled or skewed.
/// @param geometry Its geometry, recorded.
/// @return The area, in window units.
[[nodiscard]] Rect screenReachOf(const PanelGeometry& geometry) noexcept;

} // namespace detail
} // namespace affresco
