#pragma once

/// @file
/// platform::createSdlPlatform(): the windowing system of iOS and Android (modules/ui/render/README.md, "Platforms").

#include "platform/Platform.hpp"

#include "affresco/render/Touch.hpp"

#include <SDL3/SDL_platform_defines.h>
#include <SDL3/SDL_video.h>

#include <functional>
#include <memory>
#include <optional>

namespace affresco::platform {

/// How the SDL platform starts. The defaults are a program's; its tests change them.
struct SdlOptions {
	bool hiddenWindows = false; ///< Windows never come on screen.
	bool contexts = true; ///< Windows have an OpenGL context. SDL's dummy video driver has none to give: with false,
	                      ///< makeCurrent() and present() do nothing.
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
	bool phone = true; ///< A phone or a tablet: one window that fills the display, fingers, an on-screen keyboard.
#else
	bool phone = false; ///< A phone or a tablet: one window that fills the display, fingers, an on-screen keyboard.
#endif
	/// What the device covers of a window, in SDL's window coordinates; empty to ask the system.
	std::function<std::optional<SafeArea>(SDL_Window*)> covered;
};

/// Starts SDL's video.
/// @param options How.
/// @return The platform.
/// @throws std::runtime_error If SDL can't start.
[[nodiscard]] std::unique_ptr<Platform> createSdlPlatform(SdlOptions options = {});

} // namespace affresco::platform
