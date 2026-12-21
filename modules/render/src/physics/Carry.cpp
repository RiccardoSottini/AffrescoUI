/// @file
/// Carry: its calls. A seam for now: nothing is carried, so a drag of any part is the format's alone, as before.

#include "physics/Carry.hpp"

namespace affresco {

Carry::Carry(Window& window) : impl_(std::make_unique<Impl>(window)) {}

Carry::~Carry() = default;

// NOLINTBEGIN(readability-convert-member-functions-to-static): seams; they read the carry's state once it carries
void Carry::start(Panel& part, Vec2 pointer) {
	static_cast<void>(part);
	static_cast<void>(pointer);
}

void Carry::move(Vec2 pointer) { static_cast<void>(pointer); }

std::optional<CarryLanding> Carry::release(Vec2 pointer) {
	static_cast<void>(pointer);
	return std::nullopt;
}

void Carry::cancel() {}

bool Carry::carrying() const noexcept { return false; }

const Panel* Carry::part() const noexcept { return nullptr; }
// NOLINTEND(readability-convert-member-functions-to-static)

const CarryStatistics& Carry::statistics() const noexcept { return impl_->statistics; }

void Carry::resetStatistics() noexcept { impl_->statistics = {}; }

} // namespace affresco
