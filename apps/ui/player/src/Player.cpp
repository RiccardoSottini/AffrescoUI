/// @file
/// player::Player: one window after another, and what the system and the bar ask of them.

#include "Player.hpp"

#include "HostWords.hpp"
#include "MirrorLimits.hpp"
#include "ShelfCalls.hpp"

#include <affresco/core/Log.hpp>
#include <affresco/format/App.hpp>
#include <affresco/format/Locale.hpp>
#include <affresco/net/DeviceLink.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <utility>

namespace player {

namespace {

using affresco::json;
using host::Words;

constexpr double noticeMs = 6000.0;     ///< How long a sentence stays in the bar.
constexpr std::size_t mostBytes = 120U; ///< The most of a text of the computer's in the bar.

/// The bar's way back.
constexpr Words appsWord{"Apps", "Apps", "Apps"};
/// The bar's button over an app joined.
constexpr Words goOnThere{"Continue there", "Seguir allí", "Continuer là-bas"};
/// The bar's button over a part of one.
constexpr Words wholeApp{"Whole app", "Aplicación entera", "Application entière"};
/// The computer was asked to go on there.
constexpr Words offered{"Your computer asks whether to go on there", "Tu ordenador pregunta si seguir allí",
                        "Votre ordinateur demande s'il faut continuer là-bas"};
/// It couldn't be.
constexpr Words notOffered{"Your computer couldn't be asked", "No se pudo preguntar a tu ordenador",
                           "Impossible de demander à votre ordinateur"};
/// The bar while a connection is lost.
constexpr Words lostNow{"Connection lost: trying again", "Conexión perdida: intentándolo de nuevo",
                        "Connexion perdue : nouvel essai"};
/// The bar once the computer doesn't take the phone any more.
constexpr Words endedNow{"Not connected any more", "Ya no hay conexión", "Plus de connexion"};
/// Over the camera.
constexpr Words pointAtCode{"Point at the code on your computer", "Apunta al código de tu ordenador",
                            "Visez le code sur votre ordinateur"};
/// Closes the camera.
constexpr Words cancelWord{"Cancel", "Cancelar", "Annuler"};

/// JSON text that is valid whatever bytes a name holds.
/// @param value The value.
/// @return It.
std::string dumped(const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); }

} // namespace

Player::Player(affresco::Application& application, Phone& phone)
    : application_(application), phone_(phone), locale_(affresco::format::systemLocale()), data_(phone.data()),
      joining_(network(),
	           {[&phone] { return phone.readSecret(); },
	            [&phone](const std::string& text) {
	                if(!phone.keepSecret(text))
		                affresco::log(affresco::LogLevel::Warning, "player: the computer joined isn't remembered");
                },
	            [&phone] { phone.forgetSecret(); }},
	           phone.assets() / "shared"),
      alive_(std::make_shared<bool>(true)) {
	joining_.onChanged = [this] { after(0.0, [this] { joiningChanged(); }); };
	joining_.onPart = [this] { after(0.0, [this] { joiningChanged(); }); };
	joining_.onNotice = [this](const std::string& what) { tell(what); };
	joining_.onArrived = [this](affresco::Screen& screen) {
		joined_ = &screen;
		go(Showing::Joined);
	};
	phone_.onBack = [this] { go(Showing::Shelf); };
	phone_.onAction = [this] { pressAction(); };
	application_.setLinkScheme("affrescoui");
	application_.onOpenLink.connect([this](const std::string& link) { opened(link); });
	application_.onBack.connect([this] { back(); });
	application_.onForeground.connect([this] { joining_.woken(); });
}

Player::~Player() { close(); }

host::MirrorPage Player::network() {
	host::MirrorPage page;
	page.open = [this](const std::string& url, const std::string& ticket,
	                   std::function<void(const std::string&)> onTicket) {
		return affresco::net::openDeviceLink(application_, url, ticket, std::move(onTicket));
	};
	page.probe = [this](const std::string& address, std::function<void(bool)> answered) {
		probe_ = affresco::net::probeDeviceHome(application_, address, std::move(answered));
	};
	page.after = [this](double milliseconds, std::function<void()> task) { after(milliseconds, std::move(task)); };
	return page;
}

