#pragma once

/// @file
/// Panel: a rectangle in the UI tree, with layout, input events and drawing.

#include "affresco/core/Sender.hpp"
#include "affresco/render/Backdrop.hpp"
#include "affresco/render/Color.hpp"
#include "affresco/render/Events.hpp"
#include "affresco/render/Geometry.hpp"
#include "affresco/render/Layout.hpp"
#include "affresco/render/Length.hpp"
#include "affresco/render/Momentum.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Painter.hpp"
#include "affresco/render/ScrollBar.hpp"
#include "affresco/render/Touch.hpp"
#include "affresco/render/Transform.hpp"
#include "affresco/core/Signal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace affresco {

class Window;
class Stack;
struct AccessibleNode;
struct AccessiblePart;
enum class AccessibleAction : std::uint8_t;

namespace gl {
class QuadRenderer;
}

namespace detail {
struct PanelGeometry;
class GeometryCache;
struct ChildMarks;
} // namespace detail

/// An edge of a panel, for anchors.
enum class Edge {
	Top,    ///< Top edge.
	Bottom, ///< Bottom edge.
	Left,   ///< Left edge.
	Right,  ///< Right edge.
};

/// Which way a panel's children and text run (see Panel::setWritingDirection).
enum class WritingDirection : std::uint8_t {
	Inherit,     ///< As its parent; the root runs left to right.
	LeftToRight, ///< Left to right.
	RightToLeft, ///< Right to left: children are placed mirrored and text starts at the right.
	Locale,      ///< As the window's locale (Window::setLocaleRightToLeft()).
};

/// Where an overlay panel is placed (see Panel::setOverlay).
enum class Placement {
	Below,    ///< Under its anchor, left edges aligned.
	BelowEnd, ///< Under its anchor, right edges aligned.
	Above,    ///< Over its anchor, left edges aligned.
	AboveEnd, ///< Over its anchor, right edges aligned.
	Right,    ///< To the right of its anchor, top edges aligned.
	Left,     ///< To the left of its anchor, top edges aligned.
	Center,   ///< Centred in the window.
	Window,   ///< In the window, placed by its own x, y and anchors, as if the window were its parent.
};

/// How an assistive technology announces changes to a panel's text (ARIA's aria-live).
enum class LiveRegion : std::uint8_t {
	Off,       ///< Not announced.
	Polite,    ///< Announced when the person is idle (a toast).
	Assertive, ///< Announced at once (an error).
};

/// The states an assistive technology reads beside a panel's role and name (affresco/render/Accessibility.hpp).
struct AccessibleState {
	std::optional<bool> expanded; ///< Expanded or collapsed (a tree item, a disclosure); empty if it doesn't expand.
	std::optional<bool> selected; ///< Selected or not (a tab, a list item); empty if it can't be selected.
	bool disabled = false;        ///< It takes no input.
	LiveRegion live = LiveRegion::Off; ///< How changes to its text are announced.

	/// Equal when every field is.
	bool operator==(const AccessibleState&) const = default;
};

/// A copy of a state, disabled or not.
/// @param state The state.
/// @param disabled Whether it takes no input.
/// @return The copy.
[[nodiscard]] constexpr AccessibleState withDisabled(AccessibleState state, bool disabled) noexcept {
	state.disabled = disabled;
	return state;
}

/// A rectangle in the UI tree. Owns its children; positions and sizes are relative to the parent.
///
/// Layout rules, per axis (vertical shown):
/// - anchored to Top: `top = parent.top + offset`
/// - anchored to Bottom: `bottom = parent.top + parent.height - offset` (with Top too, the panel stretches)
/// - anchored to another panel's edge: `top = other.edge + offset` (the other panel must be laid out earlier)
/// - not anchored: `top = parent.top + y`
/// - `size = max(height, minHeight)`; percentages refer to the parent's size
/// - the result is clipped to the parent; a panel clipped to nothing is not shown
///
/// A scrollable panel shifts its children by its scroll offset. An overlay panel is laid out, drawn and hit-tested
/// after the whole tree, unclipped, next to its anchor.
///
/// Setters only mark the window dirty: layout runs once, before the next frame. Subclasses draw in paint(), react in
/// the event hooks, size themselves in prepareLayout() and place their children in arrange().
class Panel : public Sender {
public:
	/// An empty panel: no size, anchored nowhere, the default colour.
	Panel();
	/// Destroys the subtree and clears the window's focus, hover and capture if they point here.
	~Panel() override;

	Panel(const Panel&) = delete;
	Panel& operator=(const Panel&) = delete;
	Panel(Panel&&) = delete;
	Panel& operator=(Panel&&) = delete;

	/* Tree */

	/// Creates a child, drawn on top of the existing ones.
	/// @tparam T Panel or a subclass.
	/// @param args Forwarded to T's constructor.
	/// @return The child, owned by this panel.
	template <std::derived_from<Panel> T = Panel, typename... Args> T& add(Args&&... args) {
		auto child = std::make_unique<T>(std::forward<Args>(args)...);
		T& ref = *child;
		adopt(std::move(child));
		return ref;
	}

	/// Adds an existing panel as the last child, for example one made by a factory.
	/// @param child The panel; this panel takes ownership.
	/// @return The child.
	Panel& addChild(std::unique_ptr<Panel> child);

	/// Replaces a child, destroying the old one.
	/// @param index The child's position.
	/// @param child The new panel; this panel takes ownership.
	/// @return The new child.
	/// @throws std::out_of_range If there is no child at @p index.
	Panel& replaceChild(std::size_t index, std::unique_ptr<Panel> child);

	/// Adds an existing panel as a child at a position, moving the later children one place on.
	/// @param index Its position: at most the number of children (that number adds it last).
	/// @param child The panel; this panel takes ownership.
	/// @return The child.
	/// @throws std::out_of_range If @p index is past the end.
	Panel& insertChild(std::size_t index, std::unique_ptr<Panel> child);

	/// Takes a child out, moving the later children one place back. It no longer has a parent or a window:
	/// the window drops its focus, hover and capture pointers to it and to the panels inside it.
	/// @param index Its position.
	/// @return The child, owned by the caller now.
	/// @throws std::out_of_range If there is no child at @p index.
	[[nodiscard]] std::unique_ptr<Panel> takeChild(std::size_t index);

	/// Puts the children from a position on in another order, keeping every panel (and its focus, hover and
	/// capture), with one change of the tree.
	/// @param first The first child reordered; those before it stay.
	/// @param order The current positions of those children, in their new order: a permutation of first, first + 1,
	/// ..., the number of children - 1.
	/// @throws std::invalid_argument If @p order isn't such a permutation.
	void reorderChildren(std::size_t first, std::vector<std::size_t> order);

	/// Destroys the children from a position to the end.
	/// @param from The first child to destroy.
	void removeChildren(std::size_t from = 0);

	/// Moves a child to another position, keeping the panel (and its focus, hover and scroll).
	/// @param from Its position.
	/// @param to The new position.
	/// @throws std::out_of_range If either position is past the end.
	void moveChild(std::size_t from, std::size_t to);

	/// The parent, or nullptr for a root.
	[[nodiscard]] Panel* parent() const noexcept { return parent_; }
	/// The window, or nullptr while not attached to one.
	[[nodiscard]] Window* window() const noexcept { return window_; }
	/// The children, back to front.
	[[nodiscard]] std::span<const std::unique_ptr<Panel>> children() const noexcept { return children_; }

	/* Identity: lets code find panels built elsewhere (e.g. from a screen file) */

	/// Sets the id.
	/// @param id Any string.
	void setId(std::string id);
	/// The id; empty if none was set.
	[[nodiscard]] const std::string& id() const noexcept { return id_; }
	[[nodiscard]] std::string senderId() const override { return id_; }

	/// Finds a panel by id, depth first.
	/// @param id The id.
	/// @return This panel or the first matching descendant, or nullptr.
	[[nodiscard]] Panel* findById(std::string_view id) noexcept;

	/* Position: used on the axes without anchors */

	/// Sets the offset from the parent's top-left corner.
	/// @param x Horizontal offset.
	/// @param y Vertical offset.
	void setPosition(Length x, Length y);
	/// Sets the horizontal offset.
	/// @param x The offset.
	void setX(Length x);
	/// Sets the vertical offset.
	/// @param y The offset.
	void setY(Length y);
	/// The horizontal offset.
	[[nodiscard]] Length x() const noexcept { return x_; }
	/// The vertical offset.
	[[nodiscard]] Length y() const noexcept { return y_; }

