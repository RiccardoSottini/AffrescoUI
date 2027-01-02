/// @file
/// pages::LivePage: the inputs' order and rate, and the messages.

#include "affresco/pages/LivePage.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/html/Assets.hpp>
#include <affresco/render/Bitmap.hpp>

#include <algorithm>
#include <utility>

namespace affresco::pages {

namespace {

/// An element of a page.
/// @param within Where to look.
/// @param id Its id.
/// @return It, or nullptr.
const html::Element* find(const html::Element& within, std::uint64_t id) { // NOLINT(misc-no-recursion): the page's tree
	if(within.id == id) return &within;
	for(const html::Element& child : within.children)
		if(const html::Element* found = find(child, id)) return found;
	return nullptr;
}

/// Whether two elements say the same to a person who presses them.
/// @param a One.
/// @param b The other.
/// @return true if so.
bool alike(const html::Element& a, const html::Element& b) { // NOLINT(misc-no-recursion): the page's tree
	if(a.tag != b.tag || a.text != b.text) return false;
	for(const html::Attribute key : {html::Attribute::Role, html::Attribute::Name, html::Attribute::Placeholder}) {
		const std::string *const one = a.attributes.find(key), *const other = b.attributes.find(key);
		if((one == nullptr) != (other == nullptr) || (one && *one != *other)) return false;
	}
	return std::ranges::equal(a.children, b.children, alike);
}

/// Adds a member to a message.
/// @param out The message.
/// @param name The member.
/// @param value Its value, as JSON.
void addMember(std::string& out, std::string_view name, std::string_view value) {
	out += '"';
	out += name;
	out += "\":";
	out += value;
	out += ',';
}

} // namespace

void Farewells::add(std::unique_ptr<Channel> channel) {
	if(channel) leaving_.push_back({.channel = std::move(channel), .since = Clock::now()});
}

void Farewells::sweep(Clock::time_point now) {
	static constexpr std::chrono::seconds moment{2};
	std::erase_if(leaving_, [now](const Leaving& leaving) { return now - leaving.since > moment; });
}

html::Page ShownPage::in(bool isDark) const {
	html::Page page = light;
	if(isDark) html::apply(page, dark);
	return page;
}

LivePage::LivePage(std::unique_ptr<AppSession> session, PageFonts& fonts, FileShelf& shelf, Farewells& farewells,
                   const PageLimits& limits)
    : session_(std::move(session)), fonts_(fonts), shelf_(shelf), farewells_(farewells), limits_(limits),
      tokens_(limits.inputBurst) {
	session_->onOpen = [this](const std::string& address) {
		if(html::isWebAddress(address)) open_ = address;
	};
	static_cast<void>(session_->view().changes()); // the page's side starts from what the first answer holds
	holdPictures();
}

LivePage::~LivePage() {
	engine_.reset();
	*alive_ = false;
	farewells_.add(std::move(channel_));
}

ShownPage LivePage::show() {
	Display display = session_->display();
	display.dark = false;
	session_->show(display);
	session_->settle();
	static_cast<void>(session_->view().changes());
	ShownPage shown{.light = session_->view().page(), .dark = {}};
	display.dark = true;
	session_->show(display);
	session_->settle();
	static_cast<void>(session_->view().changes());
	shown.dark = darkStyles(shown.light, session_->view().page());
	holdPictures();
	return shown;
}

FirstPage LivePage::about() {
	FirstPage page;
	page.title = session_->title();
	for(const html::FontFace& face : session_->view().page().fonts) page.fonts.push_back(fonts_.of(face));
	for(const auto& [id, held] : pictures_)
		page.pictures.emplace(std::to_string(id), std::string(filesPath) + held->name());
	return page;
}

std::vector<std::shared_ptr<const FileShelf::Held>> LivePage::pictures() const {
	std::vector<std::shared_ptr<const FileShelf::Held>> held;
	held.reserve(pictures_.size());
	for(const auto& [id, picture] : pictures_) held.push_back(picture);
	return held;
}

void LivePage::holdPictures() {
	std::map<std::uint64_t, std::shared_ptr<const FileShelf::Held>> now;
	for(const std::shared_ptr<const Bitmap>& image : session_->view().page().images) {
		const auto held = pictures_.find(image->id());
		now.emplace(image->id(), held != pictures_.end() ? held->second : shelf_.put("image/png", [image] {
			return html::pictureFile(*image);
		}));
	}
	pictures_ = std::move(now);
	std::erase_if(picturesTold_, [this](std::uint64_t id) { return !pictures_.contains(id); });
}

/* The connection */

void LivePage::join(std::unique_ptr<Channel> channel, const PageHello& hello, const std::string& name,
                    const std::optional<ShownPage>& shown) {
	if(channel_) leave("moved");
	*alive_ = false;
	alive_ = std::make_shared<bool>(true);
	channel_ = std::move(channel);
	if(engine_) engine_->close(); // the page's begins again
	const std::weak_ptr<bool> alive = alive_;
	channel_->onMessage.connect([this, alive](const std::string& text) {
		if(const auto here = alive.lock(); here && *here) receive(text);
	});
	channel_->onClosed.connect([this, alive] {
		const auto here = alive.lock();
		if(!here || !*here) return;
		*here = false;
		lastSeen_ = Clock::now();
		if(engine_) engine_->close();
		farewells_.add(std::move(channel_));
	});
	lastSeen_ = Clock::now();
	name_ = name;
	session_->show(hello.display);
	if(hello.got > 0 && !shown) return goOn(hello.got);
	taken_ = false; // another page, which shows the app itself
	waiting_.clear();
	waitingBytes_ = 0;
	received_ = done_ = doneTold_ = number_ = got_ = 0;
	fontsTold_.clear();
	picturesTold_.clear();
	early_ = hello.early;
	before_ = {};
	if(!shown) return sendAll(); // and what was done on a page this one doesn't know is left out
	before_ = shown->in(hello.display.dark);
	session_->settle();
	static_cast<void>(session_->view().changes());
	holdPictures();
	sent_.clear();
	sentBytes_ = 0;
	std::string members = news();
	addMember(members, "patches", html::encode(html::difference(before_, session_->view().page())));
	send(std::move(members));
}

void LivePage::goOn(std::uint64_t got) {
	const std::uint64_t first = sent_.empty() ? number_ + 1 : sent_.front().number;
	if(got > number_ || got + 1 < first) return sendAll();
	for(const Sent& message : sent_)
		if(message.number > got) channel_->send(message.text);
	changed_ = answers_ = true;
}

void LivePage::leave(std::string_view why) {
	if(!channel_) return;
	*alive_ = false;
	if(engine_) engine_->close();
	channel_->send(endMessage(why));
	farewells_.add(std::move(channel_));
	lastSeen_ = Clock::now();
}

void LivePage::receive(const std::string& text) {
	std::optional<PageMessage> message = readPageMessage(text);
	if(!message) return leave("ended"); // not our script: nothing it says is worth a guess
	switch(message->kind) {
	case PageMessage::Kind::Input:
		return take(*std::move(message));
	case PageMessage::Kind::Display:
		session_->show(message->hello.display);
		answers_ = true;
		return;
	case PageMessage::Kind::Got:
		got_ = std::max(got_, std::min(message->number, number_));
		while(!sent_.empty() && sent_.front().number <= message->number) {
			sentBytes_ -= sent_.front().text.size();
			sent_.pop_front();
		}
		return;
	case PageMessage::Kind::Lost:
		return sendAll();
	case PageMessage::Kind::Hello:
		return; // it said so already
	case PageMessage::Kind::Engine:
		if(!limits_.engine) return leave("ended"); // it wasn't offered one
		lastSeen_ = Clock::now();
		return queue({.number = 0, .input = {}, .engine = std::move(message->engine)});
	case PageMessage::Kind::Switch:
		if(!limits_.engine) return leave("ended");
		return queue({.number = 0, .input = {}, .engine = {PageEngine::handOverLetter}}); // after all that came before
	case PageMessage::Kind::Back:
		if(std::exchange(taken_, false)) sendAll();
		return;
	}
}

void LivePage::handOver() {
	const bool taken = engine_ && engine_->handOver();
	taken_ = taken_ || taken;
	std::string members;
	addMember(members, "taken", taken ? "true" : "false");
	send(std::move(members));
}

/* What the person does */

void LivePage::take(PageMessage message) {
	lastSeen_ = Clock::now();
	if(message.number <= received_) return; // sent again after a break, and it had come
	received_ = message.number;
	queue({.number = message.number, .input = std::move(message.input), .engine = {}});
}

void LivePage::queue(Waiting next) {
	waitingBytes_ += next.bytes();
	waiting_.push_back(std::move(next));
	if(waiting_.size() > limits_.inputsWaiting || waitingBytes_ > limits_.inputBytesWaiting) leave("busy");
}

bool LivePage::stillMeans(const html::Input& input) const {
	using Kind = html::Input::Kind;
	if(input.kind == Kind::Move || input.kind == Kind::Scroll || input.kind == Kind::Key ||
	   input.kind == Kind::Character)
		return true;
	const html::Element* then = find(before_.root, input.id);
	const html::Element* now = find(session_->view().page().root, input.id);
	return then && now && alike(*then, *now);
}

bool LivePage::handleNext(Clock::time_point now) {
	const double passed = std::chrono::duration<double>(now - tokensAt_).count();
	tokens_ = std::min(tokens_ + std::max(passed, 0.0) * limits_.inputsPerSecond, limits_.inputBurst);
	tokensAt_ = now;
	if(waiting_.empty() || tokens_ < 1.0) return false;
	tokens_ -= 1.0;
	const Waiting next = std::move(waiting_.front());
	waiting_.pop_front();
	waitingBytes_ -= next.bytes();
	if(!next.engine.empty()) {
		if(next.engine.front() == PageEngine::handOverLetter) {
			handOver();
			return true;
		}
		if(!engine_)
			engine_ = std::make_unique<PageEngine>(session_->screen(), [this](const std::string& text) {
				if(channel_) channel_->send(text);
			});
		static_cast<void>(engine_->hear(next.engine));
		session_->touch(); // it may have changed the app
		return true;
	}
	done_ = next.number;
	if(next.input.kind == html::Input::Kind::Resize) return true; // the page says it with its display
	if(next.number <= early_ && !stillMeans(next.input)) {
		log(LogLevel::Info, "affrescoui_server: something done before the app was there is left out: its part changed");
		return true;
	}
	if(next.number > early_) before_ = {};
	session_->input(next.input);
	return true;
}

bool LivePage::turn(Clock::time_point now) {
	const bool handled = handleNext(now);
	answers_ = answers_ || handled;
	if(session_->pending() && session_->settle()) changed_ = true;
	if(channel_ && maySend(now) && (showsHere() || done_ != doneTold_ || !open_.empty())) sendChanges(now);
	return (!waiting_.empty() && tokens_ >= 1.0) || session_->pending();
}

/* What it sends */

bool LivePage::maySend(Clock::time_point now) const {
	if(number_ - got_ >= limits_.messagesAhead) return false;
	return answers_ || !open_.empty() || now - lastSent_ >= limits_.pace;
}

std::optional<std::chrono::milliseconds> LivePage::wait(Clock::time_point now) const {
	using std::chrono::milliseconds;
	std::optional<milliseconds> least;
	const auto at = [&least](milliseconds time) { least = std::min(least.value_or(time), time); };
	if(const std::optional<double> due = session_->due())
		at(milliseconds(static_cast<long long>(std::min(*due, 3600.0) * 1000.0)));
	if(session_->pending()) at(milliseconds(0));
	if(!waiting_.empty()) at(milliseconds(tokens_ >= 1.0 ? 0 : 10));
	if(channel_ && showsHere() && number_ - got_ < limits_.messagesAhead)
		at(std::max(milliseconds(0), std::chrono::ceil<milliseconds>(limits_.pace - (now - lastSent_))));
	return least;
}

void LivePage::sendChanges(Clock::time_point now) {
	std::string members;
	if(showsHere()) {
		const std::vector<html::Patch> patches = session_->view().changes();
		holdPictures();
		members = news();
		if(!patches.empty()) addMember(members, "patches", html::encode(patches));
	}
	if(!open_.empty()) addMember(members, "open", json(std::exchange(open_, {})).dump());
	changed_ = answers_ = false;
	if(members.empty() && done_ == doneTold_) return;
	lastSent_ = now;
	send(std::move(members));
}

void LivePage::sendAll() {
	session_->settle();
	static_cast<void>(session_->view().changes());
	holdPictures();
	sent_.clear();
	sentBytes_ = 0;
	changed_ = false;
	got_ = number_; // whatever came before no longer counts
	fontsTold_.clear();
	picturesTold_.clear();
	std::string members = news();
	addMember(members, "tree", html::encode(session_->view().page().root));
	addMember(members, "focus", std::to_string(session_->view().page().focus));
	send(std::move(members));
}

std::string LivePage::news() {
	std::string out;
	if(!name_.empty()) addMember(out, "session", json(std::exchange(name_, {})).dump());
	json fonts = json::array();
	for(const html::FontFace& face : session_->view().page().fonts) {
		if(!fontsTold_.insert(face.name).second) continue;
		const PageFont font = fonts_.of(face);
		fonts.push_back({{"name", font.name}, {"usual", font.usual}, {"whole", font.whole}, {"unusual", font.unusual}});
	}
	if(!fonts.empty()) addMember(out, "fonts", fonts.dump());
	json pictures = json::object();
	for(const auto& [id, held] : pictures_)
		if(picturesTold_.insert(id).second) pictures[std::to_string(id)] = std::string(filesPath) + held->name();
	if(!pictures.empty()) addMember(out, "pictures", pictures.dump());
	return out;
}

void LivePage::send(std::string members) {
	if(!channel_) return;
	doneTold_ = done_;
	std::string text = "{" + std::move(members) + "\"done\":" + std::to_string(done_) +
	                   ",\"number\":" + std::to_string(++number_) + "}";
	channel_->send(text);
	sentBytes_ += text.size();
	sent_.push_back({.number = number_, .text = std::move(text)});
	// Past what is kept, a page that comes back too late gets everything instead
	while(sentBytes_ > limits_.bytesKept && sent_.size() > 1) {
		sentBytes_ -= sent_.front().text.size();
		sent_.pop_front();
	}
}

} // namespace affresco::pages
