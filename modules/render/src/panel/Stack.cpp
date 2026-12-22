/// @file
/// Stack and Grid: they measure their children, hand the sizes to the pure layout functions (layout/Flex,
/// layout/Grid), and turn the placements into anchors and arranged sizes.

#include "affresco/render/Stack.hpp"

#include "affresco/render/Drawer.hpp"

#include "layout/Flex.hpp"
#include "layout/Grid.hpp"
#include "panel/ChildMarks.hpp"
#include "panel/LayoutCounters.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace affresco {

namespace {

/// The children a container places: visible, not overlays and not tucked, then its drawer (Drawer::placeChildren()).
/// @param panel The container.
/// @param result Set to the children, in order.
void placed(Panel& panel, std::vector<Panel*>& result) { Drawer::placeChildren(panel, result); }

/// The children a container places: visible, not overlays and not tucked, then its drawer.
/// @param panel The container.
/// @return The children, in order.
std::vector<Panel*> placed(Panel& panel) {
	std::vector<Panel*> result;
	result.reserve(panel.children().size());
	placed(panel, result);
	return result;
}

/// The lists a stack fills as it lays its children out, kept from one layout to the next so a layout allocates
/// nothing once they have grown.
struct Scratch {
	std::vector<Panel*> children;                  ///< The children placed.
	std::vector<detail::FlexItem> items;           ///< Their items.
	std::vector<detail::FlexPlacement> placements; ///< Their placements.
};

/// Lends a stack's layout the lists of its depth on this thread, for as long as it lasts: layouts nest, as a
/// child's size may lay out a stack inside it.
class ScratchLease {
public:
	/// Takes the lists of the next depth.
	ScratchLease() {
		if(depth() == pool().size()) pool().push_back(std::make_unique<Scratch>()); // its address stays as it grows
		scratch_ = pool()[depth()++].get();
	}
	/// Gives them back.
	~ScratchLease() { --depth(); }
	ScratchLease(const ScratchLease&) = delete;
	ScratchLease& operator=(const ScratchLease&) = delete;
	ScratchLease(ScratchLease&&) = delete;
	ScratchLease& operator=(ScratchLease&&) = delete;
	/// The lists.
	[[nodiscard]] Scratch& operator*() const noexcept { return *scratch_; }

private:
	/// This thread's lists, one set per depth.
	static std::vector<std::unique_ptr<Scratch>>& pool() {
		thread_local std::vector<std::unique_ptr<Scratch>> lists;
		return lists;
	}
	/// How many are lent on this thread.
	static std::size_t& depth() {
		thread_local std::size_t lent = 0;
		return lent;
	}
	Scratch* scratch_; ///< The lists lent.
};

/// A maximum, resolved.
/// @param maximum The maximum, if any.
/// @param reference What percentages refer to.
/// @return In pixels; infinity for none.
float maximumOf(const std::optional<Length>& maximum, float reference) noexcept {
	return maximum ? maximum->resolve(reference) : std::numeric_limits<float>::infinity();
}

/// A pair's value along a direction.
/// @param pair Width and height, or x and y.
/// @param row Whether the direction is a row.
/// @return Its x in a row, its y in a column.
float along(Vec2 pair, bool row) noexcept { return row ? pair.x : pair.y; }

/// A pair's value across a direction.
/// @param pair Width and height, or x and y.
/// @param row Whether the direction is a row.
/// @return Its y in a row, its x in a column.
float across(Vec2 pair, bool row) noexcept { return row ? pair.y : pair.x; }

/// Gives a child stretched across, with a ratio and no length of its own along the direction, the size along
/// it that the stretched size and the ratio make.
/// @param child The child.
/// @param row Whether the container is a row.
/// @param crossRoom The container's size across.
/// @param item The child's item, with its alignment.
void followStretchedRatio(const Panel& child, bool row, float crossRoom, detail::FlexItem& item) {
	const Length ownMain = row ? child.width() : child.height();
	if(!(child.aspectRatio() > 0.0f) || ownMain.value != 0.0f || child.basis() || item.align != CrossAlign::Stretch)
		return;
	const float stretched = std::max(std::min(crossRoom, item.maxCross), item.minCross);
	item.base = row ? stretched * child.aspectRatio() : stretched / child.aspectRatio();
	item.sized = true;
}

/// What the flexible layout needs to know about a child.
/// @param child The child, measured with no arranged size.
/// @param row Whether the container is a row.
/// @param size The container's size.
/// @param align The container's alignment across.
/// @return The item.
detail::FlexItem flexItem(Panel& child, bool row, Vec2 size, std::optional<CrossAlign> align) {
	if(detail::LayoutCounters* counters = detail::layoutCounters()) ++counters->flexItems;
	const Vec2 measured = child.measuredSize(size);
	const Vec2 minimum{child.minWidth().resolve(size.x), child.minHeight().resolve(size.y)};
	const Vec2 maximum{maximumOf(child.maxWidth(), size.x), maximumOf(child.maxHeight(), size.y)};
	const std::optional<Length> basis = child.basis();
	detail::FlexItem item{.base = basis ? basis->resolve(along(size, row)) : along(measured, row),
	                      .minMain = along(minimum, row),
	                      .maxMain = along(maximum, row),
	                      .cross = across(measured, row),
	                      .minCross = across(minimum, row),
	                      .maxCross = across(maximum, row),
	                      .grow = child.grow(),
	                      .shrink = child.shrink(),
	                      .align = child.alignSelf() ? child.alignSelf() : align,
	                      .sized = basis.has_value()};
	followStretchedRatio(child, row, across(size, row), item);
	return item;
}

/// The edges a direction places children from: along it, and across it.
struct FlowEdges {
	Edge start;      ///< Where it starts along.
	Edge end;        ///< Where it ends along.
	Edge crossStart; ///< Where it starts across.
	Edge crossEnd;   ///< Where it ends across.
};

/// The edges of a row or a column.
/// @param row Whether it is a row.
/// @return Left to right and top to bottom for a row; top to bottom and left to right for a column.
constexpr FlowEdges flowEdges(bool row) noexcept {
	if(row) return {Edge::Left, Edge::Right, Edge::Top, Edge::Bottom};
	return {Edge::Top, Edge::Bottom, Edge::Left, Edge::Right};
}

/// The flexible layout's view of a stack.
/// @param row Whether it is a row.
/// @param size Its content size.
/// @param gaps Its row gap and column gap.
/// @param justify Its justification.
/// @param wrap Whether it wraps.
/// @return The options.
detail::FlexOptions flexOptions(bool row, Vec2 size, std::array<float, 2> gaps, Justify justify, bool wrap) {
	const auto [rowGap, columnGap] = gaps;
	return {.main = row ? size.x : size.y,
	        .cross = row ? size.y : size.x,
	        .gap = row ? columnGap : rowGap,
	        .lineGap = row ? rowGap : columnGap,
	        .justify = justify,
	        .wrap = wrap};
}

} // namespace