	/* Size */

	/// Sets the size.
	/// @param width The width.
	/// @param height The height.
	void setSize(Length width, Length height);
	/// Sets the width.
	/// @param width The width.
	void setWidth(Length width);
	/// Sets the height.
	/// @param height The height.
	void setHeight(Length height);
	/// Sets the minimum size.
	/// @param minWidth The minimum width.
	/// @param minHeight The minimum height.
	void setMinSize(Length minWidth, Length minHeight);
	/// Sets the minimum width.
	/// @param minWidth The minimum.
	void setMinWidth(Length minWidth);
	/// Sets the minimum height.
	/// @param minHeight The minimum.
	void setMinHeight(Length minHeight);
	/// Sets the maximum size; the minimum wins when they disagree, as in CSS.
	/// @param maxWidth The maximum width, or std::nullopt (the default) for none.
	/// @param maxHeight The maximum height, or std::nullopt for none.
	void setMaxSize(std::optional<Length> maxWidth, std::optional<Length> maxHeight);
	/// Sets the maximum width.
	/// @param maxWidth The maximum, or std::nullopt for none.
	void setMaxWidth(std::optional<Length> maxWidth);
	/// Sets the maximum height.
	/// @param maxHeight The maximum, or std::nullopt for none.
	void setMaxHeight(std::optional<Length> maxHeight);
	/// Keeps the width and the height in a ratio: the height follows the width, unless only the height is set
	/// (a non-zero height, or stretched by anchors or a container), then the width follows the height. When both are
	/// set, the ratio is ignored, as in CSS.
	/// @param ratio Width divided by height; 0 (the default) for none.
	void setAspectRatio(float ratio);
	/// The width.
	[[nodiscard]] Length width() const noexcept { return width_; }
	/// The height.
	[[nodiscard]] Length height() const noexcept { return height_; }
	/// The minimum width.
	[[nodiscard]] Length minWidth() const noexcept { return minWidth_; }
	/// The minimum height.
	[[nodiscard]] Length minHeight() const noexcept { return minHeight_; }
	/// The maximum width, if any.
	[[nodiscard]] std::optional<Length> maxWidth() const noexcept { return maxWidth_; }
	/// The maximum height, if any.
	[[nodiscard]] std::optional<Length> maxHeight() const noexcept { return maxHeight_; }
	/// Width divided by height, or 0 for none.
	[[nodiscard]] float aspectRatio() const noexcept { return aspectRatio_; }

	/* Anchors: keep an edge at a fixed distance from the same edge of the parent */

	/// Anchors an edge.
	/// @param edge The edge.
	/// @param offset Distance from the parent's same edge.
	void setAnchor(Edge edge, Length offset);
	/// Anchors an edge to an edge of another panel, found by id: `edge = other.targetEdge + offset`.
	/// @param edge The edge.
	/// @param id The other panel's id; it should be laid out before this one (e.g. an earlier sibling).
	/// @param targetEdge Its edge.
	/// @param offset Pixels added to that edge's position (negative moves up or left).
	void setAnchorTo(Edge edge, std::string id, Edge targetEdge, float offset);
	/// Removes an anchor.
	/// @param edge The edge.
	void clearAnchor(Edge edge);
	/// An edge's anchor.
	/// @param edge The edge.
	/// @return Its offset, or std::nullopt if not anchored (an anchor to another panel reports 0).
	[[nodiscard]] std::optional<Length> anchor(Edge edge) const noexcept;

	/// Sets how much of a container's spare room this panel takes (Stack and Grid), like CSS flex-grow.
	/// @param grow 0 (the default) keeps its own size; otherwise the share of the room left over.
	void setGrow(float grow);
	/// The share of spare room it takes in a Stack.
	[[nodiscard]] float grow() const noexcept { return grow_; }
	/// Sets how much this panel gives up when the children of a row or a column don't fit, like CSS
	/// flex-shrink: the overflow is taken in proportion to shrink times size, down to the minimum size.
	/// @param shrink 0 (the default) keeps its size, so children overflow as they always have.
	void setShrink(float shrink);
	/// How much it gives up when its row or column overflows.
	[[nodiscard]] float shrink() const noexcept { return shrink_; }
	/// Sets its size along a row or a column before growing or shrinking, like CSS flex-basis.
	/// @param basis The size (percentages of the container), or std::nullopt (the default) for its own width or height.
	void setBasis(std::optional<Length> basis);
	/// Its size along a row or a column before flexing, if set.
	[[nodiscard]] std::optional<Length> basis() const noexcept { return basis_; }
	/// Sets where this panel sits across its row or column, over the container's choice (CSS align-self).
	/// @param align The place, or std::nullopt (the default) for the container's.
	void setAlignSelf(std::optional<CrossAlign> align);
	/// Where it sits across its row or column, if it chose.
	[[nodiscard]] std::optional<CrossAlign> alignSelf() const noexcept { return alignSelf_; }
	/// Sets where this panel sits along its row in a Grid cell, over the grid's choice (CSS justify-self).
	/// @param align The place, or std::nullopt (the default) for the grid's justifyItems.
	void setJustifySelf(std::optional<CrossAlign> align);
	/// Where it sits along its row in a Grid cell, if it chose.
	[[nodiscard]] std::optional<CrossAlign> justifySelf() const noexcept { return justifySelf_; }
	/// Sets the cell it takes in a Grid.
	/// @param cell Its column, row and spans; the default lets the grid place it in the next free cell.
	void setGridCell(GridCell cell);
	/// The cell it asks for in a Grid.
	[[nodiscard]] const GridCell& gridCell() const noexcept { return gridCell_; }
	/// Sets which way its children and text run: right to left, children are placed as left to right and then
	/// mirrored in it (row order, anchors, padding), scrolling starts at the right, and Start alignment is the right.
	/// @param direction The direction; Inherit (the default) takes the parent's.
	void setWritingDirection(WritingDirection direction);
	/// The direction it was given.
	[[nodiscard]] WritingDirection writingDirection() const noexcept { return writingDirection_; }
	/// Whether its children and text run right to left, as of its last layout.
	[[nodiscard]] bool rightToLeft() const noexcept { return rightToLeft_; }
	/// An alignment as read in its direction: Start and End swap right to left.
	/// @param align The alignment, Start meaning where reading starts.
	/// @return Start meaning the left.
	[[nodiscard]] Align readingAlign(Align align) const noexcept;

	/* Scrolling */

	/// Lets the wheel or trackpad scroll the children (clipped to this panel).
	/// @param horizontal Along x.
	/// @param vertical Along y.
	void setScrollable(bool horizontal, bool vertical);
	/// Whether it scrolls along either axis.
	[[nodiscard]] bool isScrollable() const noexcept { return scrollX_ || scrollY_; }
	/// Whether it scrolls along x (setScrollable()).
	[[nodiscard]] bool scrollsX() const noexcept { return scrollX_; }
	/// Whether it scrolls along y.
	[[nodiscard]] bool scrollsY() const noexcept { return scrollY_; }
	/// How far the children are scrolled, in pixels (positive: content moved up or left).
	[[nodiscard]] Vec2 scrollOffset() const noexcept { return scroll_; }
	/// Scrolls by an amount, within the content.
	/// @param delta Pixels; positive scrolls towards the end.
	/// @return true if the offset changed.
	bool scrollBy(Vec2 delta);
	/// Scrolls back to the start, as a new panel is: for a panel kept to show another node.
	void scrollToStart();
	/// Its scroll bar along an axis, for the window, which lets the person drag it. The default is a scrollable
	/// panel's; widgets that scroll what they draw themselves override it. paintOver() draws it.
	/// @param axis The axis.
	/// @return The bar, or std::nullopt if it has none. One with nothing to scroll neither shows nor takes a press.
	[[nodiscard]] virtual std::optional<ScrollBar> scrollBar(ScrollBar::Axis axis) const;
	/// Scrolls every scrollable ancestor so this panel's frame is inside their visible area.
	void scrollIntoView();
	/// Scrolls the ancestors, each once the last one's scrolling is laid out, so that a part of this panel shows.
	/// @param part The part, in the space of frame(); std::nullopt for all of it.
	void reveal(std::optional<Rect> part = std::nullopt);

