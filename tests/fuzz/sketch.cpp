/// @file
/// Fuzzes the recogniser of drawn marks (render's Sketch.hpp): a pointer, a peer or a recorded scenario can give it
/// any strokes, with points that aren't numbers, out of range, repeated, or more than the caps allow.
///
/// The input: one byte that chooses how points are read (bit 0: raw floats, else whole numbers of 16 bits scaled by
/// bits 1 to 3) and a byte for inkPath's budget; then strokes, each a count of 16 bits (up to 5,000 points: past the
/// cap) and its points, the input's points read again from its start when it runs out (repeated points, long
/// strokes). The marks must stay within the caps with each stroke in at most one, every mark's shape must tidy, and
/// the ink's path data must stay within its bytes and always parse.

#include "Fuzz.hpp"

#include <affresco/render/Sketch.hpp>
#include <affresco/render/VectorPath.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

/// Reads the input's points and strokes.
class Reader {
public:
	/// Reads from the input.
	/// @param data The input, past its two bytes of settings.
	/// @param size Its size.
	/// @param raw Whether points are raw floats.
	/// @param scale The scale of whole-number points.
	Reader(const std::uint8_t* data, std::size_t size, bool raw, float scale) noexcept
	    : data_(data), size_(size), raw_(raw), scale_(scale) {}

	/// Whether any input is left.
	/// @return Whether.
	[[nodiscard]] bool more() const noexcept { return at_ < size_; }

	/// A count of 16 bits.
	/// @return The count.
	std::size_t count() noexcept { return static_cast<std::size_t>(byte()) | static_cast<std::size_t>(byte()) << 8u; }

	/// A point.
	/// @return The point.
	affresco::Vec2 point() noexcept { return {coordinate(), coordinate()}; }

private:
	/// The next byte; the input again from its start past its end.
	/// @return The byte.
	std::uint8_t byte() noexcept {
		if(size_ == 0) return 0;
		const std::uint8_t value = data_[at_ % size_];
		++at_;
		return value;
	}

	/// A coordinate: a raw float, or a whole number scaled.
	/// @return It.
	float coordinate() noexcept {
		if(raw_) {
			std::uint32_t bits = 0;
			for(unsigned shift = 0; shift < 32; shift += 8) bits |= static_cast<std::uint32_t>(byte()) << shift;
			float value = 0.0f;
			std::memcpy(&value, &bits, sizeof value);
			return value;
		}
		const auto whole = static_cast<std::int16_t>(static_cast<std::uint16_t>(count()));
		return static_cast<float>(whole) * scale_;
	}

	const std::uint8_t* data_; ///< The input.
	std::size_t size_;         ///< Its size.
	std::size_t at_ = 0;       ///< How far it has been read (past its size: read again).
	bool raw_;                 ///< Whether points are raw floats.
	float scale_;              ///< The scale of whole-number points.
};

/// The most points a stroke's count asks for: past the cap, to test it.
constexpr std::size_t mostPoints = 5000;
/// The most strokes read: past the cap, to test it.
constexpr std::size_t mostStrokes = 40;

/// Whether a rectangle's sides are numbers.
/// @param rect The rectangle.
/// @return Whether.
bool finite(const affresco::Rect& rect) noexcept {
	return std::isfinite(rect.left) && std::isfinite(rect.top) && std::isfinite(rect.right) &&
	       std::isfinite(rect.bottom);
}

/// Reads strokes from the input.
/// @param reader The input.
/// @return At most mostStrokes strokes of at most mostPoints points.
std::vector<affresco::Stroke> readStrokes(Reader& reader) {
	std::vector<affresco::Stroke> strokes;
	while(reader.more() && strokes.size() < mostStrokes) {
		affresco::Stroke stroke;
		const std::size_t count = reader.count() % (mostPoints + 1u);
		stroke.points.reserve(count);
		for(std::size_t i = 0; i < count; ++i) stroke.points.push_back(reader.point());
		strokes.push_back(std::move(stroke));
	}
	return strokes;
}

/// Checks one mark: its bounds and ends are numbers, and a read mark tidies to a shape of numbers.
/// @param mark The mark.
void checkMark(const affresco::Mark& mark) {
	if(mark.strokes.empty()) affresco::fuzz::broken("a mark is made of strokes");
	if(!finite(mark.bounds) || !std::isfinite(mark.from.x) || !std::isfinite(mark.from.y) ||
	   !std::isfinite(mark.to.x) || !std::isfinite(mark.to.y))
		affresco::fuzz::broken("a mark's bounds and ends are numbers");
	const affresco::VectorPath shape = affresco::tidy(mark);
	if(mark.shape != affresco::MarkShape::Ink && shape.empty()) affresco::fuzz::broken("a read mark tidies");
	const std::optional<affresco::Rect> bounds = shape.bounds();
	if(bounds && !finite(*bounds)) affresco::fuzz::broken("a tidy shape's points are numbers");
}

/// Checks the marks of some strokes: within the caps, each stroke in at most one, each mark sound.
/// @param marks The marks.
/// @param strokes How many strokes they were read from.
void checkMarks(const std::vector<affresco::Mark>& marks, std::size_t strokes) {
	if(marks.size() > affresco::maxSketchMarks) affresco::fuzz::broken("at most maxSketchMarks marks");
	std::vector<int> used(strokes, 0);
	for(const affresco::Mark& mark : marks) {
		for(const std::size_t stroke : mark.strokes) {
			if(stroke >= std::min(strokes, affresco::maxSketchStrokes))
				affresco::fuzz::broken("a mark's strokes are among the first maxSketchStrokes");
			if(used[stroke]++ > 0) affresco::fuzz::broken("a stroke is in at most one mark");
		}
		checkMark(mark);
	}
}

/// Checks the ink of some strokes: within its bytes, and always parsed.
/// @param strokes The strokes.
/// @param bytes Its bytes.
void checkInk(const std::vector<affresco::Stroke>& strokes, std::size_t bytes) {
	const std::string ink = affresco::inkPath(strokes, bytes);
	if(ink.size() > bytes) affresco::fuzz::broken("ink within its bytes");
	try {
		(void)affresco::VectorPath::parse(ink);
	} catch(const std::invalid_argument&) {
		affresco::fuzz::broken("ink always parses");
	}
}

} // namespace

/// Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point: reads strokes, recognises them, tidies each mark and writes the ink as path data.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size < 3) return 0;
	const bool raw = (data[0] & 1u) != 0;
	const float scale = std::pow(4.0f, static_cast<float>((data[0] >> 1u) & 7u) - 2.0f);
	const std::size_t budget = static_cast<std::size_t>(data[1]) * 32u;
	Reader reader(data + 2, size - 2, raw, scale);
	const std::vector<affresco::Stroke> strokes = readStrokes(reader);
	const std::vector<affresco::Mark> marks = affresco::recognise(strokes);
	checkMarks(marks, strokes.size());
	if(marks != affresco::recognise(strokes)) affresco::fuzz::broken("the same strokes give the same marks");
	checkInk(strokes, budget);
	checkInk(strokes, affresco::maxInkBytes);
	return 0;
}