Stack::Stack() { setColor(colors::transparent); }

void Stack::setGap(float gap) { setProperty(gap_, gap); }

void Stack::setRowGap(std::optional<float> gap) { setProperty(rowGap_, gap); }

void Stack::setColumnGap(std::optional<float> gap) { setProperty(columnGap_, gap); }

void Stack::setAlignment(Align alignment) {
	setJustify(alignment == Align::Center ? Justify::Center : alignment == Align::End ? Justify::End : Justify::Start);
}

Align Stack::alignment() const noexcept {
	return justify_ == Justify::Center ? Align::Center : justify_ == Justify::End ? Align::End : Align::Start;
}

void Stack::setJustify(Justify justify) { setProperty(justify_, justify); }

void Stack::setAlignItems(std::optional<CrossAlign> align) { setProperty(alignItems_, align); }

void Stack::setDirection(Direction direction) { setProperty(direction_, direction); }

void Stack::setWrap(bool wrap) { setProperty(wrap_, wrap); }

void Stack::setFitContent(bool width, bool height) {
	setProperty(fitWidth_, width);
	setProperty(fitHeight_, height);
}

Vec2 Stack::fittedSize(Vec2 size, Vec2 reference) {
	const bool row = direction_ == Direction::Row;
	const ScratchLease lease;
	std::vector<Panel*>& children = (*lease).children;
	placed(*this, children);
	float length = 0.0f, thickness = 0.0f;
	for(Panel* child : children) {
		const Vec2 measured = child->measuredSize(size);
		const std::optional<Length> basis = child->basis();
		length += basis ? basis->resolve(along(size, row)) : along(measured, row);
		thickness = std::max(thickness, across(measured, row));
	}
	if(children.size() > 1)
		length += static_cast<float>(children.size() - 1) * (row ? columnGap_.value_or(gap_) : rowGap_.value_or(gap_));
	const Rect& inset = contentInset();
	const Vec2 content = row ? Vec2{length + inset.left + inset.right, thickness + inset.top + inset.bottom}
	                         : Vec2{thickness + inset.left + inset.right, length + inset.top + inset.bottom};
	if(fitWidth_)
		size.x = std::max(std::min(content.x, maximumOf(maxWidth(), reference.x)), minWidth().resolve(reference.x));
	if(fitHeight_)
		size.y = std::max(std::min(content.y, maximumOf(maxHeight(), reference.y)), minHeight().resolve(reference.y));
	return size;
}