	/* Overlays: menus, popovers, dialogs */

	/// Makes this panel an overlay: drawn above everything, unclipped, placed next to an anchor panel.
	/// @param anchorId The anchor's id; empty for the parent.
	/// @param placement Where it goes.
	/// @param flip true: placed on the opposite side (above for below, left for right) when the window has no room for
	/// it on its own side and more on the other; its direct children are then mirrored on that axis, so an arrow
	/// placed at the edge facing the anchor still faces it.
	void setOverlay(std::string anchorId, Placement placement, bool flip = false);
	/// Makes it an ordinary panel again.
	void clearOverlay();
	/// Whether it is out of its parent's flow: an overlay, or a snapshot's source.
	[[nodiscard]] bool isOverlay() const noexcept { return overlay_ || snapshot_; }
	/// Whether it is an overlay placed on the opposite side by its last layout (see setOverlay()).
	[[nodiscard]] bool isFlipped() const noexcept { return flipped_; }

	/* Snapshots: a subtree drawn into an image instead of on the window */

	/// Gives each new image of a snapshot's subtree.
	using SnapshotHandler = std::function<void(std::shared_ptr<const Bitmap>)>;
	/// Makes this panel a snapshot's source: out of its parent's flow, like an overlay, and laid out from the
	/// window's top left, unclipped, but never drawn on the window, hit, focused or shown to screen readers. Its
	/// subtree is drawn into an image, as Window::renderToImage() draws, before each frame in which something in it
	/// changed. Overlays inside it, and snapshots inside it, are left out.
	/// @param scale Pixels per window unit: more than 0, up to 4 (1 otherwise).
	/// @param onImage Given each new image, during the frame; a headless window gives none.
	void setSnapshot(float scale, SnapshotHandler onImage);
	/// Makes it an ordinary panel again.
	void clearSnapshot();
	/// Whether it is a snapshot's source.
	[[nodiscard]] bool isSnapshot() const noexcept { return snapshot_ != nullptr; }

	/// Draws this panel's own content, as a frame would, into a painter of another kind (a PDF page, an image):
	/// paint(), for drawers outside the window's renderer. The caller clips to bounds() and draws the children after.
	/// @param painter Where it goes.
	void paintContent(Painter& painter) const { paint(painter); }
	/// Draws what this panel draws over its children: paintOver(), as paintContent().
	/// @param painter Where it goes.
	void paintContentOver(Painter& painter) const { paintOver(painter); }

	/// Sets the text of the tooltip the window shows after the pointer rests on this panel.
	/// @param text UTF-8; empty for none.
	void setTooltip(std::string text);
	/// The tooltip text; empty if none.
	[[nodiscard]] const std::string& tooltip() const noexcept { return tooltip_; }

	/* Accessibility: what assistive tools and tests read (affresco/render/Accessibility.hpp) */

	/// Sets the role (ARIA's names: "button", "checkbox", "textbox", "dialog", ...).
	/// @param role The role; empty for the one the widget implies (accessibleRole() of a Label is "text", ...).
	void setAccessibleRole(std::string role);
	/// The role setAccessibleRole() gave; empty if none.
	[[nodiscard]] const std::string& accessibleRole() const noexcept { return role_; }
	/// Sets the accessible name, in place of the one taken from its text.
	/// @param label The name; empty for the text.
	void setAccessibleLabel(std::string label);
	/// The name setAccessibleLabel() gave; empty if none.
	[[nodiscard]] const std::string& accessibleLabel() const noexcept { return accessibleLabel_; }
	/// Sets a longer description, read after the name.
	/// @param description The description.
	void setAccessibleDescription(std::string description);
	/// The description; empty if none.
	[[nodiscard]] const std::string& accessibleDescription() const noexcept { return description_; }
	/// Sets the states read beside the role and the name.
	/// @param state Expanded, selected, disabled and live.
	void setAccessibleState(const AccessibleState& state) {
		if(state_ == state) return;
		state_ = state;
		invalidatePaint(); // the next frame sends it to assistive technologies
	}
	/// The states setAccessibleState() gave.
	[[nodiscard]] const AccessibleState& accessibleState() const noexcept { return state_; }
	/// The role a panel with none given has, by what it is (a label's is "text"); empty by default: none.
	[[nodiscard]] virtual std::string_view impliedRole() const noexcept { return {}; }
	/// Adds what only the panel knows to its element: its value, its range, and an element for each part it draws
	/// without a panel (a list's rows). By default nothing.
	/// @param node Its element, with its id, role, name, states and bounds.
	virtual void describeElement(AccessibleNode& node) const { static_cast<void>(node); }
	/// Where a part it draws without a panel is.
	/// @param part The part, as describeElement() named it.
	/// @return Its rectangle, in the space of frame(); std::nullopt for a part it doesn't have.
	[[nodiscard]] virtual std::optional<Rect> partRect(const AccessiblePart& part) const {
		static_cast<void>(part);
		return std::nullopt;
	}
	/// Does what an assistive technology asks of such a part, when it isn't a click: focuses it (the panel already has
	/// the focus), expands or collapses it, or scrolls it into view.
	/// @param part The part.
	/// @param action The action; never Press.
	/// @return Whether it was done.
	virtual bool actOnPart(const AccessiblePart& part, AccessibleAction action) {
		static_cast<void>(part);
		static_cast<void>(action);
		return false;
	}

	/* Appearance */

	/// Sets the background colour that paint() fills with.
	/// @param color The colour.
	void setColor(Color color);
	/// The background colour.
	[[nodiscard]] Color color() const noexcept { return color_; }

	/// Rounds the corners of the background, the border and the shadow. Children are still clipped to the
	/// square bounds, and hit-testing ignores the corners.
	/// @param radii Each corner's radius, in pixels; all zero (the default) for square corners.
	void setCornerRadii(CornerRadii radii);
	/// The corner radii.
	[[nodiscard]] const CornerRadii& cornerRadii() const noexcept { return radii_; }

	/// Sets the border, drawn inside the frame over the background and under the children. It doesn't change
	/// the layout.
	/// @param width How thick it is, in pixels; 0 (the default) for none.
	/// @param color Its colour.
	void setBorder(float width, Color color);
	/// How thick the border is; 0 if there is none.
	[[nodiscard]] float borderWidth() const noexcept { return borderWidth_; }
	/// The border's colour.
	[[nodiscard]] Color borderColor() const noexcept { return borderColor_; }

