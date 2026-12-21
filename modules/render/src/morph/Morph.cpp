/// @file
/// Morph: its calls, which hand the work to the controller (MorphState.hpp), and the scrub.

#include "morph/MorphState.hpp"

#include "affresco/render/Window.hpp"

#include <algorithm>
#include <optional>

namespace affresco {

namespace {

/// The longest morph, in milliseconds.
constexpr int longestMorphMs = 2000;

} // namespace

Morph::Morph(Window& window) : impl_(std::make_unique<Impl>(window)) {}

Morph::~Morph() = default;

void Morph::setEnabled(bool enabled) {
	impl_->enabled = enabled;
	if(enabled) return;
	impl_->pending = false;
	impl_->wantsPicture = false;
	impl_->previous.clear();
	impl_->finish();
}

bool Morph::enabled() const noexcept { return impl_->enabled; }

void Morph::setTiming(MorphTiming timing) {
	timing.ms = std::clamp(timing.ms, 0, longestMorphMs);
	impl_->timing = timing;
}

MorphTiming Morph::timing() const noexcept { return impl_->timing; }

void Morph::capture(MorphCause cause) { impl_->capture(cause); }

void Morph::growFrom(std::optional<Rect> area) { impl_->growArea = area; }

void Morph::afterLayout() { impl_->afterLayout(); }

bool Morph::running() const noexcept { return impl_->active; }

void Morph::settle() { impl_->finish(); }

void Morph::hold() {
	Impl& impl = *impl_;
	if(impl.held) return;
	if(impl.active && impl.longestMs > 0.0) impl.heldProgress = std::clamp(impl.elapsed() / impl.longestMs, 0.0, 1.0);
	impl.held = true;
	impl.disarm();
}

void Morph::setProgress(double progress) {
	Impl& impl = *impl_;
	if(!impl.held) return;
	impl.heldProgress = std::clamp(progress, 0.0, 1.0);
	if(impl.active) impl.apply(impl.heldProgress * impl.longestMs);
}

void Morph::release() {
	Impl& impl = *impl_;
	if(!impl.held) return;
	impl.held = false;
	if(!impl.active) return;
	impl.startSeconds = impl.window.clock().seconds() - impl.heldProgress * impl.longestMs / 1000.0;
	if(impl.heldProgress >= 1.0) return impl.finish();
	impl.arm();
}

const MorphStatistics& Morph::statistics() const noexcept { return impl_->statistics; }

void Morph::resetStatistics() noexcept { impl_->statistics = {}; }

const std::vector<Ghost>& Morph::ghosts() const noexcept { return impl_->ghosts; }

bool Morph::wantsBeforePicture() const noexcept { return impl_->wantsPicture; }

void Morph::beforePictureTaken() { impl_->wantsPicture = false; }

} // namespace affresco