void Player::after(double milliseconds, std::function<void()> task) {
	auto guarded = [alive = std::weak_ptr<bool>(alive_), task = std::move(task)] {
		if(!alive.expired()) task();
	};
	if(milliseconds <= 0.0 || window_ == nullptr) application_.post(std::move(guarded));
	else window_->setTimer(milliseconds, std::move(guarded));
}

void Player::run() {
	next_ = Showing::Shelf;
	while(const std::optional<Showing> now = std::exchange(next_, std::nullopt)) {
		showing_ = *now;
		try {
			open();
		} catch(const std::exception& error) {
			if(showing_ == Showing::Shelf) throw;
			notOpened_ = error.what();
			close();
			if(showing_ == Showing::Joined) joining_.stop();
			next_ = Showing::Shelf;
			continue;
		}
		application_.run();
		close();
	}
}

void Player::go(Showing what) {
	next_ = what;
	application_.quit(); // the loop ends its turn, and run() opens what is next
}

void Player::open() {
	switch(showing_) {
	case Showing::Shelf:
		return openShelf();
	case Showing::App:
		if(!app_) throw std::logic_error("no app was prepared");
		openWindow(*app_);
		break;
	case Showing::Joined:
		openWindow(*joined_);
		appName_ = host::plainText(joining_.mirror()->appName(), mostBytes);
		joining_.opened();
		break;
	}
	showBar();
}

void Player::close() {
	const bool leftApp = showing_ != Showing::Shelf;
	shelf_.reset();
	if(showing_ == Showing::App) app_.reset(); // else it is prepared, and shows next
	if(showing_ == Showing::Joined && next_ != Showing::Joined) {
		joined_ = nullptr;
		joining_.stop();
	}
	notice_.clear();
	noticeTimer_ = 0; // it goes with the window
	if(window_ != nullptr) application_.destroyWindow(*std::exchange(window_, nullptr));
	if(leftApp) phone_.showBar(std::nullopt);
}

void Player::openWindow(affresco::Screen& screen) {
	screen.setLocale(locale_);
	window_ = &screen.createWindow(application_);
	host::limitMirrored(*window_); // no assistant and no version control here for the tools to work with
}

void Player::openShelf() {
	affresco::Screen& shelf = shelf_.emplace(affresco::Screen::fromApp(phone_.assets() / "player" / "lisp", {}));
	apps_ = shelfApps(shelf);
	giveShelfCalls(shelf, apps_,
	               {.open = [this](const std::string& app) { prepare(app); },
	                .deleteData = [this](const std::string& app) { data_.remove(app); },
	                .scan = [this] { scan(); },
	                .paste = [this] { joining_.start(window_->clipboardText()); },
	                .again = [this] { joining_.again(); },
	                .forget = [this] { joining_.forget(); },
	                .stop = [this] { joining_.stop(); },
	                .view = [this] { return view(); }});
	openWindow(shelf);
	if(!link_.empty()) joining_.start(std::exchange(link_, {}));
	if(std::exchange(joinPage_, false)) pushView(true);
	if(!notOpened_.empty())
		shelf.runAction("player.note", window_->root(),
		                dumped({{"key", "notOpened"}, {"name", appName_}, {"why", std::exchange(notOpened_, {})}}));
}

void Player::prepare(const std::string& app) {
	const std::filesystem::path folder = phone_.assets() / app / "lisp";
	data_.moved(app, folder);
	affresco::Screen screen = affresco::Screen::fromApp(folder, data_.of(app), affresco::Screen::History::OnDisk);
	screen.setPlaceholderTypes(true);
	screen.allowFileDialogs(false);
	screen.allowOtherWindows(false);
	screen.allowChannels(false);
	appName_ = screen.app() != nullptr ? screen.app()->name : app;
	// Only for one that has some: a sound device opened stops the music the person listens to
	using affresco::format::AppCapability;
	if(screen.app() != nullptr &&
	   std::ranges::contains(screen.app()->capabilities, AppCapability::Kind::Audio, &AppCapability::kind))
		static_cast<void>(screen.audio());
	app_.emplace(std::move(screen));
	joining_.stop();
	go(Showing::App);
}