	/// Sets the shadow the panel casts: drawn under it, and clipped to its parent rather than to the panel.
	/// @param shadow The shadow; a transparent one (the default) draws nothing.
	void setShadow(const Shadow& shadow);
	/// The shadow.
	[[nodiscard]] const Shadow& shadow() const noexcept { return shadow_; }
	/// Fills the background with a gradient, over color() (like CSS background-image over background-color),
	/// within the rounded corners.
	/// @param gradient The gradient (normalised, see normalizeGradient()), shared with whoever else draws it; nullptr
	/// (the default) draws none.
	void setGradient(std::shared_ptr<const Gradient> gradient);
	/// The background's gradient.
	/// @return It, or nullptr if there is none.
	[[nodiscard]] const Gradient* gradient() const noexcept { return gradient_.get(); }
	/// Gives the panel a backdrop: what the window draws behind it is blurred and its saturation changed, then covered
	/// by the panel's colour as its alpha says, as CSS's `backdrop-filter` (frosted bars, menus, sidebars).
	/// @param backdrop The backdrop, clamped here (Backdrop::clamped()); std::nullopt (the default), or one that
	/// changes nothing (Backdrop::isIdentity()), for none: the panel's colour alone, as without one.
	void setBackdrop(std::optional<Backdrop> backdrop);
	/// What the panel does to what is drawn behind it.
	/// @return Its backdrop, clamped, or nullptr if it has none.
	[[nodiscard]] const Backdrop* backdrop() const noexcept { return backdrop_.get(); }
	/// Gives the panel momentum: a drag carries it on its spring, a flick throws it, and its moves settle on the
	/// spring (Window::carry(), Morph). It changes no pixel of a settled frame.
	/// @param momentum The momentum; std::nullopt (the default) for none: it moves and drags as without it.
	void setMomentum(std::optional<Momentum> momentum);
	/// How the panel moves in the hand.
	/// @return Its momentum, or nullptr if it has none.
	[[nodiscard]] const Momentum* momentum() const noexcept { return momentum_.get(); }
	/// Keeps the subtree's drawing in a texture, drawn as one quad until something in it changes.
	/// @param cached true to cache it (worth it for a large subtree that rarely changes).
	void setCached(bool cached) { setLook(cached_, cached); }
	/// The flag set by setCached().
	[[nodiscard]] bool isCached() const noexcept { return cached_; }
	/// Sets how opaque the panel and its children are, drawn as one group like CSS `opacity`: below 1 the
	/// subtree is drawn into a texture (as setCached()) and that is drawn with this opacity, so overlapping children
	/// don't show through each other. A transformed subtree is drawn directly, at full opacity.
	/// @param opacity From 0 (invisible, still laid out and hit) to 1 (the default); clamped.
	void setOpacity(float opacity) {
		setLook(opacity_, std::isfinite(opacity) ? std::clamp(opacity, 0.0f, 1.0f) : 1.0f);
	}
	/// The opacity set by setOpacity().
	[[nodiscard]] float opacity() const noexcept { return opacity_; }
	/// The opacity the subtree is drawn with: setOpacity() times the one its own drawing asked for
	/// (setPaintOpacity()).
	/// A ghosted panel (isGhosted()) is drawn at a third.
	[[nodiscard]] float drawnOpacity() const noexcept {
		return opacity_ * paintOpacity_ * (stowage_ == Stowage::Ghosted ? ghostOpacity : 1.0f);
	}
	/// Whether the subtree is drawn through a texture of its own: setCached(), or a drawn opacity below 1.
	[[nodiscard]] bool isComposited() const noexcept { return cached_ || drawnOpacity() < 1.0f; }
	/// Lets the children draw and be hit outside the panel, as CSS `overflow: visible`: they are clipped to
	/// what clips the panel instead (a slide's line or its overflowing text). A cached or scrolling panel still clips.
	/// @param visible true to let them overflow.
	void setOverflowVisible(bool visible) { setProperty(overflowVisible_, visible); }
	/// The flag set by setOverflowVisible().
	[[nodiscard]] bool isOverflowVisible() const noexcept { return overflowVisible_; }
	/// The area the children are clipped to, absolute: bounds(), or with setOverflowVisible() what clips the
	/// panel itself.
	[[nodiscard]] const Rect& childClip() const noexcept { return overflows() ? childClip_ : bounds_; }
	/// Sets the room kept inside the edges around the children, like CSS padding: children are placed, and
	/// their percentages resolved, within the rest (a container's content box).
	/// @param inset The room at each edge, in pixels: left, top, right and bottom.
	void setContentInset(Rect inset) { setProperty(contentInset_, inset); }
	/// The room set by setContentInset().
	[[nodiscard]] const Rect& contentInset() const noexcept { return contentInset_; }
	/// The size the children are placed in: resolvedSize() less the content inset, never below 0.
	[[nodiscard]] Vec2 contentSize() const noexcept {
		return {std::max(size_.x - contentInset_.left - contentInset_.right, 0.0f),
		        std::max(size_.y - contentInset_.top - contentInset_.bottom, 0.0f)};
	}
	/// Whether the children overflow now: setOverflowVisible(), unless the panel is composited
	/// (isComposited()) or scrolls.
	[[nodiscard]] bool overflows() const noexcept { return overflowVisible_ && !isComposited() && !isScrollable(); }
	/// Transforms how the panel and its subtree are painted, as CSS transform: layout keeps the untransformed
	/// frame, while drawing, hit-testing and pointer positions go through it. It composes with the ancestors'
	/// transforms (an overlay has only its own).
	/// @param transform The transform (Affine2::compose()), about the origin.
	/// @param origin Where it applies, as a share of the frame's size: {0.5, 0.5} is the centre.
	void setTransform(const Affine2& transform, Vec2 origin = {0.5f, 0.5f});
	/// The transform set by setTransform(); the identity by default.
	[[nodiscard]] const Affine2& transform() const noexcept { return transform_; }
	/// Where the transform applies, as a share of the frame's size.
	[[nodiscard]] Vec2 transformOrigin() const noexcept { return transformOrigin_; }
	/// Places the panel, as laid out, in its parent's space: set by a container that draws its children
	/// through a view (a zoomed canvas), apart from the panel's own transform, which applies first.
	/// @param transform From the panel's transformed space into its parent's; the identity by default.
	void setParentTransform(const Affine2& transform);
	/// The transform set by setParentTransform().
	[[nodiscard]] const Affine2& parentTransform() const noexcept { return parentTransform_; }
	/// Whether the panel is drawn through its own or its parent's transform.
	/// @return false when both are the identity.
	[[nodiscard]] bool isTransformed() const noexcept {
		return !transform_.isIdentity() || !parentTransform_.isIdentity();
	}
	/// The transform about its origin, then the parent's transform: from this panel's layout space into its
	/// parent's.
	/// @return The identity when it has neither.
	[[nodiscard]] Affine2 localTransform() const noexcept;
	/// From this panel's layout space (where frame() and bounds() are) into the window.
	/// @return Its own and its ancestors' local transforms; an overlay's own only.
	[[nodiscard]] Affine2 worldTransform() const noexcept;
	/// A window point in this panel's layout space, as its pointer events give it.
	/// @param point In window units.
	/// @return The point; nullopt when a transform flattens the panel (a scale of 0).
	[[nodiscard]] std::optional<Vec2> toLocal(Vec2 point) const noexcept;
	/// The visible area on screen: bounds() through worldTransform(), as its bounding box.
	/// @return In window units.
	[[nodiscard]] Rect screenBounds() const noexcept;

	/// Shows or hides the panel and its subtree.
	/// @param visible false to hide it from drawing, hit-testing and stacks.
	void setVisible(bool visible);

	/// Tucks the panel away, or brings it back: a tucked child isn't placed by its parent's layout (a row, a column,
	/// a grid), drawn or hit, and the Drawer that ends its parent offers it instead; nothing is removed. In an open
	/// drawer it is placed after the drawer's button, ghosted (isGhosted()). A row, a column or a grid with no Drawer
	/// only leaves it out; any other parent keeps it where it is.
	/// @param tucked true to tuck it away.
	void setTucked(bool tucked);
	/// The flag set by setTucked().
	[[nodiscard]] bool isTucked() const noexcept { return tucked_; }
	/// Whether it is drawn ghosted in its parent's open Drawer: tucked, and placed after the drawer's button by the
	/// last layout.
	[[nodiscard]] bool isGhosted() const noexcept { return stowage_ == Stowage::Ghosted; }

	/// Sets the cursor shown over this panel, or while it holds the mouse during a drag.
	/// @param cursor The shape.
	void setCursor(Cursor cursor);
	/// The cursor shape.
	[[nodiscard]] Cursor cursor() const noexcept { return cursor_; }
	/// The flag set by setVisible().
	[[nodiscard]] bool isVisible() const noexcept { return visible_; }
	/// Whether it is on screen: visible, with visible ancestors and a non-empty area.
	[[nodiscard]] bool isShown() const noexcept { return shown_; }

	/* Layout results, valid after the last layout pass */

	/// The visible area: absolute, clipped to the ancestors.
	[[nodiscard]] const Rect& bounds() const noexcept { return bounds_; }
	/// The whole area: absolute, before clipping.
	[[nodiscard]] const Rect& frame() const noexcept { return frame_; }
	/// The size before clipping.
	[[nodiscard]] Vec2 resolvedSize() const noexcept { return size_; }
	/// The top-left corner, relative to the parent's.
	[[nodiscard]] Vec2 relativePosition() const noexcept;

	/// Measures the size this panel takes in a layout pass, for containers such as Stack: its own size within
	/// its minimum and maximum, with its aspect ratio, after prepareLayout().
	/// @param reference The parent's size, for percentages.
	/// @return The size.
	[[nodiscard]] Vec2 measuredSize(Vec2 reference);
	/// Measures the height this panel takes in a layout pass (measuredSize(), the parent's width as the other
	/// reference).
	/// @param reference The parent's height, for percentages.
	/// @return The height.
	[[nodiscard]] float measuredHeight(float reference);
	/// Measures the width this panel takes in a layout pass (measuredSize(), the parent's height as the other
	/// reference).
	/// @param reference The parent's width, for percentages.
	/// @return The width.
	[[nodiscard]] float measuredWidth(float reference);

