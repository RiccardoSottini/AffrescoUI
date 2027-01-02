/// @file
/// format::resolveBackdrop(), elevationShadow() and momentumOf().

#include "Styling.hpp"

#include "Expression.hpp"

#include <array>

namespace affresco::format {

namespace {

/// The springs, the default first.
constexpr std::array<NamedSpring, 4> springs{{{springNames[0], DragSpring::Smooth},
                                              {springNames[1], DragSpring::Gentle},
                                              {springNames[2], DragSpring::Snappy},
                                              {springNames[3], DragSpring::Bouncy}}};

static_assert(maxBackdropBlur == backdropLimits::maxBlur && maxBackdropSaturation == backdropLimits::maxSaturation,
              "a document may write what the renderer draws, and no more");

} // namespace

std::span<const NamedSpring> namedSprings() noexcept { return springs; }

std::optional<DragSpring> springNamed(std::string_view name) noexcept {
	for(const NamedSpring& named : springs)
		if(named.name == name) return named.spring;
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
	if(spring == drag.end()) return Momentum{};
	return Momentum{.spring = springNamed(spring->get_ref<const std::string&>()).value_or(DragSpring::Smooth)};
}

Shadow elevationShadow(float elevation) noexcept {
	const float lifted = ::affresco::detail::clampedOrDefault(elevation, 0.0f, maxElevation, 0.0f);
	if(lifted <= 0.0f) return {};
	return {.offset = {0.0f, lifted * 0.5f}, .blur = lifted * 1.5f, .color = colors::black.withAlpha(0.3f)};
}

} // namespace affresco::format