// The edit record is cleared last: the anchors and sizes given here list (and mark as changed) the children they move
void Stack::arrange() {
	const bool row = direction_ == Direction::Row;
	const Vec2 size = contentSize();
	if(!continueArrange(row, size)) arrangeAll(row, size);
	if(marks_) {
		marks_->lowestEdit = detail::noEdit;
		marks_->childChanged = false;
	}
}

// Measured as itself: the arranged size a child had is not read by its measure
void Stack::arrangeAll(bool row, Vec2 size) {
	if(detail::LayoutCounters* counters = detail::layoutCounters()) ++counters->fullArranges;
	const ScratchLease lease;
	auto& [children, items, placements] = *lease;
	placed(*this, children);

	items.clear();
	for(Panel* child : children) items.push_back(flexItem(*child, row, size, alignItems_));

	const detail::FlexOptions options =
	    flexOptions(row, size, {rowGap_.value_or(gap_), columnGap_.value_or(gap_)}, justify_, wrap_);
	detail::layoutFlex(options, items, placements);
	for(std::size_t i = 0; i < children.size(); ++i) place(*children[i], placements[i], row);

	if(!marks_) return;
	detail::ArrangedLine& line = marks_->line;
	line.alone = children.size() == children_.size() && detail::placesEachAlone(options, items);
	if(!line.alone) return;
	line.inputs = {options, row, alignItems_, size, measureGeneration()};
	line.starts.clear();
	for(const detail::FlexPlacement& placement : placements) line.starts.push_back(placement.main);
	detail::FlexPlacement last;
	line.starts.push_back(items.empty() ? 0.0f
	                                    : detail::placeNext(options, items.back(), placements.back().main, last));
}

// The children before the lowest edit are the ones the last arrange placed, measured as they were (none changed, the
// stack and the window measure as they did); in a line that places each alone they keep their places
bool Stack::continueArrange(bool row, Vec2 size) {
	if(!marks_ || marks_->childChanged || !marks_->line.alone || laysOutAll()) return false;
	detail::ArrangedLine& line = marks_->line;
	const std::size_t count = children_.size();
	const std::size_t kept = std::min({marks_->lowestEdit, line.starts.size() - 1U, count});
	const detail::FlexOptions options =
	    flexOptions(row, size, {rowGap_.value_or(gap_), columnGap_.value_or(gap_)}, justify_, wrap_);
	if(kept == 0 || line.inputs != detail::LineInputs{options, row, alignItems_, size, measureGeneration()})
		return false;

	const ScratchLease lease;
	auto& [children, items, placements] = *lease;
	children.clear();
	items.clear();
	for(std::size_t i = kept; i < count; ++i) {
		Panel& child = *children_[i];
		if(!child.isVisible() || child.isOverlay()) return false;
		children.push_back(&child);
		items.push_back(flexItem(child, row, size, alignItems_));
	}
	if(!detail::placesEachAlone(options, items)) return false;

	if(detail::LayoutCounters* counters = detail::layoutCounters()) ++counters->continuedArranges;
	line.starts.resize(kept + 1U);
	float next = line.starts.back();
	detail::FlexPlacement placement;
	for(std::size_t i = 0; i < children.size(); ++i) {
		next = detail::placeNext(options, items[i], next, placement);
		line.starts.push_back(next);
		place(*children[i], placement, row);
	}
	return true;
}