	/// Lets the pointer pass through the panel to what is under it, as CSS `pointer-events: none` (its children
	/// are still hit): an element a widget adds only to be read by assistive tools, over a part it draws itself.
	/// @param through true to let it pass.
	void setHitThrough(bool through) noexcept { hitThrough_ = through; }
	/// The flag set by setHitThrough().
	[[nodiscard]] bool isHitThrough() const noexcept { return hitThrough_; }

	/* Touch (affresco/render/Touch.hpp): what a finger does here; nothing of it changes what a mouse does */

	/// Sets what a finger that moves on the panel does to it.
	/// @param drag It; None (the default) scrolls what is under the finger.
	void setTouchDrag(TouchDrag drag) noexcept { touchDrag_ = drag; }
	/// What a finger that moves does to the panel, from where it touched it. The window asks the panel touched, then
	/// its ancestors, until one says something else than None. The default is what setTouchDrag() set; widgets whose
	/// parts are dragged override it.
	/// @param position Where the finger is, in the panel's layout space.
	/// @return It.
	[[nodiscard]] virtual TouchDrag touchDrag(Vec2 position) const noexcept {
		static_cast<void>(position);
		return touchDrag_;
	}
	/// Says that a press on the panel does something, so that a tap that just misses it reaches it.
	/// @param takes true if it does.
	void setTakesPress(bool takes) noexcept { takesPress_ = takes; }
	/// Whether a press on the panel does something: setTakesPress() said so, or its cursor is a hand's or a text's.
	/// Widgets that take presses with the arrow override it.
	[[nodiscard]] virtual bool takesPress() const noexcept {
		return takesPress_ || cursor_ == Cursor::Hand || cursor_ == Cursor::IBeam;
	}
	/// What the panel takes from an on-screen keyboard while it has the focus; None by default.
	[[nodiscard]] virtual TextEntry textEntry() const noexcept { return TextEntry::None; }
	/// Where the text typed goes in a panel with the focus, for the window to keep it clear of an on-screen keyboard:
	/// the panel's frame by default, in its layout space.
	[[nodiscard]] virtual Rect textEntryArea() const { return frame_; }

	/// Finds the deepest shown panel at a point; later siblings are on top. Each level maps the point through
	/// its inverse transform; a panel a transform flattens is never hit.
	/// @param point In the parent's layout space: window units for a root or an overlay.
	/// @return This panel or a descendant, or nullptr.
	[[nodiscard]] Panel* hitTest(Vec2 point) noexcept;

	/// Whether this is its window's focused panel.
	[[nodiscard]] bool hasFocus() const noexcept;

	/* Morph: how changes to it animate by themselves (affresco/render/Morph.hpp); only its presentation marks it, for
	   the renderer to draw again (no layout) */

	/// Sets the key that identifies the part across changes, so that a morph matches it before and after.
	/// @param key The key; 0 for none.
	void setMorphKey(std::uint64_t key) noexcept { morphKey_ = key; }
	/// The key setMorphKey() set; 0 for none.
	[[nodiscard]] std::uint64_t morphKey() const noexcept { return morphKey_; }
	/// Sets which changes animate it by themselves (the `morph` key of a node).
	/// @param policy The policy; Inherit for its nearest ancestor's.
	void setMorphPolicy(MorphPolicy policy) noexcept { morphPolicy_ = policy; }
	/// The policy setMorphPolicy() set.
	[[nodiscard]] MorphPolicy morphPolicy() const noexcept { return morphPolicy_; }
	/// Sets its own duration and curve (the object form of the `morph` key of a node).
	/// @param timing What it overrides of the window's timing; empty for nothing.
	void setMorphTiming(MorphTimingOverride timing) noexcept { morphTiming_ = timing; }
	/// The timing setMorphTiming() set.
	[[nodiscard]] const MorphTimingOverride& morphTiming() const noexcept { return morphTiming_; }
	/// How a morph draws it now: an idle presentation unless one was set.
	[[nodiscard]] const Presentation& presentation() const noexcept {
		static constexpr Presentation idle{};
		return presentation_ ? *presentation_ : idle;
	}
	/// How a morph draws it, to change: created idle on first use, and kept until clearPresentation(). Marks it
	/// for the renderer to draw it again (the caller requests the frame).
	[[nodiscard]] Presentation& presentation() {
		if(!presentation_) presentation_ = std::make_unique<Presentation>();
		markPresentation();
		return *presentation_;
	}
	/// Whether a presentation was set and not cleared since.
	[[nodiscard]] bool hasPresentation() const noexcept { return presentation_ != nullptr; }
	/// Frees its presentation: it is drawn as laid out again (marked for the renderer, as presentation()).
	void clearPresentation() noexcept {
		if(presentation_) markPresentation();
		presentation_.reset();
	}

	/* Collections: which item of a collection (affresco/format/Shapes.hpp) a panel shows; a label only, which layout
	   and hit-testing never read */

	/// Sets the key of the collection item it shows, so that lenses find the item a panel stands for.
	/// @param key The key; 0 for none.
	void setItemKey(std::uint64_t key) noexcept { itemKey_ = key; }
	/// The key setItemKey() set; 0 for none.
	[[nodiscard]] std::uint64_t itemKey() const noexcept { return itemKey_; }

	/* Signals, fired by the default event hooks */

	Signal<const KeyEvent&> onKey;                 ///< Key event while focused.
	Signal<const CharEvent&> onChar;               ///< Typed character while focused.
	Signal<const MouseMoveEvent&> onMouseMove;     ///< Pointer moved over it, or while it holds the mouse.
	Signal<const MouseButtonEvent&> onMouseButton; ///< Button pressed on it, or released while it holds the mouse.
	Signal<const ScrollEvent&> onScroll;           ///< Scroll with the pointer over it.
	Signal<bool> onFocusChanged;                   ///< Focus gained (true) or lost (false).
	Signal<bool> onHover; ///< Pointer entered (true) or left (false) this panel or one of its descendants.

	/// Asks, once, whether the change a widget is reporting now is what the person typed on the keyboard: a
	/// character or a key of their own going into it, not a paste, an undo, a script or a key pressed for the screen.
	/// Only a text widget ever says so, and never for a secret.
	/// @return true if it is; it says so to the first who asks.
	[[nodiscard]] virtual bool takeTyped() noexcept { return false; }

protected:
	/* Event hooks called by the Window. Widgets override them; call the base to keep the signals firing. */

	/// Handles a key event while focused.
	/// @param event The event.
	virtual void keyEvent(const KeyEvent& event) { onKey(event); }
	/// Handles a typed character while focused.
	/// @param event The event.
	virtual void charEvent(const CharEvent& event) { onChar(event); }
	/// Handles a pointer move over it, or while it holds the mouse.
	/// @param event The event.
	virtual void mouseMoveEvent(const MouseMoveEvent& event) { onMouseMove(event); }
	/// Handles a button press on it, or a release while it holds the mouse.
	/// @param event The event.
	virtual void mouseButtonEvent(const MouseButtonEvent& event) { onMouseButton(event); }
	/// Handles a scroll with the pointer over it.
	/// @param event The event.
	virtual void scrollEvent(const ScrollEvent& event) { onScroll(event); }
	/// Scrolls by a wheel or trackpad amount, for the window: the nearest panel under the pointer that scrolls
	/// takes it, its ancestors don't. The default scrolls the children of a scrollable panel; widgets that scroll
	/// what they draw themselves (lists, tab strips) override it.
	/// @param delta Pixels; positive scrolls towards the end.
	/// @return true if it scrolled.
	virtual bool scrollContent(Vec2 delta) { return isScrollable() && scrollBy(delta); }
	/// Scrolls to where the person dragged its bar.
	/// @param axis The bar's axis.
	/// @param offset From the content's start, as ScrollBar::offset; past the ends, the nearest end.
	virtual void scrollBarTo(ScrollBar::Axis axis, float offset);
	/// Scrolls by a finger's move, or by what carries on once it is lifted: along one axis at a time, so that each
	/// axis scrolls the nearest panel that can. The default is scrollContent(); a widget that takes a wheel's step
	/// along one axis for the other overrides it.
	/// @param delta Pixels, along one axis; positive scrolls towards the end.
	/// @param gesture A number all the moves of one finger share, and no other finger's have.
	/// @return true if it scrolled.
	virtual bool panContent(Vec2 delta, std::uint64_t gesture) {
		static_cast<void>(gesture);
		return scrollContent(delta);
	}
	/// Whether a finger scrolls the panel along an axis: a finger on it then scrolls, rather than drag what holds the
	/// panel. The default is whether its children go past its edges there; a widget that scrolls what it draws itself
	/// overrides it.
	/// @param horizontal true for along x, false for along y.
	/// @return true if one does.
	[[nodiscard]] virtual bool pans(bool horizontal) const noexcept {
		return horizontal ? scrollX_ && (contentMax_.x > size_.x || contentMin_.x < 0.0f)
		                  : scrollY_ && (contentMax_.y > size_.y || contentMin_.y < 0.0f);
	}
	/// Zooms about the middle of two fingers and pans with it. The window asks the panel under the fingers, then its
	/// ancestors, with an event that changes nothing; the first that takes it gets the others.
	/// @param event What the fingers did.
	/// @return true if the panel zooms; false (the default) for its ancestor to be asked.
	virtual bool pinchContent(const PinchEvent& event) {
		static_cast<void>(event);
		return false;
	}
	/// Whether the release being handled only takes its press back (Window::cancellingPress()): what a widget does on
	/// a release, it then doesn't, and what its drag did, it undoes.
	/// @return true while such a release is delivered.
	[[nodiscard]] bool pressCancelled() const noexcept;
	/// Handles a focus change.
	/// @param focused true if it gained the focus.
	virtual void focusEvent(bool focused) { onFocusChanged(focused); }
	/// Handles the pointer entering or leaving.
	/// @param hovered true if it entered.
	virtual void hoverEvent(bool hovered) { onHover(hovered); }

