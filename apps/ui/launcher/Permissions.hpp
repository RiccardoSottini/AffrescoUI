#pragma once

/// @file
/// What the person lets an app use (SCREEN_FORMAT.md, "Apps: app.json"): nothing until they allow it, asked in a
/// window of its own the first time, remembered for that app only in `<data folder>/apps/<id>/grants.json`, and
/// applied to the app's screen from its manifest, so a revision of the screen never widens it.

#include <affresco/affresco.hpp>
#include <affresco/format/App.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// The person's decisions, by capability key (format::AppCapability::key()): allowed or not.
using Decisions = std::map<std::string, bool, std::less<>>;

/// The capabilities allowed, by key.
using Allowed = std::set<std::string, std::less<>>;

/// Where an app's decisions are kept.
/// @param dataDirectory The data folder.
/// @param id The app's id.
/// @param location The app's folder, or its bare screen file: an id is bound to the place that first used it
/// (Screen::appDataDirectory()), so another app that names itself the same is asked again.
/// @return `<data folder>/apps/<id>/grants.json`, or that of the place's own folder.
[[nodiscard]] std::filesystem::path grantsFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                               const std::filesystem::path& location);

/// Reads an app's decisions.
/// @param file Its grants file.
/// @return Them; none if the file isn't there, or is damaged (then reported, and the person is asked again).
[[nodiscard]] Decisions loadDecisions(const std::filesystem::path& file);

/// Keeps an app's decisions, making its folder.
/// @param file Its grants file.
/// @param decisions The decisions.
/// @throws std::runtime_error If the file can't be written.
void saveDecisions(const std::filesystem::path& file, const Decisions& decisions);

/// Asks the person, in a window of the application (the prompt screen), which of an app's capabilities it may
/// use, and says once what they answered: when they decide, or when they close the window (then nothing). The other
/// windows go on meanwhile. Destroying it closes its window, and it then says nothing.
class PermissionPrompt {
public:
	/// What the person answered: a decision for each capability asked, or none if they closed the window.
	using Answered = std::function<void(Decisions decisions)>;

	/// Opens the window.
	/// @param application The application; outlives this.
	/// @param app The app.
	/// @param asked The capabilities to ask about: those not decided yet.
	/// @param prompt The prompt screen (examples/shared/host/permissions.screen.json, or .lisp: hostScreenFile()).
	/// @param answered Called once, never from the window's own callbacks (from a task posted to the application, or
	/// from Application::onWindowClosed once the window closed): it may destroy this.
	/// @throws std::exception If the prompt screen can't be read, or its window opened.
	PermissionPrompt(affresco::Application& application, const affresco::format::AppManifest& app,
	                 const std::vector<affresco::format::AppCapability>& asked, const std::filesystem::path& prompt,
	                 Answered answered);
	/// Closes and destroys the window, saying nothing.
	~PermissionPrompt();

	PermissionPrompt(const PermissionPrompt&) = delete;            ///< It owns a window.
	PermissionPrompt& operator=(const PermissionPrompt&) = delete; ///< It owns a window.
	PermissionPrompt(PermissionPrompt&&) = delete;                 ///< Its window's calls hold it.
	PermissionPrompt& operator=(PermissionPrompt&&) = delete;      ///< Its window's calls hold it.

	/// Its window, to bring it to the front.
	[[nodiscard]] affresco::Window& window() const noexcept { return *window_; }

private:
	/// Says, from a posted task, what the person answered, once.
	void answer();
	/// Says what the person answered (answered_ may destroy this).
	void say();

	affresco::Application& application_;     ///< The application.
	std::optional<affresco::Screen> screen_; ///< The prompt screen.
	affresco::Window* window_ = nullptr;     ///< Its window.
	Decisions decided_;                      ///< What the person decided, until it is said.
	Answered answered_;                      ///< See the constructor.
	bool answering_ = false;                 ///< Whether answer() is posted or done: it is said once.
	affresco::Connection closedHook_ = 0;    ///< On the application's onWindowClosed.
	std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); ///< Lets a posted answer() know it is still there.
};

/// Lets the app's screen use the capabilities allowed: their origins on its network, their folders for the
/// person to choose (for reading only if declared so), their programs, its sound, the file dialogs, its other
/// windows and its channels. Never one its manifest doesn't declare. One that can't be given (a program not on the
/// PATH) is reported, and the app opens without it.
/// @param screen The app's screen.
/// @param app Its manifest.
/// @param allowed The keys allowed.
/// @param silent Whether to open no audio device (a screenshot).
void applyGrants(affresco::Screen& screen, const affresco::format::AppManifest& app, const Allowed& allowed,
                 bool silent);

} // namespace host
