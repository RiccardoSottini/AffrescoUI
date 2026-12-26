#pragma once

/// @file
/// Sketches: the engine's record of a drawing the person made with a `"pick": "sketch"` step (SCREEN_FORMAT.md,
/// "Pointing at a node"): its marks as places and parts of the tree, and its ink, which only the engine's table keeps;
/// what a place reads as for the person while they draw (placeCaption()); and the landed check, whether a proposal
/// changed what a drawing marked (landed()).

#include "affresco/core/Json.hpp"
#include "affresco/render/Sketch.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace affresco {
class Panel;
struct PlacePreview;
} // namespace affresco

namespace affresco::format {

struct Engine;

/// The largest a drawing's record is, as JSON, its ink and its id included.
inline constexpr std::size_t maxSketchRecordBytes = std::size_t{8} << 10;

/// What a drawing's record reads of the tree: the readers describeSketch() gives sketchRecord(), so that the record's
/// rules are tested without a window.
struct SketchReader {
	std::function<json(Rect)> places{}; ///< A region's places, ranked (placesFor()); an empty list for none.
	std::function<json(Rect)> parts{};  ///< The parts a region covers at least half of (partsUnder()).
	std::function<json(Vec2)> partAt{}; ///< The record of the part at a point (describePick()), or null for none.
	/// The node a keyboard Place mark's container is ("#sidebar", Mark::container): of the mark's places, the one in
	/// it comes first. Empty for none, or for any other mark.
	std::function<std::string(const Mark&)> containerOf{};
	json revision = json::object(); ///< `{"revision"}`, and `"proposal"` while one is previewed.
};

/// The record of a drawing, without its id, from what a reader says of the tree. Its keys are "kind" ("sketch"),
/// "revision", "proposal" (while one is previewed), "window", "marks", "words" (false) and "ink". Each mark has its
/// shape and bounds; a box, an ellipse, a line and a keyboard place their `places` and `parts`; an arrow and a line
/// their ends `from` and `to` (a mark inside whose region it ends, `{"mark": i}`; a part's record; or a point,
/// `{"point": [x, y]}`), an arrow its head's `places`; a cross the `parts` it strikes; ink the node it is `near`.
/// Parts and containers are pick records without "id", "revision" and "proposal". Fitted to maxSketchRecordBytes:
/// alternatives go first, then the parts' bindings and handlers, then the last marks. Pure: the same drawing and
/// readers always give the same record.
/// @param drawn The drawing.
/// @param reader What it reads of the tree.
/// @return The record, or null if even its ink alone is too large.
[[nodiscard]] json sketchRecord(const Sketch& drawn, const SketchReader& reader);

/// The record of a drawing, without its id (sketchRecord(), reading the built tree with placesFor() and
/// partsUnder()). It never evaluates a binding, reads the state or copies what a panel shows. Call it while the
/// drawing's callback runs: a Place mark's container is valid only then.
/// @param engine The runtime, its window laid out.
/// @param drawn The drawing (Window::sketch()).
/// @return The record (at most maxSketchRecordBytes as JSON), or null for none.
[[nodiscard]] json describeSketch(Engine& engine, const Sketch& drawn);

/// A drawing's record as the state and a request get it: without its ink, which stays in the engine's table.
/// @param record A record describeSketch() made.
/// @return It without "ink".
[[nodiscard]] json withoutInk(json record);

/// Whether a record is a drawing's (`"kind": "sketch"`).
/// @param record A pick record.
/// @return Whether it is.
[[nodiscard]] bool isSketch(const json& record);

/// The panel a node is built as, in the engine's window.
/// @param engine The runtime.
/// @param node "#id"; anything else names none.
/// @return The panel, or nullptr.
[[nodiscard]] Panel* panelOfNode(const Engine& engine, std::string_view node);

/// The point a cross, a tick or ink marks when it covers no part: a tick's corner, else its bounds' middle.
/// @param mark The mark.
/// @return The point, in window units.
[[nodiscard]] Vec2 struckPoint(const Mark& mark);

/// The record of the part at a point, as a pick names it (describePick() of pickCandidate()).
/// @param engine The runtime.
/// @param point The point, in window units.
/// @return The record, or null for none (or without a window).
[[nodiscard]] json partAt(Engine& engine, Vec2 point);

/// What a mark's shape is called in a record.
/// @param shape The shape.
/// @return "box", "ellipse", "arrow", "cross", "line", "tick", "ink" or "place".
[[nodiscard]] std::string_view shapeName(MarkShape shape);

/// What a place reads as for the person while they draw: the container's name (its id in words, else its type),
/// then where in it ("In Sidebar · after Archive (5 of 5)", "In Page · bottom right"). Never what a panel shows.
/// @param place A place (placesFor()).
/// @return The caption; empty for a place without a container.
[[nodiscard]] std::string placeCaption(const json& place);

/// What a mark under way shows where it lands: its first place's container outlined, the line between the parts it
/// lands between, and the place's caption, after the part an arrow starts from ("From Archive · In Sidebar · ...")
/// or the parts a region covers ("Around Archive · ..."). A cross or a tick outlines the part it strikes and says
/// what of it ("Not this: Archive", "Keep this: Archive"); ink lands nowhere.
/// @param engine The runtime, its window laid out.
/// @param mark The mark.
/// @return The preview, or std::nullopt for none.
[[nodiscard]] std::optional<PlacePreview> previewOf(Engine& engine, const Mark& mark);

/// The container a place lands in for a panel the person reached with the keys: it or its nearest ancestor that a
/// node built and that holds parts a node built.
/// @param engine The runtime.
/// @param panel The panel, or nullptr.
/// @return The container, or nullptr for none.
[[nodiscard]] Panel* placeContainer(Engine& engine, Panel* panel);

/// What the landed check reads of the built tree, about nodes with ids ("#archive").
struct BuiltTree {
	/// Whether a node is inside another (one of its ancestors); empty for never.
	std::function<bool(std::string_view node, std::string_view container)> inside{};
	/// The node that holds a node: its nearest ancestor with an id, what a proposal that removes or moves it
	/// touches (ProposalInfo::touches); empty, or "", for none.
	std::function<std::string(std::string_view node)> holder{};
};

/// Whether a proposal landed where the person drew (the landed check): its touches (ProposalInfo::touches) against
/// what the marks named, by node ("#sidebar") or by a program's definition (its source's address). A touch is inside
/// when it is a place's container or a node the container holds directly, or a part, a node inside one, or the node that holds one
/// (removing or moving a part touches its holder). Touches of the state are the app's data, never a place, and count
/// for neither. Information only: it grants and decides nothing.
/// @param record A drawing's record.
/// @param touches What the proposal changes.
/// @param tree What it reads of the built tree.
/// @return `{"inside": whether a touch is something the drawing named, "outside": how many touches are not}`.
[[nodiscard]] json landed(const json& record, std::span<const std::string> touches, const BuiltTree& tree);

/// The built tree of an engine's window, for the landed check: panels found by their ids.
/// @param engine The runtime; outlives the readers.
/// @return The readers; they answer nothing without a window.
[[nodiscard]] BuiltTree builtTree(Engine& engine);

} // namespace affresco::format