	/// Called at the start of each layout pass, before the size is resolved, so the panel can size itself.
	///
	/// Property changes made here don't trigger another layout.
	virtual void prepareLayout() {}

	/// Called once this panel's frame is known, before its children are laid out, so containers can place
	/// them (with setAnchor() and arrangeSize()). Property changes made here don't trigger another layout.
	virtual void arrange() {}

	/// Whether the panel takes its size on some axis from its children (a stack's fitContent), so a change in
	/// a child changes its size too.
	/// @return false by default.
	[[nodiscard]] virtual bool fitsChildren() const noexcept { return false; }

	/// The size the panel takes once its children are measured, on the axes it fits to them.
	/// @param size Its own size, from its width and height.
	/// @param reference What the children's percentages refer to on the axes it doesn't fit.
	/// @return @p size by default.
	[[nodiscard]] virtual Vec2 fittedSize(Vec2 size, Vec2 reference) {
		static_cast<void>(reference);
		return size;
	}

	/// Draws this panel; the children are drawn after it, on top. The default draws the shadow, fills bounds()
	/// with color() and then gradient() (rounding the corners, if any), then draws the border.
	/// @param painter Clips to bounds().
	virtual void paint(Painter& painter) const;

	/// Draws over the children (the default draws its scroll bars).
	/// @param painter Clips to bounds().
	virtual void paintOver(Painter& painter) const;
	/// Draws its bar along an axis, if it has one with something to scroll: wider while the pointer is near it.
	/// @param painter Clips to bounds().
	/// @param axis The axis.
	void paintScrollBar(Painter& painter, ScrollBar::Axis axis) const;

	/// Tells the window that this panel's layout or drawing changed: the next layout pass lays it out again
	/// (with its ancestors and whatever they place differently), and the next frame draws it again.
	///
	/// Call it whenever something that prepareLayout(), arrange() or paint() reads changes, even something the panel
	/// doesn't own (its measured size is cached until then).
	void invalidate() noexcept;

	/// Tells the window that only this panel's drawing changed (a colour, a caret): the next frame draws it
	/// again, and no layout pass runs for it. When its size or arrangement may change too, call invalidate() instead.
	void invalidatePaint() noexcept;

	/// Whether invalidate() was called since this panel was last laid out: what prepareLayout() keeps from
	/// earlier passes may be out of date only then (or after Window::invalidate()).
	[[nodiscard]] bool isLayoutDirty() const noexcept { return layoutDirty_; }

	/// Sets, from paint(), an opacity the panel's own drawing is drawn with as a group, over setOpacity(): a
	/// translucent shape drawn opaque into the group texture, so the parts of its mesh that overlap aren't darker.
	/// Painting records again when it changes, so nothing is invalidated.
	/// @param opacity From 0 to 1; 1 (the default) asks for nothing.
	void setPaintOpacity(float opacity) const noexcept { paintOpacity_ = opacity; }

	/// Stores a property's new value and calls invalidate(), unless the value is the one already there.
	/// @tparam T The property's type; it must have ==.
	/// @param member The property.
	/// @param value Its new value.
	template <typename T> void setProperty(T& member, std::type_identity_t<T> value) {
		if(member == value) return;
		member = std::move(value);
		invalidate();
	}

	/// Stores the new value of a property that only changes the drawing and calls invalidatePaint(), unless the
	/// value is the one already there.
	/// @tparam T The property's type; it must have ==.
	/// @param member The property.
	/// @param value Its new value.
	template <typename T> void setLook(T& member, std::type_identity_t<T> value) {
		if(member == value) return;
		member = std::move(value);
		invalidatePaint();
	}

	/// Gives a child the size a container decided, for this layout pass, instead of its own.
	/// @param child The child.
	/// @param width Its width, or std::nullopt to keep its own.
	/// @param height Its height, or std::nullopt to keep its own.
	static void arrangeSize(Panel& child, std::optional<float> width, std::optional<float> height) noexcept;

private:
	friend class Window;
	friend class gl::QuadRenderer;
	friend class detail::GeometryCache;
	friend class Stack;  // continues its last arrange from the child-list edits marks_ records
	friend class Drawer; // stows its parent's tucked children as it places them (Drawer::placeChildren())

	/// Where its parent's last layout put a tucked panel, or a Drawer.
	enum class Stowage : std::uint8_t {
		InPlace, ///< Placed as usual: neither tucked nor a drawer, or one with something in it.
		Stowed,  ///< Left out: not placed, drawn or hit (a tucked child, or a drawer with nothing in it).
		Ghosted  ///< Tucked, and placed after the button of an open drawer, drawn faintly.
	};
	/// The opacity a ghosted panel is drawn with, over its own.
	static constexpr float ghostOpacity = 0.35f;