void Stack::place(Panel& child, const detail::FlexPlacement& placement, bool row) {
	const auto [start, end, crossStart, crossEnd] = flowEdges(row);
	child.clearAnchor(placement.fromEnd ? start : end);
	child.setAnchor(placement.fromEnd ? end : start, px(placement.main));
	if(placement.crossOffset) {
		child.clearAnchor(crossEnd);
		child.setAnchor(crossStart, px(*placement.crossOffset));
	}
	if(row) arrangeSize(child, placement.mainSize, placement.crossSize);
	else arrangeSize(child, placement.crossSize, placement.mainSize);
}

namespace {

/// Whether a container places a child, as Drawer::placeChildren() does, its Drawer left out: what indexAt() and
/// cellAt() count.
/// @param child The child.
/// @return true if it is visible, neither an overlay nor tucked, and not a Drawer.
bool shownChild(const Panel& child) {
	return child.isVisible() && !child.isOverlay() && !child.isTucked() && !dynamic_cast<const Drawer*>(&child);
}

/// A panel's content box in its layout space, scrolled: where its children's anchors start.
/// @param panel The panel.
/// @return The box.
Rect contentOrigin(const Panel& panel) noexcept {
	const Rect& frame = panel.frame();
	const Rect& inset = panel.contentInset();
	const Vec2 scroll = panel.scrollOffset();
	return {frame.left + inset.left - scroll.x, frame.top + inset.top - scroll.y, frame.right - inset.right - scroll.x,
	        frame.bottom - inset.bottom - scroll.y};
}

/// How a stack's children are read in order around a point (Stack::indexAt()).
struct Reading {
	bool row = false;         ///< Along x (lines are rows), else along y (lines are columns).
	bool wraps = false;       ///< Whether lines wrap.
	bool rightToLeft = false; ///< Whether x runs from the right.
};

/// Whether a child comes before a point in a stack's order: on an earlier line, or along the point's line before it
/// (Sculpt's rule, with the writing direction).
/// @param rect The child's frame.
/// @param point The point, in the same space.
/// @param reading How the stack reads.
/// @return true if it does.
bool comesBefore(const Rect& rect, Vec2 point, Reading reading) noexcept {
	const float centreX = (rect.left + rect.right) / 2.0f, centreY = (rect.top + rect.bottom) / 2.0f;
	const bool beforeAlongX = reading.rightToLeft ? centreX > point.x : centreX < point.x;
	if(reading.row) {
		if(!reading.wraps) return beforeAlongX;
		return rect.bottom < point.y || (rect.top <= point.y && beforeAlongX);
	}
	if(!reading.wraps) return centreY < point.y;
	const bool earlierLine = reading.rightToLeft ? rect.left > point.x : rect.right < point.x;
	const bool sameLine = rect.left <= point.x && point.x <= rect.right;
	return earlierLine || (sameLine && centreY < point.y);
}

} // namespace

std::size_t Stack::indexAt(Vec2 point) const {
	const std::optional<Vec2> local = toLocal(point);
	if(!local) return 0;
	const Reading reading{direction_ == Direction::Row, wrap_, rightToLeft()};
	std::size_t index = 0;
	for(const auto& child : children())
		if(shownChild(*child) && comesBefore(child->frame(), *local, reading)) ++index;
	return index;
}

Grid::Grid() : columns_(2, Track::fraction(1.0f)) { setColor(colors::transparent); }

