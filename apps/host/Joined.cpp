/// @file
/// host::Joined: the network, the clock and the windows of an app joined from this computer.

#include "Joined.hpp"

#include "HostKeys.hpp"
#include "HostOptions.hpp"
#include "HostScreens.hpp"
#include "HostWords.hpp"
#include "Join.hpp"
#include "MirrorLimits.hpp"

#include <affresco/format/Locale.hpp>
#include <affresco/net/DeviceLink.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace host {

namespace {

/// How long a sentence shows in the mark's place, in milliseconds.
constexpr double noticeMs = 6000.0;
/// The most bytes of a sentence shown there.
constexpr std::size_t maxNoticeBytes = 160;
/// The mark's place: how far above the window's bottom its area starts.
constexpr float markRise = 56.0f;

/// What the app's title ends with.
constexpr Words elsewhere{"on another computer", "en otro ordenador", "sur un autre ordinateur"};
/// What its mark says while all is well.
constexpr Words runsThere{"This app runs on another computer", "Esta aplicación se ejecuta en otro ordenador",
                          "Cette application tourne sur un autre ordinateur"};
/// What the mark says while the connection is lost.
constexpr Words lostNow{"Connection lost: trying again", "Conexión perdida: intentándolo de nuevo",
                        "Connexion perdue : nouvel essai"};
/// What it says once the other computer doesn't take this one any more.
constexpr Words endedNow{"Not connected any more", "Ya no hay conexión", "Plus de connexion"};
/// The choice that goes on at the other computer.
constexpr Words goOnThere{"Continue there", "Seguir allí", "Continuer là-bas"};
/// What it does.
constexpr Words goOnNote{"Go on with this at the other computer, which asks first",
                         "Seguir con esto en el otro ordenador, que antes pregunta",
                         "Poursuivre sur l'autre ordinateur, qui demande d'abord"};
/// What the mark says once it was asked.
constexpr Words offered{"The other computer asks whether to go on there", "El otro ordenador pregunta si seguir allí",
                        "L'autre ordinateur demande s'il faut continuer là-bas"};
/// What it says when it couldn't be.
constexpr Words notOffered{"The other computer couldn't be asked", "No se pudo preguntar al otro ordenador",
                           "Impossible de demander à l'autre ordinateur"};
/// The choice that shows the whole app again.
constexpr Words wholeApp{"Whole app", "Aplicación entera", "Application entière"};
/// What it does.
constexpr Words wholeNote{"Show all of the app here again", "Mostrar aquí de nuevo toda la aplicación",
                          "Afficher de nouveau toute l'application ici"};
/// The choice that takes another link.
constexpr Words anotherLink{"Use another link", "Usar otro enlace", "Utiliser un autre lien"};
/// The choice that closes the window.
constexpr Words leave{"Leave", "Salir", "Quitter"};
/// What it does.
constexpr Words leaveNote{"Close this window: the app goes on at the other computer",
                          "Cerrar esta ventana: la aplicación sigue en el otro ordenador",
                          "Fermer cette fenêtre : l'application continue sur l'autre ordinateur"};

/// A sentence cut to a length, at a character's start.
/// @param text The sentence.
/// @param most The most bytes.
/// @return It.
std::string cut(std::string text, std::size_t most) {
	if(text.size() <= most) return text;
	while(most > 0 && (static_cast<unsigned char>(text[most]) & 0xC0U) == 0x80U) --most;
	text.resize(most);
	return text + "…";
}

} // namespace

/// What a Joined holds. The posted tasks hold it weakly; the callbacks of its windows and its Join go with it.
struct Joined::State {
	affresco::Application& application;            ///< The application.
	std::filesystem::path file;                    ///< The window's screen file.
	std::string locale{};                          ///< The person's language.
	std::weak_ptr<State> self{};                   ///< Itself, for what may run after it.
	std::shared_ptr<void> probe{};                 ///< The question under way (net::probeDeviceHome()).
	std::unique_ptr<Join> join{};                  ///< The app, and the connection to its computer.
	std::optional<affresco::Screen> panelScreen{}; ///< The screen of the window that takes the link, while open.
	affresco::Window* panel = nullptr;             ///< That window, while open.
	affresco::Window* app = nullptr;               ///< The app's window, once it arrived.
	std::string base{};                            ///< The app's name, or its window's title.
	std::uint64_t mark = 0;                        ///< The mark over the app, or 0.
	std::uint64_t noticeTimer = 0;                 ///< The timer that ends a sentence, on the app's window.
	std::string notice{};                          ///< The sentence shown in the mark's place, or empty.
	std::vector<std::function<void()>> choices{};  ///< What each option of the choice open does.