	/// Computes frame, bounds and visibility for this panel and its subtree.
	/// @param origin The parent's frame, moved by its scroll offset: what positions and anchors are measured from.
	/// @param clip The parent's visible area, which clips this panel.
	/// @param parentSize The parent's unclipped size, for percentages and bottom/right anchors.
	/// @param parentShown Whether the parent is shown.
	void layout(const Rect& origin, const Rect& clip, Vec2 parentSize, bool parentShown);
	/// Computes frame, bounds and visibility from the inputs of the pass (layout()'s arguments).
	/// @param origin See layout().
	/// @param clip See layout().
	/// @param parentSize See layout().
	/// @param parentShown See layout().
	void placeFrame(const Rect& origin, const Rect& clip, Vec2 parentSize, bool parentShown);
	/// The parent's clip brought into this panel's layout space through the inverse of its transform.
	/// @param clip The parent's clip, in the parent's layout space.
	/// @return Its bounding box there; the frame when the transform flattens the panel.
	[[nodiscard]] Rect clipInSpace(const Rect& clip) const noexcept;
	/// The positions of a panel's two edges on one axis, if anchored.
	struct AnchoredEdges {
		std::optional<float> start{}; ///< Top or left.
		std::optional<float> end{};   ///< Bottom or right.
	};
	/// Where a panel's two edges go on one axis.
	/// @param edges Its anchored edges there.
	/// @param position Where its start goes when neither is anchored.
	/// @param size Its size there.
	/// @param arranged Whether a container gave it that size (which then wins over the far anchor).
	/// @return Its start and end.
	[[nodiscard]] static std::pair<float, float> alongAxis(AnchoredEdges edges, float position, float size,
	                                                       bool arranged) noexcept;
	/// Makes the size follow the aspect ratio, from the axis that is set (stretched axes count as set).
	/// @param horizontal The anchored left and right edges.
	/// @param vertical The anchored top and bottom edges.
	/// @param parentSize See layout().
	void followAspectRatio(AnchoredEdges horizontal, AnchoredEdges vertical, Vec2 parentSize) noexcept;
	/// Tells the window that panels came, went, moved or changed id: anchors to other panels find them again.
	void treeChanged() noexcept;
	/// Marks this panel as needing layout, and its ancestors as having a descendant that does.
	void markLayoutDirty() noexcept;
	/// Marks this panel's drawing as out of date, and its ancestors as having a descendant whose is.
	void markPaintDirty() noexcept;
	/// Marks this panel's presentation as changed: the renderer visits it (and draws it again where that changes
	/// its drawing) without recording what did not change.
	void markPresentation() noexcept;
	/// Applies the aspect ratio to a size: the axis that is set leads, within the other's bounds.
	/// @param size The size, within its bounds.
	/// @param widthSet Whether the width is set (non-zero, stretched or given by a container).
	/// @param heightSet Whether the height is set.
	/// @param reference The parent's size, for percentages.
	/// @return The size; unchanged without a ratio, or with both or neither axis set.
	[[nodiscard]] Vec2 withAspectRatio(Vec2 size, bool widthSet, bool heightSet, Vec2 reference) const noexcept;
	/// Lays out the children (not overlays) inside this panel's frame, moved by the scroll offset.
	void layoutChildren();
	/// How far this panel has to scroll for an area of its content to show.
	/// @param area The area, in the space of frame().
	/// @return The change of its scroll offset; 0 along what doesn't scroll. The area's start wins when it is too large.
	[[nodiscard]] Vec2 scrollFor(const Rect& area) const noexcept;
	/// The child that is shown alone, or holds the panel that is (Window::showAlone()).
	/// @return It, or nullptr: the panel shown alone itself has none.
	[[nodiscard]] Panel* childAlone() const noexcept;
	/// Lays out the children with one of them filling this panel, and the others hidden.
	/// @param alone The one (childAlone()).
	void layoutAlone(const Panel& alone);
	/// The absolute position of an anchored edge.
	/// @param edge The edge.
	/// @param origin See layout().
	/// @param parentSize See layout().
	/// @return The position, or std::nullopt if the edge isn't anchored (or its other panel isn't there).
	[[nodiscard]] std::optional<float> anchoredEdge(Edge edge, const Rect& origin, Vec2 parentSize) const;
	/// Whether this panel's frame is final for a layout pass.
	/// @param pass The pass.
	/// @return true if the pass laid it out already, or skipped it or an ancestor.
	[[nodiscard]] bool isSettled(std::uint64_t pass) const noexcept;
	/// The position of an edge anchored to another panel's edge.
	/// @param edge The edge; its bit in targetEdges_ is set.
	/// @return The position, or std::nullopt if the other panel isn't there.
	[[nodiscard]] std::optional<float> targetEdge(Edge edge) const;
	/// placeFrame()'s first step: the size the panel has before its anchors stretch it, arranged, its own
	/// within its bounds, or fitted to its children.
	/// @param parentSize What percentages refer to.
	void sizeOwn(Vec2 parentSize);
	/// placeFrame()'s second step: the frame its anchors, position and size give it, left to right.
	/// @param origin The parent's content origin.
	/// @param parentSize The parent's content size.
	/// @return The frame.
	[[nodiscard]] Rect anchoredFrame(const Rect& origin, Vec2 parentSize);
	/// placeFrame()'s third step: mirrors the frame in a right-to-left parent, or in an overlay flipped to the
	/// opposite side.
	/// @param rect The frame.
	/// @param origin The parent's content origin.
	/// @param parentSize The parent's content size.
	void mirrorFrame(Rect& rect, const Rect& origin, Vec2 parentSize) const noexcept;
	/// placeFrame()'s last step: the bounds (the frame clipped), the children's clip and whether it is shown.
	/// @param rect The frame.
	/// @param clip The parent's clip.
	/// @param parentShown Whether the parent is shown.
	void clipFrame(Rect rect, const Rect& clip, bool parentShown);
	/// layout() without the verify mode's check: what every panel but the window's root runs.
	/// @param origin See layout().
	/// @param clip See layout().
	/// @param parentSize See layout().
	/// @param parentShown See layout().
	void layoutPass(const Rect& origin, const Rect& clip, Vec2 parentSize, bool parentShown);
	/// The verify mode's check (AFFRESCOUI_VERIFY_LAYOUT=1), on the window's root after its pass: lays the tree
	/// out again from scratch with the same arguments and logs and counts every difference (LayoutVerify.cpp).
	/// @param origin See layout().
	/// @param clip See layout().
	/// @param parentSize See layout().
	/// @param parentShown See layout().
	void checkFullPass(const Rect& origin, const Rect& clip, Vec2 parentSize, bool parentShown);
	/// Lists a child in this panel's marks, if it has them (see detail::ChildMarks): it changed, or a panel
	/// below it did.
	/// @param child The child.
	void list(Panel& child) noexcept;
	/// Takes children that are leaving out of this panel's marks, and takes back what they contributed, before
	/// they are destroyed or handed back.
	/// @param leaving The children.
	void unlist(std::span<const std::unique_ptr<Panel>> leaving) noexcept;
	/// Records a child-list edit for this panel's marks, and lists the child that came, if any.
	/// @param index The lowest child index the edit touched.
	/// @param came The child that came there, or nullptr.
	void edited(std::size_t index, Panel* came);
	/// Records what a child now contributes to overlaysBelow_ and anchorsBelow_ in this panel's marks.
	/// @param child The child, just visited.
	void recount(Panel& child) noexcept;
	/// Whether a walk may visit only the listed children: this panel has marks, gives the children what it gave
	/// them last time, none of them has an anchor to another panel at or below it, and the window doesn't lay out
	/// every panel.
	/// @param origin What the walk gives the children.
	/// @param inner See contentSize().
	/// @return true if so.
	[[nodiscard]] bool walksListedOnly(const Rect& origin, Vec2 inner) const noexcept;
	/// Lays out the listed children only (see walksListedOnly()), and keeps the marks.
	/// @param origin See layoutChildren().
	/// @param inner See contentSize().
	void layoutListedChildren(const Rect& origin, Vec2 inner);
	/// Lays out every child (not overlays), and rebuilds the marks if this panel has them or gets them now.
	/// @param origin See layoutChildren().
	/// @param inner See contentSize().
	void layoutEveryChild(const Rect& origin, Vec2 inner);
	/// Whether no child that layoutChildren() would visit has layoutDirty_ set: the children measure as they
	/// did. With marks only the listed children are read (a dirty child is always listed).
	/// @return true if so.
	[[nodiscard]] bool childrenClean() const noexcept;
	/// The window's measure generation (see measuredSize()), for a container's cache.
	/// @return 0 without a window.
	[[nodiscard]] std::uint64_t measureGeneration() const noexcept;
	/// Whether the pass lays out every panel from scratch (Window::invalidate()): no cache is used.
	/// @return true if so, or without a window.
	[[nodiscard]] bool laysOutAll() const noexcept;

	/// An anchor to another panel's edge.
	struct AnchorTarget {
		std::string id; ///< The other panel.
		Edge edge;      ///< Its edge.
		float offset;   ///< Added to that edge's position.
		/// The panel @ref id found, kept while the window's tree generation is @ref found's (no panel came or
		/// went) and it still has that id: the tree isn't searched on every pass. Never dereferenced once the
		/// generation moved on.
		mutable const Panel* other = nullptr;
		mutable std::uint64_t found = 0; ///< The tree generation @ref other was found in; 0: not yet.

		/// Equal when they name the same edge of the same panel, at the same offset.
		/// @param that The other target.
		/// @return true if so.
		bool operator==(const AnchorTarget& that) const noexcept {
			return id == that.id && edge == that.edge && offset == that.offset;
		}
	};

	/// What a layout pass gave this panel. The next pass skips the panel and its subtree when they are the
	/// same, nothing in the subtree changed, and nothing in it is anchored to another panel.
	struct LayoutInputs {
		Rect origin;                         ///< See layout().
		Rect clip;                           ///< See layout().
		Vec2 parentSize;                     ///< See layout().
		std::optional<float> arrangedWidth;  ///< The width its container gave it.
		std::optional<float> arrangedHeight; ///< The height its container gave it.
		bool parentShown = false;            ///< See layout().

		/// Equal when every member is equal.
		bool operator==(const LayoutInputs&) const = default;
	};

