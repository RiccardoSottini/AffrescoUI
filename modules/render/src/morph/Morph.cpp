/// @file
/// Morph: the controller's state and its calls. Until the controller is written, every call records its
/// settings and does nothing else, so nothing drawn changes.

#include "affresco/render/Morph.hpp"

#include <algorithm>

namespace affresco {

/// The controller's state.
struct Morph::Impl {
	/// Starts off, for a window.
	/// @param owner The window.
	explicit Impl(Window& owner) noexcept : window(owner) {}

	Window& window;               ///< The window that owns the controller.
	bool enabled = false;         ///< See Morph::enabled().
	MorphTiming timing{};         ///< See Morph::timing().
	MorphStatistics statistics{}; ///< See Morph::statistics().
	std::vector<Ghost> ghosts{};  ///< See Morph::ghosts().
};

namespace {

/// The longest morph, in milliseconds.
constexpr int longestMs = 2000;

} // namespace

Morph::Morph(Window& window) : impl_(std::make_unique<Impl>(window)) {}

Morph::~Morph() = default;

void Morph::setEnabled(bool enabled) { impl_->enabled = enabled; }

bool Morph::enabled() const noexcept { return impl_->enabled; }

void Morph::setTiming(MorphTiming timing) {
	timing.ms = std::clamp(timing.ms, 0, longestMs);
	impl_->timing = timing;
}

MorphTiming Morph::timing() const noexcept { return impl_->timing; }

void Morph::capture(MorphCause /*cause*/) {}

void Morph::afterLayout() {}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): it reads the controller once Morph is written
bool Morph::running() const noexcept { return false; }

void Morph::settle() {}

void Morph::hold() {}

void Morph::setProgress(double /*progress*/) {}

void Morph::release() {}

const MorphStatistics& Morph::statistics() const noexcept { return impl_->statistics; }

void Morph::resetStatistics() noexcept { impl_->statistics = {}; }

const std::vector<Ghost>& Morph::ghosts() const noexcept { return impl_->ghosts; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): it reads the controller once Morph is written
bool Morph::wantsBeforePicture() const noexcept { return false; }

void Morph::beforePictureTaken() {}

} // namespace affresco