	/// Holds what it is given.
	/// @param in The application.
	/// @param screenFile The window's screen file.
	State(affresco::Application& in, std::filesystem::path screenFile)
	    : application(in), file(std::move(screenFile)), locale(affresco::format::systemLocale()) {}

	/// A text of the host's in the person's language.
	/// @param words The text.
	/// @return It.
	[[nodiscard]] std::string say(const Words& words) const { return std::string(words.in(locale)); }

	/// Runs a task later, unless this is gone by then.
	/// @param milliseconds How much later.
	/// @param task The task.
	void after(double milliseconds, std::function<void()> task) {
		auto guarded = [weak = self, task = std::move(task)] {
			if(const std::shared_ptr<State> state = weak.lock()) task();
		};
		affresco::Window* const window = app != nullptr ? app : panel;
		if(milliseconds <= 0.0 || window == nullptr) application.post(std::move(guarded));
		else window->setTimer(milliseconds, std::move(guarded));
	}

	/// How the app connects from here.
	/// @return It.
	MirrorPage page() {
		MirrorPage page;
		page.silent = environmentHas("AFFRESCOUI_HIDDEN");
		page.open = [this](const std::string& url, const std::string& ticket,
		                   std::function<void(const std::string&)> onTicket) {
			return affresco::net::openDeviceLink(application, url, ticket, std::move(onTicket));
		};
		page.probe = [this](const std::string& address, std::function<void(bool)> answered) {
			probe = affresco::net::probeDeviceHome(application, address, std::move(answered));
		};
		page.after = [this](double milliseconds, std::function<void()> task) { after(milliseconds, std::move(task)); };
		return page;
	}

	/// Opens the window that takes the link, or brings it to the front.
	void openPanel() {
		if(panel != nullptr) return panel->focus();
		panelScreen.emplace(readHostScreen(file));
		panelScreen->setLocale(locale);
		giveJoinCalls(*panelScreen, *join, [this] {
			if(panel != nullptr) panel->setShouldClose(true); // the loop then tells closed()
		});
		panel = &panelScreen->createWindow(application);
	}

	/// Frees the window that takes the link, its screen before it.
	void closePanel() {
		if(panel == nullptr) return;
		panelScreen.reset();
		application.destroyWindow(*std::exchange(panel, nullptr));
	}

	/// Frees the app's window.
	void closeApp() {
		if(app == nullptr) return;
		mark = noticeTimer = 0; // they go with it
		application.destroyWindow(*std::exchange(app, nullptr));
	}

	/// Shows an app that arrived in a window of its own, where the one before was if the app was opened anew.
	/// @param screen The app's screen.
	/// @throws std::exception If the window can't be made: the app then can't be opened here.
	void arrived(affresco::Screen& screen) {
		std::optional<affresco::Vec2> at;
		if(app != nullptr) at = app->position();
		affresco::Window* made = nullptr;
		try {
			made = &screen.createWindow(application);
		} catch(...) {
			closeApp(); // its screen is gone already
			throw;
		}
		closeApp();
		app = made;
		limitMirrored(*app);
		if(at) app->setPosition(*at);
		base = join->mirror()->appName();
		if(base.empty()) base = app->title();
		listen();
		join->opened();
		changed();
	}

	/// Listens to the app's window. A window closing may still tell of a key let go, once this has gone.
	void listen() const {
		app->onKey.connect([weak = self](const affresco::KeyEvent& event) {
			if(const std::shared_ptr<State> state = weak.lock()) state->key(event);
		});
		app->onResize.connect([weak = self](const affresco::ResizeEvent&) {
			if(const std::shared_ptr<State> state = weak.lock()) state->showMark();
		});
		app->onMouseMove.connect([weak = self](const affresco::MouseMoveEvent&) {
			const std::shared_ptr<State> state = weak.lock();
			if(state && state->join->state() == JoinState::Lost) state->join->woken(); // the person looks at it
		});
	}

	/// Shows what became of joining: the window that takes the link while there is something to say or to paste, the
	/// app's title and mark once it shows.
	void changed() {
		const JoinState now = join->state();
		if(now == JoinState::Open && app != nullptr) closePanel();
		if(now == JoinState::Failed) {
			openPanel(); // first, as the process ends with its last window
			closeApp();
		}
		if(now == JoinState::Ended) openPanel();
		if(panel != nullptr && panelScreen)
			panelScreen->runAction("join.show", panel->root(),
			                       affresco::json{{"view", join->status()}}.dump(
			                           -1, ' ', false, affresco::json::error_handler_t::replace));
		if(app == nullptr) return;
		app->setTitle(base + " (" + say(elsewhere) + ")");
		showMark();
	}