	/// A size measuredSize() computed, kept until the panel changes.
	struct MeasuredSize {
		Vec2 reference;               ///< What its percentages referred to.
		Vec2 size;                    ///< The size.
		std::uint64_t generation = 0; ///< The window's measure generation (Window::invalidate() starts a new one).
	};

	/// Whether this panel itself and what a layout pass gives it are as they were: its frame and how it arranges
	/// its children stay, and only the panels below that changed need laying out (none: the pass leaves the subtree
	/// as it is).
	/// @param origin See layout().
	/// @param clip See layout().
	/// @param parentSize See layout().
	/// @param parentShown See layout().
	/// @return true if so.
	[[nodiscard]] bool hasSameInputs(const Rect& origin, const Rect& clip, Vec2 parentSize,
	                                 bool parentShown) const noexcept;

	/// Takes ownership of a new last child.
	/// @param child The child.
	void adopt(std::unique_ptr<Panel> child);

	/// Sets the window of this panel and its subtree.
	/// @param window The window, or nullptr.
	void attachTo(Window* window) noexcept;

	std::string id_;                               ///< See id().
	Panel* parent_ = nullptr;                      ///< Not owning.
	Window* window_ = nullptr;                     ///< Not owning.
	std::vector<std::unique_ptr<Panel>> children_; ///< Back to front.

	Length x_, y_;                                       ///< Position on unanchored axes.
	Length width_, height_;                              ///< Size.
	Length minWidth_, minHeight_;                        ///< Minimum size.
	std::optional<Length> maxWidth_, maxHeight_;         ///< Maximum size, if any.
	float aspectRatio_ = 0.0f;                           ///< See aspectRatio().
	float shrink_ = 0.0f;                                ///< See shrink().
	std::optional<Length> basis_;                        ///< See basis().
	std::optional<CrossAlign> alignSelf_;                ///< See alignSelf().
	std::optional<CrossAlign> justifySelf_;              ///< See justifySelf().
	GridCell gridCell_;                                  ///< See gridCell().
	WritingDirection writingDirection_ = WritingDirection::Inherit; ///< See writingDirection().
	bool rightToLeft_ = false;                                      ///< See rightToLeft().
	std::array<std::optional<Length>, 4> anchors_;       ///< Indexed by Edge.
	std::array<std::optional<AnchorTarget>, 4> targets_; ///< Anchors to other panels, indexed by Edge.
	std::uint8_t targetEdges_ = 0; ///< A bit per edge (1 << Edge) whose targets_ is set, read on every pass.
	float grow_ = 0.0f;            ///< See grow().
	std::optional<float> arrangedWidth_, arrangedHeight_; ///< Set by a container for this pass (arrangeSize()).
	Color color_ = colors::panel;                         ///< Background.
	CornerRadii radii_;                                   ///< See cornerRadii().
	float borderWidth_ = 0.0f;                            ///< See borderWidth().
	Color borderColor_ = colors::black;                   ///< See borderColor().
	Shadow shadow_;                                       ///< See shadow().
	std::shared_ptr<const Gradient> gradient_;            ///< See gradient().
	std::unique_ptr<const Backdrop> backdrop_;            ///< See backdrop(); apart, as few panels have one.
	std::unique_ptr<const Momentum> momentum_;            ///< See momentum(); apart, as few panels have one.
	bool visible_ = true;                                 ///< See setVisible().
	bool tucked_ = false;                                 ///< See setTucked().
	bool drawer_ = false;                                 ///< It is a Drawer (placed last by its parent).
	Stowage stowage_ = Stowage::InPlace;                  ///< See Stowage.
	bool cached_ = false;                                 ///< See setCached().
	float opacity_ = 1.0f;                                ///< See setOpacity().
	mutable float paintOpacity_ = 1.0f;                   ///< See setPaintOpacity().
	bool hitThrough_ = false;                             ///< See setHitThrough().
	bool takesPress_ = false;                             ///< See setTakesPress().
	TouchDrag touchDrag_ = TouchDrag::None;               ///< See setTouchDrag().
	bool overflowVisible_ = false;                        ///< See setOverflowVisible().
	Rect contentInset_;                                   ///< See setContentInset().
	Affine2 transform_;                                   ///< See transform().
	Vec2 transformOrigin_{0.5f, 0.5f};                    ///< See transformOrigin().
	Affine2 parentTransform_;                             ///< See parentTransform().
	Cursor cursor_ = Cursor::Arrow;                       ///< See setCursor().
	std::string tooltip_;                                 ///< See tooltip().
	std::string role_;                                    ///< See accessibleRole().
	std::string accessibleLabel_;                         ///< See accessibleLabel().
	std::string description_;                             ///< See accessibleDescription().
	AccessibleState state_;                               ///< See accessibleState().

	bool scrollX_ = false, scrollY_ = false; ///< See setScrollable().
	Vec2 scroll_;                            ///< See scrollOffset().
	Vec2 contentMin_, contentMax_;           ///< The children's extent, unscrolled, relative to the frame.

	bool overlay_ = false;                   ///< See setOverlay().
	std::string overlayAnchor_;              ///< See setOverlay().
	Placement placement_ = Placement::Below; ///< See setOverlay().
	bool flip_ = false;                      ///< See setOverlay().
	bool flipped_ = false;                   ///< See isFlipped().

	/// What setSnapshot() set, and what the window last drew of it.
	struct Snapshot {
		float scale = 1.0f;           ///< Pixels per window unit.
		SnapshotHandler onImage;      ///< Given each new image.
		std::uint64_t pass = 0;       ///< The window's layout pass when it was last drawn.
		std::uint64_t generation = 0; ///< The window's paint generation then.
		bool drawn = false;           ///< Drawn since setSnapshot().
	};
	/// It is shown alone, or holds the panel that is (Window::showAlone()): it fills its parent, whatever its place in
	/// it, and is shown whatever hides it there.
	bool alone_ = false;
	std::unique_ptr<Snapshot> snapshot_; ///< See setSnapshot(); null for an ordinary panel.

	std::uint64_t layoutPass_ = 0;         ///< The window's layout pass this panel was last laid out in.
	std::uint64_t skippedPass_ = 0;        ///< The window's layout pass that last skipped this panel and its subtree.
	LayoutInputs laidOut_;                 ///< What the last pass gave it, once laid out (see hasSameInputs()).
	std::optional<MeasuredSize> measured_; ///< See measuredSize(); nullopt once something changed.
	bool layoutDirty_ = true;              ///< Its own properties changed since it was last laid out.
	bool layoutBelow_ = false;             ///< A descendant's layoutDirty_ is set.
	bool anchorsBelow_ = false;            ///< It or a descendant is anchored to another panel: never skipped.
	bool overlaysBelow_ = false;           ///< A descendant is an overlay or a snapshot, for Window::layoutOverlays().
	Rect frame_;                           ///< See frame().
	Rect bounds_;                          ///< See bounds().
	Rect childClip_;                       ///< See childClip().
	Vec2 size_;                            ///< See resolvedSize().
	bool shown_ = false;                   ///< See isShown().
	bool listed_ = false;                  ///< It is in its parent's marks (see detail::ChildMarks).
	bool countsOverlay_ = false;           ///< What it contributes to its parent's marks' overlay count.
	bool countsAnchor_ = false;            ///< What it contributes to its parent's marks' anchor count.
	bool leaving_ = false;                 ///< Its parent is taking it out of its marks (see unlist()).
	std::unique_ptr<detail::ChildMarks> marks_; ///< Its children listed, once it has many; null until then.

	bool paintStale_ = true;                          ///< Its drawing changed since the renderer last recorded it.
	bool paintBelow_ = false;                         ///< A descendant's paintStale_ is set.
	MorphPolicy morphPolicy_ = MorphPolicy::Inherit;  ///< See morphPolicy(); here, it takes no room of its own.
	MorphTimingOverride morphTiming_{};               ///< See morphTiming().
	std::unique_ptr<detail::PanelGeometry> geometry_; ///< What it drew last, kept by the renderer; null until drawn.

	std::uint64_t morphKey_ = 0;                 ///< See morphKey().
	std::uint64_t itemKey_ = 0;                  ///< See itemKey().
	std::unique_ptr<Presentation> presentation_; ///< See presentation(); null while it is drawn as laid out.
};

} // namespace affresco
