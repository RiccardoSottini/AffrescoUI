/// @file
/// Osteria's two clients against a server that is really there: a guest's and the kitchen's window, side by side in one
/// hidden application, pressed as people press them. osteria.py serves the example and runs this.
///
///     affrescoui_osteria_clients <address> <table's code> <kitchen's token> [folder for pictures]
///
/// It checks that an order appears on the kitchen's board by itself, that a dish made ready says so at the table, that
/// a refusal shows the rule's own sentence, and that an order given while the server is gone goes when it is back: then
/// it says "stop" and "start" on its output, and osteria.py stops the server and starts it again.

#include <affresco/affresco.hpp>
#include <affresco/net/Client.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

using affresco::Panel;

constexpr std::chrono::seconds patience{40};   ///< Only something that will never come takes this long.
constexpr std::chrono::milliseconds slice{60}; ///< How often what is awaited is looked at.

/// Runs the event loop for some real time. @param app The application. @param time How long.
void runFor(affresco::Application& app, std::chrono::milliseconds time) {
	const std::jthread stopper([&app, time] {
		std::this_thread::sleep_for(time);
		app.post([&app] { app.quit(); });
	});
	app.run();
}

/// Whether a panel, or one in it, is a label that says something. @param panel It. @param text The text; "" is always
/// said. @return Whether it does.
bool says(const Panel& panel, std::string_view text) {
	if(text.empty()) return true;
	if(const auto* const label = dynamic_cast<const affresco::Label*>(&panel); label && label->text().contains(text))
		return true;
	return std::ranges::any_of(panel.children(), [text](const auto& child) { return says(*child, text); });
}

/// The first panel shown that has an id and says something. @param panel Where to look. @param id The id.
/// @param text The text, or "". @return It, or nullptr.
Panel* seek(Panel& panel, std::string_view id, std::string_view text) {
	if(!panel.isShown()) return nullptr;
	if(panel.id() == id && says(panel, text)) return &panel;
	for(const std::unique_ptr<Panel>& child : panel.children())
		if(Panel* const found = seek(*child, id, text)) return found;
	return nullptr;
}

/// One client of the restaurant: its screen, and its window.
class Client {
public:
	/// Opens it, and comes in.
	/// @param app The application. @param name Which client: `guest`. @param address The server's address.
	/// @param secret The code or the token to write at the door. @param size The window's size: a phone's, or a
	/// tablet's.
	/// @param pictures Where its pictures go, or "".
	Client(affresco::Application& app, const std::string& name, const std::string& address, const std::string& secret,
	       std::pair<int, int> size, std::filesystem::path pictures)
	    : app_(app), name_(name), size_(size), pictures_(std::move(pictures)),
	      screen_(affresco::Screen::fromApp(affresco::Screen::clientOf(AFFRESCOUI_OSTERIA, name), {},
		                                    affresco::Screen::History::InMemory)) {
		static_cast<void>(screen_.onError(
		    [on = std::string(name)](const std::string& message) { std::cerr << on << ": " << message << '\n'; }));
		if(const auto error = screen_.network().allow(address)) throw std::runtime_error(*error);
		screen_.setServerAddress(address);
		window_ = &screen_.createWindow(app);
		window_->setSize(size.first, size.second);
		press("doorField");
		type(secret);
		press("enter");
		await("it is let in", [this] { return see("door") == nullptr; });
	}

	/// A panel that is shown. @param id Its id. @param text What it says, or "". @return It, or nullptr.
	[[nodiscard]] Panel* see(std::string_view id, std::string_view text = {}) const {
		return seek(window_->root(), id, text);
	}
	/// Waits for something. @param what It, for the failure. @param true_ Whether it is so.
	void await(const std::string& what, const std::function<bool()>& true_) const {
		const auto until = std::chrono::steady_clock::now() + patience;
		while(!true_()) {
			if(std::chrono::steady_clock::now() > until) {
				picture("failed");
				throw std::runtime_error(name_ + ": never happened: " + what + "\n" + screen_.stateJson());
			}
			runFor(app_, slice);
		}
	}
	/// Waits for a panel. @param id Its id. @param text What it says, or "".
	void await(const std::string& id, const std::string& text = {}) const {
		await("#" + id + " says '" + text + "'", [&] { return see(id, text) != nullptr; });
	}
	/// Presses a panel, once it is there. @param id Its id. @param text What it says, or "".
	void press(const std::string& id, const std::string& text = {}) const {
		await(id, text);
		window_->render();
		const affresco::Rect at = see(id, text)->bounds();
		const affresco::Vec2 middle{(at.left + at.right) / 2.0F, (at.top + at.bottom) / 2.0F};
		window_->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Press, affresco::Mods{}, middle});
		window_->routeMouseButton({affresco::MouseButton::Left, affresco::Action::Release, affresco::Mods{}, middle});
		runFor(app_, slice);
	}
	/// Types a text where the caret is. @param text ASCII.
	void type(std::string_view text) const {
		for(const char letter : text) window_->routeChar({static_cast<char32_t>(letter)});
	}
	/// Holds it another way, in Italian and in the other light, looks at something there, and puts it back.
	/// @param size The window's other size. @param id A panel there. @param text What it says in Italian.
	void turned(std::pair<int, int> size, const std::string& id, const std::string& text) const {
		window_->setSize(size.first, size.second);
		press("language", "IT");
		press("light");
		await(id, text);
		picture("turned");
		press("light");
		press("language", "EN");
		window_->setSize(size_.first, size_.second);
		runFor(app_, slice);
	}
	/// Saves a picture of its window. @param what What it shows.
	void picture(const std::string& what) const {
		if(pictures_.empty()) return;
		runFor(app_, std::chrono::milliseconds(200));
		window_->saveScreenshot(pictures_ / (name_ + "-" + what + ".ppm"), 2.0F);
	}