void Player::scan() {
	phone_.scan({std::string(pointAtCode.in(locale_)), std::string(cancelWord.in(locale_))}, &Joining::isLink,
	            [this](Scan what, const std::string& text) {
		            if(what == Scan::Read) joining_.start(text);
		            else if(what != Scan::Cancelled) joining_.cameraOff();
	            });
}

void Player::opened(const std::string& link) {
	link_ = link;
	joinPage_ = true;
	go(Showing::Shelf); // from whatever is open: the person asked for another app
}

const affresco::Screen* Player::shown() {
	if(window_ == nullptr) return nullptr;
	if(showing_ == Showing::Shelf) return shelf_ ? &*shelf_ : nullptr;
	if(showing_ == Showing::App) return app_ ? &*app_ : nullptr;
	return joining_.mirror() != nullptr ? joined_ : nullptr; // it goes with its connection
}

void Player::back() {
	const affresco::Screen* const screen = shown();
	if(screen == nullptr || next_) return;
	// As a keyboard's Escape first: a sheet that closes, or a page that turns, is what going back means there. A key
	// alone says nothing: many apps bind Escape to something that also runs with nothing to close
	const std::string before = screen->stateJson();
	affresco::KeyEvent escape;
	escape.key = affresco::Key::Escape;
	window_->routeKey(escape);
	const bool taken = screen->stateJson() != before;
	escape.action = affresco::Action::Release;
	window_->routeKey(escape);
	if(taken || next_) return;
	if(showing_ == Showing::Shelf) phone_.leave();
	else go(Showing::Shelf);
}

void Player::showBar() {
	if(showing_ == Showing::Shelf || window_ == nullptr) return;
	Bar bar{std::string(appsWord.in(locale_)), appName_, {}, showing_ == Showing::App};
	if(showing_ == Showing::Joined) {
		const std::optional<std::string> part = joining_.mirror()->part();
		if(part && !part->empty()) bar.title += ": " + host::plainText(*part, mostBytes);
		if(joining_.stage() == JoinStage::Open) bar.action = std::string((part ? wholeApp : goOnThere).in(locale_));
		else bar.title = std::string((joining_.stage() == JoinStage::Lost ? lostNow : endedNow).in(locale_));
	}
	if(!notice_.empty()) bar.title = notice_;
	phone_.showBar(bar);
}

void Player::pressAction() {
	if(showing_ != Showing::Joined || joining_.mirror() == nullptr) return;
	if(joining_.mirror()->part()) return joining_.mirror()->leavePart();
	tell(std::string((joining_.mirror()->offerContinue() ? offered : notOffered).in(locale_)));
}

void Player::tell(const std::string& text) {
	if(showing_ != Showing::Joined || window_ == nullptr) return;
	notice_ = host::plainText(text, mostBytes); // the computer's own words, some of them
	if(noticeTimer_ != 0) window_->cancelTimer(noticeTimer_);
	noticeTimer_ = window_->setTimer(noticeMs, [this] {
		noticeTimer_ = 0;
		notice_.clear();
		showBar();
	});
	showBar();
}

void Player::joiningChanged() {
	if(showing_ == Showing::Shelf) return pushView(joining_.stage() != JoinStage::Idle);
	if(showing_ != Showing::Joined || next_) return;
	if(joining_.mirror() == nullptr) return go(Showing::Shelf); // it ended for good, and says why there
	showBar();
}

void Player::pushView(bool joinPage) {
	if(!shelf_ || window_ == nullptr) return;
	json event = json::object();
	event["view"] = view();
	if(joinPage) event["page"] = "join";
	shelf_->runAction("player.show", window_->root(), dumped(event));
}

json Player::view() const { return shelfView(phone_.canScan(), data_.kept(apps_), joining_); }

} // namespace player
