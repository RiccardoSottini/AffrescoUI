/// @file
/// The "draw" workloads of the recogniser (render's Sketch.hpp): a full drawing, 32 strokes of 256 points each,
/// recognised as marks, as the window does when a drawing ends. The strokes are the recogniser's corpus
/// (tests/unit/sketch_corpus), each resampled to 256 points along its length.

#include "Bench.hpp"

#include "../unit/sketch_corpus/Corpus.hpp"

#include <affresco/render/Sketch.hpp>

#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The points of a stroke in the workload.
constexpr std::size_t strokePoints = 256;

/// A stroke resampled to evenly spaced points along its length.
/// @param stroke The stroke, at least two points.
/// @param count How many points.
/// @return The resampled stroke.
Stroke resampled(const Stroke& stroke, std::size_t count) {
	std::vector<double> lengths{0.0};
	for(std::size_t i = 1; i < stroke.points.size(); ++i)
		lengths.push_back(lengths.back() + std::hypot(stroke.points[i].x - stroke.points[i - 1].x,
		                                              stroke.points[i].y - stroke.points[i - 1].y));
	Stroke result;
	std::size_t segment = 1;
	for(std::size_t i = 0; i < count; ++i) {
		const double at = lengths.back() * static_cast<double>(i) / static_cast<double>(count - 1);
		while(segment + 1 < lengths.size() && lengths[segment] < at) ++segment;
		const double span = lengths[segment] - lengths[segment - 1];
		const auto share = static_cast<float>(span > 0.0 ? (at - lengths[segment - 1]) / span : 0.0);
		const Vec2 from = stroke.points[segment - 1];
		const Vec2 to = stroke.points[segment];
		result.points.push_back({from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share});
	}
	return result;
}

/// The drawing: the corpus's first strokes of every family in turn, 32 of them, each of 256 points.
/// @return The strokes.
std::vector<Stroke> drawing() {
	const std::vector<sketch::corpus::Sample> samples = sketch::corpus::generate(20261220, 8);
	std::vector<Stroke> strokes;
	for(std::size_t round = 0; round < 8 && strokes.size() < maxSketchStrokes; ++round)
		for(std::size_t family = 0; family < 6 && strokes.size() < maxSketchStrokes; ++family)
			for(const Stroke& stroke : samples[family * 8 + round].strokes)
				if(stroke.points.size() >= 2 && strokes.size() < maxSketchStrokes)
					strokes.push_back(resampled(stroke, strokePoints));
	return strokes;
}

} // namespace

std::vector<Workload> sketchWorkloads(Context& /*context*/) {
	const auto strokes = std::make_shared<const std::vector<Stroke>>(drawing());
	if(strokes->size() != maxSketchStrokes) throw std::logic_error("draw: not a full drawing");
	Workload workload{.name = "draw/recognise", .unit = "us", .runs = 31};
	workload.step = [strokes] {
		if(recognise(*strokes).empty()) throw std::logic_error("draw: nothing recognised");
	};
	return single(std::move(workload));
}

} // namespace affresco::bench
