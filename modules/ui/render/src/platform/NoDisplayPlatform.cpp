/// @file
/// The platform of an Application that draws nothing (ApplicationOptions::drawn): its windows have no native window and
/// no graphics context, for a program that shows them another way (modules/ui/html).

#include "Platform.hpp"
#ifndef AFFRESCOUI_SDL
#include "Desktop.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace affresco::platform {

namespace {

/// A platform with no display: no window is opened, and nothing comes but wake().
class NoDisplayPlatform final : public Platform {
public:
	/// Opens none: the Window made from it is headless.
	/// @param title Unused.
	/// @param width Unused.
	/// @param height Unused.
	/// @return nullptr.
	[[nodiscard]] std::unique_ptr<NativeWindow> createWindow(const std::string& title, int width, int height) override {
		static_cast<void>(title);
		static_cast<void>(width);
		static_cast<void>(height);
		return nullptr;
	}

	void waitEvents(std::optional<double> timeoutSeconds) override {
		std::unique_lock lock(mutex_);
		const auto woken = [this] { return woken_; };
		// A wait without an end is one of the longest timer there is, looked at again by the event loop
		constexpr double longest = 3600.0;
		const double seconds = timeoutSeconds ? std::min(std::max(*timeoutSeconds, 0.0), longest) : longest;
		if(seconds > 0.0) changed_.wait_for(lock, std::chrono::duration<double>(seconds), woken);
		woken_ = false;
	}

	void wake() override {
		{
			const std::scoped_lock lock(mutex_);
			woken_ = true;
		}
		changed_.notify_one();
	}

#ifdef AFFRESCOUI_SDL
	[[nodiscard]] ColorScheme colorScheme() const override { return ColorScheme::Light; }
	[[nodiscard]] bool reducedMotion() const override { return false; }
#else
	[[nodiscard]] ColorScheme colorScheme() const override { return desktop::colorScheme(); }
	[[nodiscard]] bool reducedMotion() const override { return desktop::reducedMotion(); }
	[[nodiscard]] bool reducedTransparency() const override { return desktop::reducedTransparency(); }
#endif

private:
	std::mutex mutex_;                ///< Guards woken_.
	std::condition_variable changed_; ///< Announces woken_.
	bool woken_ = false;              ///< wake() was called since the last wait.
};

} // namespace

std::unique_ptr<Platform> createNoDisplayPlatform() { return std::make_unique<NoDisplayPlatform>(); }

} // namespace affresco::platform
