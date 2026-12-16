/// @file
/// The desktop helpers on Linux and the other systems: no native menu bar (it needs D-Bus menus, which most
/// desktops don't show), and a light colour scheme with full motion (the system's settings need the D-Bus settings
/// portal). Apps draw a menu bar of their own (Window::setMenuBar() returns false).

#include "platform/Desktop.hpp"

namespace affresco::platform::desktop {

ColorScheme colorScheme() { return ColorScheme::Light; }

bool reducedMotion() { return false; }

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS and Windows keep it
std::unique_ptr<AppearanceWatch> watchColorScheme(std::function<void()> changed) {
	static_cast<void>(changed); // colorScheme() and reducedMotion() never change here
	return std::make_unique<AppearanceWatch>();
}

void keepOutOfSwitcher() {} // a hidden window has no taskbar entry

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS keeps it
void watchReopen(std::function<void()> /*reopened*/) {} // no Dock to click

void setApplicationIcon(const Bitmap* /*icon*/) {} // each window has its own (glfwSetWindowIcon), or none (Wayland)

std::vector<std::uint8_t> clipboardImagePng(std::size_t /*most*/) { return {}; } // none here

bool setClipboardImage(const Bitmap& /*image*/) { return false; }

// NOLINTNEXTLINE(performance-unnecessary-value-param): a sink every platform shares; macOS and Windows keep it
std::unique_ptr<MenuBar> createMenuBar(GLFWwindow* /*window*/, MenuChosen /*chosen*/) { return nullptr; }

} // namespace affresco::platform::desktop
