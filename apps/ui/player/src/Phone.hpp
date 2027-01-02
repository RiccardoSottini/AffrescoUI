#pragma once

/// @file
/// What the player needs of a phone's system besides AffrescoUI's windows: where its files are, the camera that reads a
/// code, a place for one secret, and the bar over an open app. IosPhone.mm and AndroidPhone.cpp have the real ones.

#include <affresco/core/Executor.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace player {

/// The bar the system draws over an open app, outside the app's own surface: the way back, and what the player says.
struct Bar {
	std::string back{};   ///< The way back's label ("Apps").
	std::string title{};  ///< What is open, or a sentence about it.
	std::string action{}; ///< The label of the button at the other end; empty for none.
	/// Whether the way back is all it is for: a system with a way back of its own (Android) then draws no bar.
	bool onlyBack = false;
};

/// What became of reading a code with the camera.
enum class Scan : std::uint8_t {
	Read,      ///< A code was read.
	Cancelled, ///< The person closed the camera.
	Refused,   ///< The person doesn't let the player use the camera.
	Missing    ///< There is no camera to use.
};

/// The words over the camera, in the person's language.
struct ScanWords {
	std::string hint;   ///< What to point it at.
	std::string cancel; ///< Closes it.
};

/// A phone's system. Main thread only: what the system tells on another arrives through the application's executor.
class Phone {
public:
	Phone() = default;
	virtual ~Phone() = default;
	Phone(const Phone&) = delete;            ///< It holds the system's objects.
	Phone& operator=(const Phone&) = delete; ///< It holds the system's objects.

	/// The files the program came with: a folder with `player`, `shared` and one folder per app.
	/// @return It.
	[[nodiscard]] virtual std::filesystem::path assets() const = 0;
	/// The folder where the apps keep what is the person's, private to the program.
	/// @return It.
	[[nodiscard]] virtual std::filesystem::path data() const = 0;

	/// Whether scan() can read a code.
	/// @return It.
	[[nodiscard]] virtual bool canScan() const = 0;
	/// Opens the camera until it reads a code, or the person closes it. The system asks the person first, the first
	/// time: call it only on their own press.
	/// @param words What it says.
	/// @param accepts Whether a text read is the code looked for; the camera goes on past any other.
	/// @param ended Told once, and the text for Scan::Read: a secret, never logged.
	virtual void scan(ScanWords words, std::function<bool(const std::string& text)> accepts,
	                  std::function<void(Scan what, std::string text)> ended) = 0;

	/// The secret kept (keepSecret()).
	/// @return It, or empty for none.
	[[nodiscard]] virtual std::string readSecret() const = 0;
	/// Keeps a secret where only this program on this device reads it, in place of the one before.
	/// @param text It, not empty.
	/// @return Whether it is kept.
	virtual bool keepSecret(const std::string& text) = 0;
	/// Deletes the secret kept.
	virtual void forgetSecret() = 0;

	/// Shows that an app is open: draws its bar, and gives its window what is left of the screen. Not every app keeps
	/// clear of the edges a phone covers, so an app's window never has those of the system's bars at the top.
	/// @param bar What it says; std::nullopt for the first screen, which has the whole screen.
	virtual void showBar(const std::optional<Bar>& bar) = 0;
	/// Leaves the player as the system does when there is nothing to go back to (Android); the default does nothing.
	virtual void leave() {}

	std::function<void()> onBack{};   ///< The person pressed the bar's way back.
	std::function<void()> onAction{}; ///< The person pressed the bar's other button.
};

/// The phone the program runs on.
/// @param executor Delivers what the system tells on the main thread; outlives it.
/// @return It.
/// @throws std::exception If its files can't be reached.
[[nodiscard]] std::unique_ptr<Phone> createPhone(affresco::Executor& executor);

} // namespace player
