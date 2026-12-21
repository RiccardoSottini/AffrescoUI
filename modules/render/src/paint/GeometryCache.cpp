/// @file
/// detail::GeometryCache: the panels that changed or moved recorded again, the damage they make, and the
/// shaders the frame needs.

#include "paint/GeometryCache.hpp"
#include "paint/PaintCounters.hpp"
#include "paint/PaintRecorder.hpp"

#include "affresco/render/Font.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Panel.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

namespace affresco::detail {

namespace {

/// A new PanelGeometry id, never given before (main thread only).
/// @return The id.
std::uint64_t nextGeometryId() noexcept {
	static std::uint64_t last = 0; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): the counter itself
	return ++last;
}

/// Adds what a child's subtree draws to its parent's.
/// @param into The parent's geometry.
/// @param below The child's.
/// @param transformed Whether the child has a transform of its own.
void addSubtree(PanelGeometry& into, const PanelGeometry& below, bool transformed) noexcept {
	into.subtreeShapes = into.subtreeShapes || below.subtreeShapes;
	into.subtreeColor = into.subtreeColor || below.subtreeColor || below.cached; // a cached child is a colour quad
	into.subtreeTransformed = into.subtreeTransformed || below.subtreeTransformed || transformed;
	into.subtreePresented = into.subtreePresented || below.subtreePresented || below.presented;
}

/// Adds where a child's subtree draws materials and glass to its parent's.
/// @param into The parent's geometry.
/// @param below The child's.
void addMaterials(PanelGeometry& into, const PanelGeometry& below) noexcept {
	into.subtreeMaterials = into.subtreeMaterials || below.subtreeMaterials;
	into.subtreeGlass = into.subtreeGlass || below.subtreeGlass;
}

/// Whether a panel is drawn in a box of its presentation's, which clips its children (childrenClip()).
/// @param geometry The panel's geometry.
/// @return Whether its look has a box.
bool boxed(const PanelGeometry& geometry) noexcept { return geometry.look && geometry.look->box; }

} // namespace

Rect reachOf(const Rect& bounds, const PaintRecord& record) noexcept {
	return record.extent ? unite(bounds, *record.extent) : bounds;
}

Rect screenReachOf(const PanelGeometry& geometry) noexcept {
	const Rect reach = reachOf(geometry.key.bounds, geometry.record);
	return geometry.world.isIdentity() ? reach : geometry.world.boundingBox(reach);
}

const Presentation* presentationOf(const Panel& panel) noexcept {
	if(!panel.hasPresentation()) return nullptr;
	const Presentation& shown = std::as_const(panel).presentation(); // the const one: reading it marks nothing
	return shown.idle() ? nullptr : &shown;
}

Rect childrenClip(const Panel& panel) noexcept {
	const Presentation* shown = presentationOf(panel);
	return shown && shown->box ? unite(panel.childClip(), *shown->box) : panel.childClip();
}

// A transformed child's shadow is clipped in its own space: the box of its parent's bounds seen from there. A box is
// clipped where it is drawn, past the offset: a box changes every frame, so its panel is recorded again anyway
Rect outerClipOf(const Panel& parent, const Panel& child, const Rect& window, const Affine2& parentWorld) noexcept {
	const Presentation* shown = presentationOf(child);
	const bool boxed = shown && shown->box;
	const bool flight = boxed && shown->flight;
	const Rect clip = flight ? window : childrenClip(parent);
	const Affine2 own = boxed ? worldOf(child, flight ? parentWorld : Affine2{}, shown)
	                          : (child.isTransformed() ? child.localTransform() : Affine2{});
	if(own.isIdentity()) return clip;
	const std::optional<Affine2> inverse = own.inverse();
	return inverse ? inverse->boundingBox(clip) : clip;
}

Affine2 worldOf(const Panel& panel, const Affine2& parentWorld, const Presentation* shown) noexcept {
	const Affine2 moved = shown && (shown->dx != 0.0f || shown->dy != 0.0f)
	                          ? parentWorld * Affine2::translation({shown->dx, shown->dy})
	                          : parentWorld;
	return panel.isTransformed() ? moved * panel.localTransform() : moved;
}

std::optional<PaintLook> lookOf(const Presentation& shown) {
	PaintLook look{shown.box, shown.background, shown.foreground, shown.border, shown.radius, shown.borderWidth};
	if(look == PaintLook{}) return std::nullopt;
	return look;
}