std::optional<Grid::Cell> Grid::cellAt(Vec2 point) const {
	const std::optional<Vec2> local = toLocal(point);
	if(!local) return std::nullopt;
	const Rect origin = contentOrigin(*this);
	const float x = rightToLeft() ? origin.right - local->x : local->x - origin.left;
	const std::optional<std::size_t> column = detail::trackAt(columnStarts_, columnSizes_, x);
	const std::optional<std::size_t> row = detail::trackAt(rowStarts_, rowSizes_, local->y - origin.top);
	if(!column || !row) return std::nullopt;

	// The cell in the layout space, mirrored as the children are in a right-to-left grid
	const float left = origin.left + columnStarts_[*column], top = origin.top + rowStarts_[*row];
	Rect cell{left, top, left + columnSizes_[*column], top + rowSizes_[*row]};
	if(rightToLeft())
		cell = {origin.left + origin.right - cell.right, cell.top, origin.left + origin.right - cell.left, cell.bottom};
	Cell found{*row, *column, nullptr};
	float most = 0.0f;
	for(const auto& child : children()) {
		if(!shownChild(*child)) continue;
		const Rect& frame = child->frame();
		const float overlap = std::max(std::min(frame.right, cell.right) - std::max(frame.left, cell.left), 0.0f) *
		                      std::max(std::min(frame.bottom, cell.bottom) - std::max(frame.top, cell.top), 0.0f);
		if(overlap > most) {
			most = overlap;
			found.child = child.get();
		}
	}
	return found;
}

void Grid::setColumns(int columns) {
	setColumns(std::vector<Track>(static_cast<std::size_t>(std::clamp(columns, 1, static_cast<int>(maxGridTracks))),
	                              Track::fraction(1.0f)));
}

void Grid::setColumns(std::vector<Track> columns) {
	if(columns.empty()) columns.push_back(Track::fraction(1.0f));
	if(columns.size() > maxGridTracks) columns.resize(maxGridTracks);
	setProperty(columns_, std::move(columns));
}

void Grid::setRows(std::vector<Track> rows) {
	if(rows.size() > maxGridTracks) rows.resize(maxGridTracks);
	setProperty(rows_, std::move(rows));
}

void Grid::setGap(float gap) { setProperty(gap_, gap); }

void Grid::setRowGap(std::optional<float> gap) { setProperty(rowGap_, gap); }

void Grid::setColumnGap(std::optional<float> gap) { setProperty(columnGap_, gap); }

void Grid::setJustifyItems(CrossAlign align) { setProperty(justifyItems_, align); }

void Grid::setAlignItems(CrossAlign align) { setProperty(alignItems_, align); }

namespace {

/// Where a child sits in its cell along one axis.
/// @param align Its alignment.
/// @param start The cell's start.
/// @param cell The cell's size.
/// @param own The child's own size.
/// @return Its offset from the grid's edge.
float placedIn(CrossAlign align, float start, float cell, float own) noexcept {
	switch(align) {
	case CrossAlign::Center:
		return start + (cell - own) / 2.0f;
	case CrossAlign::End:
		return start + cell - own;
	case CrossAlign::Start:
	case CrossAlign::Stretch:
		return start;
	}
	return start;
}

/// Whether any of a grid's tracks takes its size from its content.
/// @param tracks The declared tracks.
/// @param count How many tracks there are (the implicit ones are content tracks).
/// @return true if so.
bool hasContentTracks(const std::vector<Track>& tracks, std::size_t count) {
	return count > tracks.size() || std::ranges::any_of(tracks, [](const Track& track) {
		       return track.minimum.unit == TrackUnit::Content || track.maximum.unit == TrackUnit::Content;
	       });
}

/// The size of the tracks from one to another, with the gaps between them.
/// @param starts Where each track starts.
/// @param sizes Each track's size.
/// @param first The first track.
/// @param span How many tracks.
/// @return The size.
float spanned(const std::vector<float>& starts, const std::vector<float>& sizes, std::size_t first, std::size_t span) {
	const std::size_t last = first + span - 1;
	return starts[last] + sizes[last] - starts[first];
}

/// The cells the children ask for, and how many columns the grid has: children that ask for a column past the
/// declared ones add columns, up to maxGridTracks.
/// @param children The grid's placed children.
/// @param declared How many columns the grid declares.
/// @param cells Set to each child's cell, in order.
/// @return The number of columns.
std::size_t gridCells(const std::vector<Panel*>& children, std::size_t declared, std::vector<GridCell>& cells) {
	cells.reserve(children.size());
	std::size_t columnCount = declared;
	for(const Panel* child : children) {
		cells.push_back(child->gridCell());
		const GridCell& cell = cells.back();
		if(cell.column > 0)
			columnCount =
			    std::max(columnCount, static_cast<std::size_t>(cell.column - 1 + std::max(cell.columnSpan, 1)));
	}
	return std::min(columnCount, maxGridTracks);
}

} // namespace

