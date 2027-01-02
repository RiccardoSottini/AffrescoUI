/// @file
/// platform::sdl::system on a desktop, where the SDL platform is only tested: SDL tells enough.

#include "platform/sdl/SdlSystem.hpp"

namespace affresco::platform::sdl::system {

std::unique_ptr<Watch> watch(WatchEvents events) {
	static_cast<void>(events);
	return nullptr;
}

bool reducedMotion() { return false; }

bool reducedTransparency() { return false; }

std::optional<SafeArea> covered(SDL_Window* window) {
	static_cast<void>(window);
	return std::nullopt;
}

void leave(SDL_Window* window) { static_cast<void>(window); }

bool forgetText() { return false; }

bool wait(std::optional<double> timeoutSeconds) {
	static_cast<void>(timeoutSeconds);
	return false;
}

void wake() {}

} // namespace affresco::platform::sdl::system