Refreshed GeometryCache::refresh(const Frame& frame, float pixelScale) {
	const float scale = Font::rasterScaleFor(pixelScale);
	all_ = frame.paintGeneration != generation_ || scale != scale_;
	scale_ = scale;
	frameGeneration_ = frame.paintGeneration;
	damage_.reset();

	const Rect window{0.0f, 0.0f, static_cast<float>(frame.width), static_cast<float>(frame.height)};
	window_ = window;
	refreshRoot(frame.root, window);
	for(Panel* overlay : frame.overlays) refreshRoot(*overlay, window);
	if(frame.tooltip) refreshRoot(*frame.tooltip, window);
	compareOverlays(frame);

	// The shaders a full frame would use: what the tree, the overlays and the tooltip draw
	Refreshed result{damage_};
	addShaders(result, frame.root);
	for(const Panel* overlay : frame.overlays) addShaders(result, *overlay);
	if(frame.tooltip) addShaders(result, *frame.tooltip);

	lastPass_ = frame.layoutPass;
	generation_ = frame.paintGeneration;
	return result;
}

void GeometryCache::refreshRoot(Panel& root, const Rect& window) {
	if(needsVisit(root)) refreshTree(root, window, {}, false);
}

void GeometryCache::addShaders(Refreshed& result, const Panel& root) noexcept {
	if(const PanelGeometry* geometry = root.geometry_.get()) {
		result.shapes = result.shapes || geometry->subtreeShapes;
		result.color = result.color || geometry->subtreeColor || geometry->cached;
		result.materials = result.materials || geometry->subtreeMaterials;
		result.glass = result.glass || geometry->subtreeGlass;
		result.transformed = result.transformed || geometry->subtreeTransformed || !geometry->world.isIdentity();
		// A presented subtree may clip a child drawn moved with the stencil
		const bool presented = geometry->presented || geometry->subtreePresented;
		result.transformed = result.transformed || presented;
		result.presented = result.presented || presented;
	}
}

bool GeometryCache::needsVisit(const Panel& panel) const noexcept {
	return all_ || panel.paintStale_ || panel.paintBelow_ || panel.layoutPass_ > lastPass_ || !panel.geometry_;
}

bool GeometryCache::needsRecord(const Panel& panel, const PanelGeometry& geometry, bool moved) const noexcept {
	return all_ || moved || panel.paintStale_ || panel.layoutPass_ > lastPass_ || !geometry.recorded;
}

PanelGeometry& GeometryCache::geometryOf(Panel& panel) {
	if(!panel.geometry_) {
		panel.geometry_ = std::make_unique<PanelGeometry>();
		panel.geometry_->id = nextGeometryId();
	}
	return *panel.geometry_;
}

void GeometryCache::refreshTree(Panel& panel, const Rect& outerClip, const Affine2& parentWorld, bool moved) {
	PanelGeometry& geometry = geometryOf(panel);
	const std::uint64_t changesBefore = changes_;
	const bool marked = panel.paintStale_ || panel.paintBelow_;
	const Presentation* shown = presentationOf(panel);
	const Affine2 world = worldOf(panel, parentWorld, shown);
	moved = moved || geometry.world != world;
	const bool reclipped = refreshOwn(panel, outerClip, geometry, shown, world, moved);

	// A hidden panel draws no child: it was damage where it reached, which holds its children
	geometry.subtreeShapes = geometry.subtreeColor = geometry.subtreeTransformed = geometry.subtreePresented = false;
	geometry.subtreeMaterials = geometry.subtreeGlass = false;
	if(panel.shown_) refreshChildren(panel, geometry, moved || reclipped);
	// A cached subtree is drawn again into its texture when anything in it was recorded again or marked
	if(panel.isComposited() && (all_ || marked || changes_ != changesBefore)) ++geometry.subtreeVersion;
	geometry.cached = panel.shown_ && panel.isComposited();
	panel.paintStale_ = panel.paintBelow_ = false;
}

bool GeometryCache::refreshOwn(Panel& panel, const Rect& outerClip, PanelGeometry& geometry, const Presentation* shown,
                               const Affine2& world, bool moved) {
	const bool wasBoxed = boxed(geometry);
	const bool restyled = present(panel, geometry, shown);
	if(restyled || needsRecord(panel, geometry, moved)) refreshPanel(panel, outerClip, geometry, world);
	// A box that changes changes what clips the children (childrenClip()): they are recorded again
	return restyled && (wasBoxed || boxed(geometry));
}

void GeometryCache::refreshChildren(Panel& panel, PanelGeometry& geometry, bool moved) {
	geometry.subtreeShapes = geometry.recorded && geometry.record.shapes;
	geometry.subtreeColor = geometry.recorded && geometry.record.color;
	geometry.subtreeTransformed = geometry.subtreePresented = false;
	for(const auto& child : panel.children_) {
		if(child->isOverlay()) continue; // refreshed from the frame's overlays, unclipped; snapshots never
		if(moved || needsVisit(*child)) refreshChild(panel, *child, geometry.world, moved);
		if(const PanelGeometry* below = child->geometry_.get())
			addSubtree(geometry, *below, child->isTransformed());
	}
	// Until a panel records a material, every subtree's flags for them stay false: a window without one pays a branch
	// (read after the children, which may have recorded the first)
	if(!materials_) return;
	geometry.subtreeMaterials = geometry.recorded && geometry.record.materials;
	geometry.subtreeGlass = geometry.recorded && !geometry.record.glass.empty();
	for(const auto& child : panel.children_)
		if(const PanelGeometry* below = child->geometry_.get(); below && !child->isOverlay())
			addMaterials(geometry, *below);
}

