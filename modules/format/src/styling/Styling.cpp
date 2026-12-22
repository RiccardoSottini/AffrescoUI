/// @file
/// format::resolveBackdrop(), elevationShadow(), momentumOf() and contrastRatio(), and the checks the document's
/// reader and the checker share (backdropProblem(), momentumProblem()).

#include "Styling.hpp"

#include "Expression.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace affresco::format {

namespace {

/// The springs, the default first.
constexpr std::array<NamedSpring, 4> springs{{{"smooth", DragSpring::Smooth},
                                              {"gentle", DragSpring::Gentle},
                                              {"snappy", DragSpring::Snappy},
                                              {"bouncy", DragSpring::Bouncy}}};

/// The springs' names, for a message: "smooth", "gentle", "snappy" or "bouncy".
/// @return The text.
std::string springList() {
	std::string text;
	for(std::size_t i = 0; i < springs.size(); ++i)
		text.append(i == 0                   ? ""
		            : i + 1 < springs.size() ? ", "
		                                     : " or ")
		    .append("\"")
		    .append(springs[i].name)
		    .append("\"");
	return text;
}

/// The problem of one number of a backdrop.
/// @param value Its value.
/// @param high Its greatest value; its least is 0.
/// @param ranges Whether a number out of that range is a problem.
/// @return What is wrong, or "".
std::string numberProblem(const json& value, float high, bool ranges) {
	if(isDynamic(value)) return {};
	const bool number = value.is_number() && std::isfinite(value.get<double>());
	if(!number || (ranges && (value.get<double>() < 0.0 || value.get<double>() > static_cast<double>(high))))
		return std::format("expected a number, 0 to {}", high);
	return {};
}

/// The relative luminance of an opaque colour (WCAG 2).
/// @param color The colour; its alpha is ignored.
/// @return 0 (black) to 1 (white).
float luminance(Color color) {
	const auto linear = [](float channel) {
		const float c = std::clamp(channel, 0.0f, 1.0f);
		return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
	};
	return 0.2126f * linear(color.r) + 0.7152f * linear(color.g) + 0.0722f * linear(color.b);
}

/// A colour laid over an opaque one by its alpha.
/// @param top The colour on top.
/// @param bottom The opaque colour under it.
/// @return The opaque result.
Color over(Color top, Color bottom) {
	const float a = std::clamp(top.a, 0.0f, 1.0f);
	return {top.r * a + bottom.r * (1.0f - a), top.g * a + bottom.g * (1.0f - a), top.b * a + bottom.b * (1.0f - a),
	        1.0f};
}

} // namespace

std::span<const NamedSpring> namedSprings() noexcept { return springs; }

std::optional<DragSpring> springNamed(std::string_view name) noexcept {
	for(const NamedSpring& named : springs)
		if(named.name == name) return named.spring;
	return std::nullopt;
}

std::optional<std::pair<std::string, std::string>> backdropProblem(const json& value, bool ranges) {
	using Problem = std::pair<std::string, std::string>;
	if(value.is_null() || isDynamic(value)) return std::nullopt;
	if(!value.is_object()) return Problem{"", R"(expected {"blur": 0 to 48, "saturation": 0 to 2} or null)"};
	for(const auto& [key, number] : value.items()) {
		std::string problem;
		if(key == "blur") problem = numberProblem(number, backdropLimits::maxBlur, ranges);
		else if(key == "saturation") problem = numberProblem(number, backdropLimits::maxSaturation, ranges);
		else problem = R"(unknown key: a backdrop has "blur" and "saturation")";
		if(!problem.empty()) return Problem{"." + key, std::move(problem)};
	}
	return std::nullopt;
}

std::optional<std::pair<std::string, std::string>> momentumProblem(const json& drag) {
	using Problem = std::pair<std::string, std::string>;
	if(!drag.is_object()) return std::nullopt;
	const auto momentum = drag.find("momentum");
	if(momentum != drag.end() && !momentum->is_boolean()) return Problem{".momentum", "expected true or false"};
	const auto spring = drag.find("spring");
	if(spring == drag.end()) return std::nullopt;
	if(!spring->is_string() || !springNamed(spring->get_ref<const std::string&>()))
		return Problem{".spring", "expected " + springList()};
	if(momentum == drag.end() || !momentum->get<bool>())
		return Problem{".spring", R"(a spring needs "momentum": true)"};
	return std::nullopt;
}

std::optional<Backdrop> resolveBackdrop(const json& value, const std::string& at) {
	if(const auto problem = backdropProblem(value, false)) expect::fail(at + problem->first, problem->second);
	if(!value.is_object()) return std::nullopt; // null
	const auto number = [&value](const char* key, float fallback) {
		const auto found = value.find(key);
		return found != value.end() && found->is_number() ? found->get<float>() : fallback;
	};
	const Backdrop backdrop =
	    Backdrop{.blur = number("blur", 0.0f), .saturation = number("saturation", 1.0f)}.clamped();
	if(backdrop.isIdentity()) return std::nullopt;
	return backdrop;
}

std::optional<Momentum> momentumOf(const json& drag, const std::string& at) {
	if(const auto problem = momentumProblem(drag)) expect::fail(at + problem->first, problem->second);
	if(!drag.is_object() || !drag.value("momentum", false)) return std::nullopt;
	const auto spring = drag.find("spring");
	return Momentum{.spring = spring == drag.end() ? DragSpring::Smooth
	                                               : *springNamed(spring->get_ref<const std::string&>())};
}

Shadow elevationShadow(float elevation) noexcept {
	const float lifted = ::affresco::detail::clampedOrDefault(elevation, 0.0f, maxElevation, 0.0f);
	if(lifted <= 0.0f) return {};
	return {.offset = {0.0f, lifted * 0.5f}, .blur = lifted * 1.5f, .color = colors::black.withAlpha(0.3f)};
}

float contrastRatio(Color text, Color fill, Color backdrop) {
	const Color ground = over(fill, over(backdrop, colors::black));
	const float lighter = luminance(over(text, ground));
	const float darker = luminance(ground);
	return (std::max(lighter, darker) + 0.05f) / (std::min(lighter, darker) + 0.05f);
}

} // namespace affresco::format
