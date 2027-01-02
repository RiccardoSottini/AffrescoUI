/// @file
/// host::Draw (Draw.hpp): a drawing's ink over the preview of a proposal that answers it, and the preview growing out
/// of where the person drew.

#include "Draw.hpp"

#include <array>
#include <string>
#include <utility>

namespace host {

namespace {

/// Whether a mark is a region: an area the person marked as "here", which a proposal can grow from.
/// @param mark A mark of a drawing's record.
/// @return true for a box, an ellipse or a place.
bool isRegion(const affresco::json& mark) {
	const auto shape = mark.find("shape");
	if(shape == mark.end() || !shape->is_string()) return false;
	const std::string& name = shape->get_ref<const std::string&>();
	return name == "box" || name == "ellipse" || name == "place";
}

/// A mark's bounds as a rectangle.
/// @param mark A mark of a drawing's record: `bounds` is `[x, y, width, height]`.
/// @return The rectangle; std::nullopt if the bounds aren't four numbers with no negative size.
std::optional<affresco::Rect> boundsOf(const affresco::json& mark) {
	const auto bounds = mark.find("bounds");
	if(bounds == mark.end() || !bounds->is_array() || bounds->size() != 4U) return std::nullopt;
	std::array<float, 4> numbers{};
	for(std::size_t at = 0; at < numbers.size(); ++at) {
		const affresco::json& number = (*bounds)[at];
		if(!number.is_number()) return std::nullopt;
		numbers[at] = number.get<float>();
	}
	if(numbers[2] < 0.0f || numbers[3] < 0.0f) return std::nullopt;
	return affresco::Rect{numbers[0], numbers[1], numbers[0] + numbers[2], numbers[1] + numbers[3]};
}

} // namespace

std::optional<affresco::Rect> firstRegion(const affresco::json& sketch) {
	if(!sketch.is_object()) return std::nullopt;
	const auto marks = sketch.find("marks");
	if(marks == sketch.end() || !marks->is_array()) return std::nullopt;
	for(const affresco::json& mark : *marks)
		if(mark.is_object() && isRegion(mark)) return boundsOf(mark);
	return std::nullopt;
}

Draw::Draw(affresco::Screen& screen, affresco::Window& window) : screen_(screen), window_(window) {
	reviews_ = screen_.versions().onReviewChanged.connect([this] { follow(); });
	follow();
}

Draw::~Draw() {
	screen_.versions().onReviewChanged.disconnect(reviews_);
	if(shown_) window_.hideInk();
}

void Draw::follow() {
	const std::optional<int> previewed = screen_.previewedProposal();
	if(previewed == previewed_) return; // the review changed otherwise: a proposal came, a grant moved
	previewed_ = previewed;
	const std::optional<affresco::json> sketch = previewed ? screen_.sketchFor(*previewed) : std::nullopt;
	const affresco::json* ink = nullptr;
	if(sketch)
		if(const auto at = sketch->find("ink"); at != sketch->end() && at->is_string()) ink = &*at;
	if(ink == nullptr) {
		if(std::exchange(shown_, false)) window_.hideInk();
		return;
	}
	window_.showInk(ink->get_ref<const std::string&>(), affresco::SketchOptions{}.color);
	shown_ = true;
	// The preview's change is still to be drawn: its morph, the next one, grows from where the person drew
	if(window_.morph().enabled())
		if(const std::optional<affresco::Rect> region = firstRegion(*sketch)) window_.morph().growFrom(region);
}

} // namespace host
