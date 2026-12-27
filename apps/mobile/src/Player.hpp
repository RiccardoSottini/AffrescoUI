#pragma once

/// @file
/// The player: the first screen, an app of the device, or an app joined, one at a time, each in the phone's one window.

#include "AppData.hpp"
#include "Joining.hpp"
#include "Phone.hpp"

#include <affresco/affresco.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace player {

/// Shows the player until the system ends it. An app opened gets a window, its own storage (AppData) and nothing else:
/// no file dialog, no other window, no channel, no assistant and no microphone. Main thread only.
class Player {
public:
	/// Shows nothing yet.
	/// @param application The application; outlives this.
	/// @param phone The phone's system; outlives this.
	Player(affresco::Application& application, Phone& phone);
	~Player();
	Player(const Player&) = delete;            ///< The application's slots refer to it.
	Player& operator=(const Player&) = delete; ///< The application's slots refer to it.

	/// Shows the first screen and what the person opens from it, until its window closes.
	/// @throws std::exception If the first screen can't be shown.
	void run();

private:
	/// What the window shows.
	enum class Showing : std::uint8_t {
		Shelf, ///< The first screen.
		App,   ///< An app of the device.
		Joined ///< An app that runs on the person's computer.
	};

	/// Shows something else in the window, once the loop has turned.
	/// @param what It.
	void go(Showing what);
	/// Opens what is to be shown.
	/// @throws std::exception If it can't be opened.
	void open();
	/// Closes what is shown, its screen before its window.
	void close();
	/// Opens the first screen.
	void openShelf();
	/// Opens the window of a screen, in the person's language and with no tool that changes the app.
	/// @param screen The screen.
	void openWindow(affresco::Screen& screen);
	/// Reads an app's files, ready to be shown (an app of the first screen's).
	/// @param app Its name.
	/// @throws std::exception If it can't be opened.
	void prepare(const std::string& app);
	/// Reads a code with the camera, and joins with it.
	void scan();
	/// Joins with a link the system opened the player with.
	/// @param link It: a secret.
	void opened(const std::string& link);
	/// The screen that is shown.
	/// @return It, or nullptr for none.
	[[nodiscard]] const affresco::Screen* shown();
	/// Goes back: from what is open inside the screen, else from the app to the first screen, else out of the player.
	void back();
	/// Shows what the bar says of the app that is open.
	void showBar();
	/// Presses the bar's button: goes on at the computer, or shows the whole app again.
	void pressAction();
	/// Says something in the bar for a while.
	/// @param text The sentence, for the person.
	void tell(const std::string& text);
	/// Hears that joining came to another stage, or that a part is shown alone.
	void joiningChanged();
	/// Pushes the view to the first screen, if it shows.
	/// @param joinPage Whether to turn to its page about joining.
	void pushView(bool joinPage);
	/// What the first screen shows of the device.
	/// @return It.
	[[nodiscard]] affresco::json view() const;
	/// Runs a task on the loop's next turn, or later.
	/// @param milliseconds How much later.
	/// @param task The task.
	void after(double milliseconds, std::function<void()> task);
	/// How joining connects and waits here.
	/// @return It.
	[[nodiscard]] host::MirrorPage network();

	affresco::Application& application_;    ///< See the constructor.
	Phone& phone_;                          ///< See the constructor.
	std::string locale_;                    ///< The person's language.
	AppData data_;                          ///< What the apps keep.
	Joining joining_;                       ///< The app of another computer.
	std::shared_ptr<void> probe_;           ///< The question under way (net::probeDeviceHome()).
	std::vector<std::string> apps_;         ///< The first screen's apps.
	std::optional<Showing> next_;           ///< What to show next.
	Showing showing_ = Showing::Shelf;      ///< What is shown.
	std::optional<affresco::Screen> shelf_; ///< The first screen, while shown.
	std::optional<affresco::Screen> app_;   ///< An app of the device, prepared or shown.
	affresco::Screen* joined_ = nullptr;    ///< The app joined (its mirror has it).
	affresco::Window* window_ = nullptr;    ///< The window, while open.
	std::string appName_;                   ///< The app's name, for the bar.
	std::string link_;                      ///< A link to join with once the first screen shows; a secret.
	std::string notOpened_;                 ///< Why the app couldn't be shown, for the first screen.
	std::string notice_;                    ///< The sentence in the bar, or empty.
	std::uint64_t noticeTimer_ = 0;         ///< The timer that ends it.
	bool joinPage_ = false;                 ///< Whether the first screen opens at joining.
	std::shared_ptr<bool> alive_;           ///< Lets a task that waits know this is still there.
};

} // namespace player