void GeometryCache::refreshChild(const Panel& parent, Panel& child, const Affine2& parentWorld, bool moved) {
	refreshTree(child, outerClipOf(parent, child, window_, parentWorld), parentWorld, moved);
}

bool GeometryCache::present(const Panel& panel, PanelGeometry& geometry, const Presentation* shown) {
	if(!shown && !geometry.presented) return false; // nothing to take, nor to put back
	const float alpha = shown ? shown->alpha : 1.0f;
	const bool flight = shown && shown->flight;
	// Its subtree draws at another opacity, or under other clips: damage where it was (where it moves to is the move's)
	if(geometry.recorded && (alpha != geometry.alpha || flight != geometry.flight)) addSubtreeReach(panel);
	geometry.alpha = alpha;
	geometry.flight = flight;
	geometry.offset = shown ? Vec2{shown->dx, shown->dy} : Vec2{};
	geometry.presented = shown != nullptr;
	return takeLook(geometry, shown ? lookOf(*shown) : std::nullopt);
}

bool GeometryCache::takeLook(PanelGeometry& geometry, const std::optional<PaintLook>& look) {
	if(!look) {
		const bool had = geometry.look != nullptr;
		geometry.look.reset();
		geometry.lookVersion = 0;
		return had;
	}
	if(geometry.look && *geometry.look == *look) return false;
	geometry.look = std::make_unique<PaintLook>(*look);
	geometry.lookVersion = ++lookVersion_;
	return true;
}

void GeometryCache::addSubtreeReach(const Panel& panel) {
	const PanelGeometry* geometry = panel.geometry_.get();
	if(!panel.shown_ || !geometry || !geometry->recorded) return;
	addTo(damage_, screenReachOf(*geometry));
	for(const auto& child : panel.children_) addSubtreeReach(*child); // an overlay takes its ancestors' opacity too
}

void GeometryCache::refreshPanel(Panel& panel, const Rect& outerClip, PanelGeometry& geometry, const Affine2& world) {
	const PaintKey key{
	    panel.frame_,     panel.bounds_,          outerClip, panel.scroll_,       panel.contentMin_, panel.contentMax_,
	    frameGeneration_, !world.isAxisAligned(), scale_,    geometry.lookVersion};
	PaintCounters* counters = paintCounters();
	if(panel.shown_ && geometry.recorded && !panel.paintStale_ && geometry.key == key) {
		if(geometry.world == world) return; // nothing changed
		// Only its place on screen changed: the same drawing, moved
		if(counters) ++counters->moved;
		++changes_;
		addTo(damage_, screenReachOf(geometry));
		geometry.world = world;
		addTo(damage_, screenReachOf(geometry));
		return;
	}

	++changes_;
	if(geometry.recorded) addTo(damage_, screenReachOf(geometry));
	geometry.record.clear();
	geometry.recorded = false;
	geometry.world = world;
	if(!panel.shown_) return;

	if(counters) ++counters->recorded;
	PaintRecorder recorder(geometry.record, panel.bounds_, outerClip, scale_, geometry.look.get());
	if(key.smooth) recorder.smoothEdges(panel.frame_);
	panel.paint(recorder);
	geometry.record.overStart = geometry.record.ops.size();
	panel.paintOver(recorder);
	geometry.key = key;
	geometry.recorded = true;
	materials_ = materials_ || geometry.record.materials;
	addTo(damage_, screenReachOf(geometry));
}

// Compared by address only: a panel that is gone reported where it was itself, and a new one is recorded and damaged.
// Walked in place, the overlays then the tooltip: a list of them made here would be an allocation every frame
void GeometryCache::compareOverlays(const Frame& frame) {
	const std::size_t count = frame.overlays.size() + (frame.tooltip ? 1 : 0);
	const auto drawnAbove = [&frame](std::size_t index) -> const Panel* {
		return index < frame.overlays.size() ? frame.overlays[index] : frame.tooltip;
	};
	bool same = above_.size() == count;
	for(std::size_t index = 0; same && index < count; ++index) same = above_[index].first == drawnAbove(index);
	if(!same)
		for(const auto& [panel, area] : above_) addTo(damage_, area);

	above_.resize(count);
	for(std::size_t index = 0; index < count; ++index) {
		const Panel* panel = drawnAbove(index);
		const PanelGeometry* geometry = panel->geometry_.get();
		const Rect area = geometry && geometry->recorded ? screenReachOf(*geometry) : Rect{};
		above_[index] = {panel, area};
		if(!same) addTo(damage_, area);
	}
}

} // namespace affresco::detail