private:
	affresco::Application& app_;         ///< The application.
	std::string name_;                   ///< Which client it is.
	std::pair<int, int> size_;           ///< Its window's size.
	std::filesystem::path pictures_;     ///< Where its pictures go, or "".
	affresco::Screen screen_;            ///< Its screen.
	affresco::Window* window_ = nullptr; ///< Its window; the application's.
};

/// Asks osteria.py to do something to the server, and waits until it has. @param what `stop` or `start`.
void ask(const std::string& what) {
	std::cout << what << std::endl; // NOLINT(performance-avoid-endl): it is waited for
	std::string done;
	if(!std::getline(std::cin, done)) throw std::runtime_error("nobody did it: " + what);
}

/// A table orders, the kitchen cooks. @param address The server. @param code The table's code.
/// @param token The kitchen's token. @param pictures Where pictures go, or "".
void evening(const std::string& address, const std::string& code, const std::string& token,
             const std::filesystem::path& pictures) {
	affresco::Application app(affresco::ApplicationOptions{nullptr, true});
	const Client guest(app, "guest", address, code, {390, 844}, pictures);
	const Client pass(app, "kitchen", address, token, {1180, 820}, pictures);

	// The guest chooses and sends; the kitchen's board says so by itself
	guest.press("course", "Mains");
	guest.await("dish", "Carbonara");
	guest.picture("menu");
	guest.press("dish", "Carbonara");
	guest.press("dish", "Carbonara");
	guest.await("sendCount", "2 dishes");
	guest.press("send");
	guest.await("lineState", "Waiting");
	pass.await("lineCard", "2 × Carbonara");
	pass.picture("board");

	// The kitchen moves the line twice; the table is told that its dish is ready
	pass.press("lineCard", "Carbonara");
	guest.await("lineState", "Cooking");
	pass.press("lineCard", "Carbonara");
	guest.await("lineState", "Ready");
	guest.await("noticeText", "Carbonara is ready");
	guest.picture("ready");
	guest.press("noticeClose");
	guest.turned({1120, 780}, "lineState", "Pronto"); // a laptop
	pass.turned({390, 844}, "columnTab", "Pronti");   // a phone
	pass.press("lineCard", "Carbonara");
	guest.await("lineState", "Served");
	pass.await("the board is empty", [&] { return pass.see("lineCard") == nullptr; });

	// More than there is: the rule's own sentence, and the choice comes back into the basket
	guest.press("pageTab", "Menu");
	for(int i = 0; i < 6; ++i) guest.press("dish", "Carbonara");
	guest.press("send");
	guest.await("noticeText", "A dish is never ordered when none is left.");
	guest.await("sendCount", "6 dishes");
	guest.picture("refused");
	guest.press("noticeClose");
	for(int i = 0; i < 5; ++i) {
		guest.press("pageTab", "Order");
		guest.press("less");
	}
	guest.await("sendCount", "1 dish");

	// The server goes: what was read stays, and an order waits; it is back: the order goes, once
	ask("stop");
	guest.await("cutOff", "Not connected");
	guest.press("send");
	guest.await("cutOffText", "1 thing to send");
	guest.picture("offline");
	ask("start");
	guest.await("lineState", "Waiting");
	guest.await("the line is gone", [&] { return guest.see("cutOff") == nullptr; });
	pass.await("lineCard", "1 × Carbonara");

	// It pays, seeing the amount first
	guest.press("pay");
	guest.press("payYes", "42.00");
	guest.await("noOrder");
	guest.picture("paid");
}

} // namespace

/// Plays the evening. @param count How many arguments. @param values Them. @return 0 if everything held.
int main(int count, char** values) { // NOLINT(misc-const-correctness)
	if(count < 4) {
		std::cerr << "osteria.py runs this\n";
		return 2;
	}
	try {
		evening(values[1], values[2], values[3], count > 4 ? values[4] : "");
	} catch(const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
	std::cout << "done" << std::endl; // NOLINT(performance-avoid-endl): it is waited for
	return 0;
}