	/// Shows the mark: a sentence while there is one, how the connection is while it is lost, else where the app runs.
	void showMark() {
		if(app == nullptr) return;
		if(mark != 0) app->hideMark(std::exchange(mark, 0));
		const auto width = static_cast<float>(app->width()), height = static_cast<float>(app->height());
		affresco::AreaMark shown{{0.0f, std::max(height - markRise, 0.0f), width, height}, {}, {}};
		const JoinState now = join->state();
		if(!notice.empty()) {
			shown.label = notice;
		} else if(now == JoinState::Lost) {
			shown.label = say(lostNow);
		} else if(now != JoinState::Open) {
			shown.label = say(endedNow);
		} else {
			shown.icon = "monitor";
			shown.label = say(runsThere);
			if(const auto part = join->mirror()->part()) shown.label += ": " + cut(*part, maxNoticeBytes);
		}
		mark = app->showMark(std::move(shown), [this] { choose(); });
	}

	/// Says something in the mark's place for a while.
	/// @param text The sentence.
	void tell(std::string text) {
		if(app == nullptr) return;
		notice = cut(std::move(text), maxNoticeBytes);
		if(noticeTimer != 0) app->cancelTimer(noticeTimer);
		noticeTimer = app->setTimer(noticeMs, [this] {
			noticeTimer = 0;
			notice.clear();
			showMark();
		});
		showMark();
	}

	/// Offers what the person can do with an app that runs elsewhere, by the mark.
	void choose() {
		if(app == nullptr || app->choosing()) return;
		affresco::ChooseOptions options;
		choices.clear();
		const auto offer = [&](const Words& label, const char* icon, const Words& note, std::function<void()> run) {
			options.options.push_back({.id = {}, .label = say(label), .icon = icon, .note = say(note)});
			choices.push_back(std::move(run));
		};
		if(join->state() == JoinState::Open) {
			offer(goOnThere, "monitor", goOnNote,
			      [this] { tell(say(join->mirror()->offerContinue() ? offered : notOffered)); });
			if(join->mirror()->part()) offer(wholeApp, "maximize", wholeNote, [this] { join->mirror()->leavePart(); });
		} else if(join->state() != JoinState::Lost) {
			offer(anotherLink, "link", runsThere, [this] { openPanel(); });
		}
		offer(leave, "log-out", leaveNote, [this] { app->setShouldClose(true); });
		const auto width = static_cast<float>(app->width()), height = static_cast<float>(app->height());
		options.area = {width - 40.0f, std::max(height - markRise, 0.0f), width, height};
		options.caption = say(runsThere);
		app->choose(std::move(options), [this](const affresco::ChooseResult& result) {
			if(!result.closed && result.option < choices.size()) choices[result.option]();
		});
	}

	/// Opens the choice on the person's own chord, the one that opens the panel for other devices at the app's home.
	/// @param event The key.
	void key(const affresco::KeyEvent& event) {
		if(app != nullptr && devicesChord(event) && !app->keyTaken() && app->routingOwnPress()) choose();
	}
};

Joined::Joined(affresco::Application& application, std::filesystem::path panel, std::filesystem::path shared,
               const std::string& link)
    : state_(std::make_shared<State>(application, std::move(panel))) {
	State* state = state_.get();
	state->self = state_;
	state->join = std::make_unique<Join>(
	    state->page(), [state](affresco::Screen& screen) { state->arrived(screen); }, std::move(shared));
	// On a turn of its own: it changes inside calls of the window's own screen, and inside the connection's
	state->join->onChanged.connect([state] { state->after(0.0, [state] { state->changed(); }); });
	state->join->onNotice.connect([state](const std::string& what) { state->tell(what); });
	state->join->onPart.connect([state] { state->showMark(); });
	state->openPanel();
	if(!link.empty()) state->join->start(link);
}

Joined::~Joined() {
	State& state = *state_;
	state.closePanel();
	state.self.reset();
	state.join.reset(); // the app's screen before its window
	state.closeApp();
}

void Joined::show() {
	affresco::Window* const window = state_->panel != nullptr ? state_->panel : state_->app;
	if(window != nullptr) window->focus();
}

bool Joined::waiting() const noexcept { return state_->app == nullptr; }

bool Joined::closed(const affresco::Window& window) {
	if(&window == state_->app) return true;
	if(&window != state_->panel) return false;
	state_->closePanel();
	return state_->app == nullptr;
}

} // namespace host