void Grid::arrange() {
	const std::vector<Panel*> children = placed(*this);
	const Vec2 size = contentSize();
	const float rowGap = rowGap_.value_or(gap_), columnGap = columnGap_.value_or(gap_);

	std::vector<GridCell> cells;
	const std::size_t columnCount = gridCells(children, columns_.size(), cells);
	std::vector<detail::GridArea> areas;
	const std::size_t rowsUsed = detail::placeGridItems(columnCount, cells, areas);

	// Columns first: the children's heights may depend on the width their cells give them
	std::vector<Vec2> own(children.size());
	std::vector<detail::TrackContent> contents;
	const auto horizontal = [this](const Panel& child) { return child.justifySelf().value_or(justifyItems_); };
	const bool measureWidths =
	    hasContentTracks(columns_, columnCount) ||
	    std::ranges::any_of(children, [&](const Panel* child) { return horizontal(*child) != CrossAlign::Stretch; });
	for(std::size_t i = 0; i < children.size(); ++i) {
		arrangeSize(*children[i], std::nullopt, std::nullopt);
		if(!measureWidths) continue;
		own[i].x = children[i]->measuredWidth(size.x);
		contents.push_back({areas[i].column, areas[i].columnSpan, own[i].x});
	}
	std::vector<float>& columnSizes = columnSizes_;
	std::vector<float>& columnStarts = columnStarts_;
	detail::sizeTracks(columns_, columnCount, contents, size.x, columnGap, columnSizes);
	detail::trackStarts(columnSizes, columnGap, columnStarts);

	contents.clear();
	for(std::size_t i = 0; i < children.size(); ++i) {
		if(horizontal(*children[i]) == CrossAlign::Stretch)
			arrangeSize(*children[i], spanned(columnStarts, columnSizes, areas[i].column, areas[i].columnSpan),
			            std::nullopt);
		own[i].y = children[i]->measuredHeight(size.y);
		contents.push_back({areas[i].row, areas[i].rowSpan, own[i].y});
	}
	std::vector<float>& rowSizes = rowSizes_;
	std::vector<float>& rowStarts = rowStarts_;
	detail::sizeTracks(rows_, std::max(rowsUsed, rows_.size()), contents, size.y, rowGap, rowSizes);
	detail::trackStarts(rowSizes, rowGap, rowStarts);

	for(std::size_t i = 0; i < children.size(); ++i) {
		Panel& child = *children[i];
		const detail::GridArea& area = areas[i];
		const float cellWidth = spanned(columnStarts, columnSizes, area.column, area.columnSpan);
		const float cellHeight = spanned(rowStarts, rowSizes, area.row, area.rowSpan);
		const CrossAlign vertical = child.alignSelf().value_or(alignItems_);
		const bool stretchX = horizontal(child) == CrossAlign::Stretch, stretchY = vertical == CrossAlign::Stretch;
		arrangeSize(child, stretchX ? std::optional(cellWidth) : std::nullopt,
		            stretchY ? std::optional(cellHeight) : std::nullopt);
		child.clearAnchor(Edge::Right);
		child.clearAnchor(Edge::Bottom);
		child.setAnchor(Edge::Left, px(placedIn(horizontal(child), columnStarts[area.column], cellWidth, own[i].x)));
		child.setAnchor(Edge::Top, px(placedIn(vertical, rowStarts[area.row], cellHeight, own[i].y)));
	}
}

} // namespace affresco
