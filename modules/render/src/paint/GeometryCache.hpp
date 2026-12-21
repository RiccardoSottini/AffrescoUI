#pragma once

/// @file
/// detail::GeometryCache: brings the retained geometry of a frame's panels up to date before it is drawn, and
/// says what that changed on screen (the damage) and which shaders the frame needs.

#include "paint/Renderer.hpp"
#include "paint/RetainedGeometry.hpp"

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace affresco {

class Panel;
struct Presentation;

namespace detail {

/// What refreshing a frame's geometry found.
struct Refreshed {
	std::optional<Rect> damage; ///< What changed on screen, in window units, besides what the window reported.
	bool shapes = false;        ///< A shown panel draws shapes: the frame needs the shader with shapes.
	bool color = false;         ///< A shown panel uses colour pages: the frame needs the shader with colour glyphs.
	bool materials = false;     ///< A shown panel draws a material: the frame needs the material shader.
	bool glass = false;         ///< A shown panel draws glass: the frame may blur what is behind it.
	bool transformed = false;   ///< A shown panel has a transform: the frame may clip with the stencil.
	bool presented = false;     ///< A shown panel has a presentation that is not idle (Panel::presentation()).
};

/// Keeps each panel's recorded drawing up to date, frame after frame.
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
	/// Brings a frame's geometry up to date.
	/// @param frame The frame, laid out.
	/// @param pixelScale Framebuffer pixels per window unit of what it is drawn into: text is recorded from its fonts'
	/// rasters at that scale (Font::rasterAt()), and a frame at another raster scale records every panel again.
	/// @return The damage it found, and the shaders the frame needs.
	Refreshed refresh(const Frame& frame, float pixelScale = 1.0f);

private:
	/// Refreshes a root (the tree, an overlay or the tooltip) if it needs a visit.
	/// @param root The root.
	/// @param window The window's area, which clips it.
	void refreshRoot(Panel& root, const Rect& window);
	/// Adds the shaders a root's subtree draws with.
	/// @param result Where they go.
	/// @param root The root, refreshed.
	static void addShaders(Refreshed& result, const Panel& root) noexcept;
	/// A panel's geometry, made with a new id the first time.
	/// @param panel The panel.
	/// @return Its geometry.
	static PanelGeometry& geometryOf(Panel& panel);
	/// Whether a visited panel must be recorded again, or at least checked: everything is, it moved, it changed
	/// or was laid out since the last refresh, or it was never recorded.
	/// @param panel The panel.
	/// @param geometry Its geometry.
	/// @param moved Its place on screen changed.
	[[nodiscard]] bool needsRecord(const Panel& panel, const PanelGeometry& geometry, bool moved) const noexcept;
	/// Refreshes a panel, then the children that need it, and gathers the subtree's shaders.
	/// @param panel The panel.
	/// @param outerClip What clips it: its parent's bounds, or the window for roots and overlays (in its layout space).
	/// @param parentWorld Where its parent's drawing goes on screen (the identity for roots and overlays).
	/// @param moved An ancestor's place on screen changed: every panel below is visited.
	void refreshTree(Panel& panel, const Rect& outerClip, const Affine2& parentWorld, bool moved);
	/// Refreshes a panel's own record: takes its presentation, then records it again if that or anything else needs it.
	/// @param panel The panel.
	/// @param outerClip What clips it.
	/// @param geometry Its geometry.
	/// @param shown Its presentation, or null when it has none that isn't idle.
	/// @param world Where its drawing goes on screen now.
	/// @param moved Its place on screen changed.
	/// @return Whether its children are clipped otherwise now (its box changed): they are to be recorded again.
	bool refreshOwn(Panel& panel, const Rect& outerClip, PanelGeometry& geometry, const Presentation* shown,
	                const Affine2& world, bool moved);
	/// Refreshes a shown panel's children that need it, and gathers its subtree's shaders.
	/// @param panel The panel.
	/// @param geometry Its geometry, refreshed.
	/// @param moved Its place on screen changed: every child is visited.
	void refreshChildren(Panel& panel, PanelGeometry& geometry, bool moved);
	/// Refreshes a child's subtree, clipped by its parent's bounds.
	/// @param parent The parent.
	/// @param child The child.
	/// @param parentWorld Where the parent's drawing goes on screen.
	/// @param moved The parent's place on screen changed.
	void refreshChild(const Panel& parent, Panel& child, const Affine2& parentWorld, bool moved);
	/// Records a panel again if it changed, or what its drawing depends on did; moves it if only its place on
	/// screen did.
	/// @param panel The panel.
	/// @param outerClip What clips it.
	/// @param geometry Its geometry.
	/// @param world Where its drawing goes on screen now.
	void refreshPanel(Panel& panel, const Rect& outerClip, PanelGeometry& geometry, const Affine2& world);
	/// Whether a panel needs a visit: it or a descendant changed, or a layout pass laid it out since the last
	/// refresh.
	/// @param panel The panel.
	/// @return true if so.
	[[nodiscard]] bool needsVisit(const Panel& panel) const noexcept;
	/// Takes a panel's presentation into its geometry: an opacity or flight that changed is damage over its
	/// subtree's reach, and a look that changed gets a new version, so the panel is recorded again. A panel with no
	/// presentation, now or before, is left as it is.
	/// @param panel The panel.
	/// @param geometry Its geometry.
	/// @param shown Its presentation, or null when it has none that isn't idle.
	/// @return Whether its look changed: it is to be recorded again.
	bool present(const Panel& panel, PanelGeometry& geometry, const Presentation* shown);
	/// Takes a panel's look into its geometry, with a new version when it changed.
	/// @param geometry The panel's geometry.
	/// @param look The look its presentation gives, or none.
	/// @return Whether it changed.
	bool takeLook(PanelGeometry& geometry, const std::optional<PaintLook>& look);
	/// Adds what a subtree reaches on screen to the damage: each shown panel's recorded reach, its overlays' included
	/// (they take its opacity).
	/// @param panel The subtree's top.
	void addSubtreeReach(const Panel& panel);
	/// Adds the old areas of the overlays and the tooltip when the set drawn above the tree changed (one closed,
	/// another opened, their order).
	/// @param frame The frame.
	void compareOverlays(const Frame& frame);

	Rect window_{};                     ///< The window, on screen, at this refresh.
	std::uint64_t lastPass_ = 0;        ///< The layout pass at the last refresh: panels laid out after it are visited.
	std::uint64_t generation_ = 0;      ///< The paint generation at the last refresh.
	bool all_ = true;                   ///< This refresh visits and records everything (a new generation).
	/// A panel recorded a material: from then on, the subtrees tell where materials and glass are.
	bool materials_ = false;
	std::optional<Rect> damage_;        ///< This refresh's damage.
	std::uint64_t frameGeneration_ = 0; ///< This refresh's generation, for the panels' keys.
	float scale_ = 1.0f;                ///< The raster scale of the last refresh (Font::rasterScaleFor()).
	std::uint64_t changes_ = 0; ///< Panels recorded again or hidden, counted: tells cached subtrees they changed.
	std::uint64_t lookVersion_ = 0; ///< The last PanelGeometry::lookVersion given.
	/// The overlays and tooltip drawn last time, in order, with the area they took (never dereferenced).
	std::vector<std::pair<const Panel*, Rect>> above_;
};

/// What a panel can reach on screen: its bounds (its children are clipped to them) and what it drew (its shadow
/// may fall outside its bounds).
/// @param bounds Its bounds.
/// @param record What it drew.
/// @return The area.
[[nodiscard]] Rect reachOf(const Rect& bounds, const PaintRecord& record) noexcept;

/// What a panel can reach on screen, through its transform: the bounding box of reachOf() when it is drawn
/// turned, scaled or skewed.
/// @param geometry Its geometry, recorded.
/// @return The area, in window units.
[[nodiscard]] Rect screenReachOf(const PanelGeometry& geometry) noexcept;

/// A panel's presentation, if it has one that changes how it is drawn.
/// @param panel The panel.
/// @return Its presentation; null when it has none or it is idle.
[[nodiscard]] const Presentation* presentationOf(const Panel& panel) noexcept;

/// What clips a panel's children: its child clip, grown to the box it is drawn in while a morph resizes it, so its
/// children, laid out at its new size, keep showing where it still is.
/// @param panel The panel.
/// @return The clip, in its parent's space as Panel::childClip() is.
[[nodiscard]] Rect childrenClip(const Panel& panel) noexcept;

/// What clips a child, in its own space: its parent's childrenClip(). A child drawn in a box of its presentation's
/// sees it past its offset, so it stays where the parent is drawn; one in flight sees the window, its only clip.
/// @param parent The parent.
/// @param child The child.
/// @param window The window, on screen.
/// @param parentWorld Where the parent's drawing goes on screen.
/// @return The clip, bounding the transformed one when the child is transformed (or boxed, and moved).
[[nodiscard]] Rect outerClipOf(const Panel& parent, const Panel& child, const Rect& window,
                               const Affine2& parentWorld) noexcept;

/// Where a panel's drawing goes on screen: its parent's, its presentation's offset (in its parent's space), then
/// its own transform.
/// @param panel The panel.
/// @param parentWorld Its parent's (the identity for a tree's top).
/// @param shown Its presentation, or null.
/// @return The transform.
[[nodiscard]] Affine2 worldOf(const Panel& panel, const Affine2& parentWorld, const Presentation* shown) noexcept;

/// What a presentation changes in a panel's own drawing.
/// @param shown The presentation.
/// @return Its look; std::nullopt when it changes none of it.
[[nodiscard]] std::optional<PaintLook> lookOf(const Presentation& shown);

} // namespace detail
} // namespace affresco
