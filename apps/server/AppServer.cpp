/// @file
/// server::AppServer: the requests, the sessions and the sign-ins.

#include "AppServer.hpp"

#include "HostWords.hpp"
#include "WebAssets.hpp"

#include <affresco/core/Json.hpp>
#include <affresco/core/Log.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/html/Document.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace affresco::server {

namespace {

/// Where the page's script joins the server.
constexpr std::string_view livePath = "/live";
/// How a page nobody may keep is sent.
constexpr const char* neverKept = "no-store";
/// How a file whose name never means anything else is sent.
constexpr const char* keptForGood = "public, max-age=31536000, immutable";

/// The languages a document has texts in.
/// @param document The document.
/// @return Their tags, its default first.
std::vector<std::string> languagesOf(const json& document) {
	std::vector<std::string> languages;
	const json strings = document.value("strings", json::object());
	if(!strings.is_object()) return languages;
	for(const auto& [key, value] : strings.items())
		if(value.is_object() && key != "locale") languages.push_back(key);
	const json usual = strings.value("default", json("en"));
	const auto first = std::ranges::find_if(languages, [&usual](const std::string& tag) { return usual == tag; });
	if(first != languages.end()) std::rotate(languages.begin(), first, std::next(first));
	return languages;
}

/// Whether a request comes from a phone, as far as it says.
/// @param request The request.
/// @return true if so.
bool isPhone(const HttpRequest& request) { return request.mobile.value_or(request.agent.contains("Mobi")); }

/// The display a first page is laid out for, until its browser says what it has.
/// @param phone Whether it is a phone.
/// @return It.
Display likely(bool phone) {
	return phone ? Display{.width = 390, .height = 844, .scale = 3.0f, .touch = true} : Display{};
}

/// The answer with a document of the server's.
/// @param page The document.
/// @param cache How it may be kept.
/// @return It.
HttpAnswer documentAnswer(const WrittenPage& page, std::string cache) {
	HttpAnswer answer{.status = 200, .type = "text/html; charset=utf-8", .cache = std::move(cache)};
	answer.body = std::make_shared<const std::string>(page.html);
	answer.headers = {{"Content-Security-Policy", page.policy}};
	return answer;
}

/// Puts the smaller form of a file in its answer, if the browser reads it.
/// @param answer The answer.
/// @param file The file.
/// @param request What asked.
void give(HttpAnswer& answer, const WebFile& file, const HttpRequest& request) {
	const bool small = file.smaller && std::ranges::find(request.encodings, "gzip") != request.encodings.end();
	answer.body = small ? file.smaller : file.bytes;
	answer.encoding = small ? "gzip" : "";
	answer.headers.emplace_back("Vary", "Accept-Encoding");
}

/// The name of the server's cookie. A cookie of one port is sent to every port of the same host, so the port is in it.
/// @param request The request, whose Host was checked.
/// @param client Whom it comes from.
/// @return It.
std::string cookieName(const HttpRequest& request, const WebClient& client) {
	if(client.secure) return "__Host-affresco";
	const std::size_t colon = request.host.rfind(':');
	return "affresco-" + (colon == std::string::npos ? std::string("80") : request.host.substr(colon + 1));
}

/// A Set-Cookie of the server's: scripts can't read it, and no other site's request carries it.
/// @param name Its name.
/// @param value Its value; empty to take it away.
/// @param client Whom it is for.
/// @return The header's value.
std::string cookie(const std::string& name, const std::string& value, const WebClient& client) {
	return name + "=" + value + "; Path=/; HttpOnly; SameSite=Strict" + (client.secure ? "; Secure" : "") +
	       (value.empty() ? "; Max-Age=0" : "");
}

/// Whether a cookie's value is one this server gives out: 32 hexadecimal digits.
/// @param value The value.
/// @return true if so.
bool isName(std::string_view value) {
	return value.size() == 32 && value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

} // namespace

/* Setting up */

AppServer::AppServer(Executor& loop, Application& application, AppServerOptions options)
    : loop_(loop), application_(application), options_(std::move(options)),
      pageRate_(options_.limits.pageBurst, options_.limits.pagesPerSecond),
      signInRate_(options_.limits.signInBurst, options_.limits.signInsPerSecond) {
	std::string document;
	{
		AppSession first(application_, loop_, options_.app, {}, {}, {});
		const format::AppManifest* manifest = first.screen().app();
		if(!manifest) throw std::runtime_error(options_.app.folder.string() + ": not an app");
		web_ = manifest->web;
		title_ = manifest->name;
		personal_ = first.personal();
		document = first.screen().documentJson();
	}
	languages_ = languagesOf(json::parse(document, nullptr, false));
	fonts_ = std::make_unique<PageFonts>(shelf_, document);
	openToAll_ = options_.openToAll || web_.openToAll;
	if(!openToAll_ && !options_.people)
		throw std::runtime_error("the app isn't open to everybody, and nobody can sign in: add a token with "
		                         "--add-token NAME, or open it with --public");
	const std::array scripts{std::pair("view.js", assets::viewScript()), std::pair("live.js", assets::liveScript())};
	std::string all;
	for(const auto& [name, script] : scripts) all += script;
	scripts_ = "/w/" + sha256::hex(all).substr(0, 16) + "/";
	for(const auto& [name, script] : scripts)
		scriptFiles_.emplace(scripts_ + name, makeWebFile("text/javascript; charset=utf-8", std::string(script)));
	const std::weak_ptr<bool> alive = alive_;
	WebHandlers handlers{
	    .answer = [this](const HttpRequest& request, const std::string& body,
		                 const WebClient& client) { return answer(request, body, client); },
	    .admit = [this](const HttpRequest& request, const WebClient& client) { return admit(request, client); },
	    .opened =
	        [this, alive](std::unique_ptr<Channel> socket, const std::string& path, const std::string& pass,
			              const WebClient& client) {
		        static_cast<void>(path);
		        const json who = json::parse(pass, nullptr, false);
		        if(alive.expired() || !who.is_object()) return;
		        arrive(std::move(socket), {.visitor = who.value("visitor", ""), .person = who.value("person", "")},
				       client);
	        }};
	listener_ = std::make_unique<WebListener>(loop_, options_.address, std::move(handlers), options_.web);
}

AppServer::~AppServer() {
	alive_.reset();
	{
		const std::scoped_lock lock(questions_->mutex);
		questions_->closed = true;
	}
	questions_->ready.notify_all();
	listener_.reset();
	for(auto& [socket, arriving] : arriving_) *arriving.alive = false;
}

/* Requests, on their own threads */

HttpAnswer AppServer::answer(const HttpRequest& request, const std::string& body, const WebClient& client) {
	if(request.method == "POST")
		return request.path == "/sign-in" || request.path == "/sign-out" ? sign(request, body, client)
		                                                                 : plainAnswer(404);
	if(const auto script = scriptFiles_.find(request.path); script != scriptFiles_.end()) {
		HttpAnswer answer{.status = 200, .type = script->second.type, .cache = keptForGood};
		give(answer, script->second, request);
		return answer;
	}
	if(request.path.starts_with(filesPath)) {
		const auto held = shelf_.find(std::string_view(request.path).substr(filesPath.size()));
		if(!held) return plainAnswer(404);
		const WebFile& file = held->file();
		HttpAnswer answer{.status = 200, .type = file.type, .cache = file.type == "font/ttf" ? keptForGood : neverKept};
		give(answer, file, request);
		return answer;
	}
	if(request.path != "/") return plainAnswer(404);
	const Who who = whoIs(request, client);
	if(!openToAll_ && who.person.empty()) return signInPage(request, false);
	return ask([this, request, who, client] { return page(request, who, client); });
}

HttpAnswer AppServer::ask(std::function<HttpAnswer()> question) {
	const auto answer = std::make_shared<std::optional<HttpAnswer>>();
	const std::shared_ptr<Questions> questions = questions_;
	{
		const std::scoped_lock lock(questions->mutex);
		if(questions->closed || questions->waiting >= options_.limits.asked) return plainAnswer(503);
		++questions->waiting;
	}
	loop_.post([questions, answer, question = std::move(question)] {
		{
			const std::scoped_lock lock(questions->mutex);
			if(questions->closed) return;
		}
		HttpAnswer made = plainAnswer(500);
		try {
			made = question();
		} catch(const std::exception& error) {
			log(LogLevel::Error, std::string("affrescoui_server: a page couldn't be made: ") + error.what());
		}
		{
			const std::scoped_lock lock(questions->mutex);
			*answer = std::move(made);
			--questions->waiting;
		}
		questions->ready.notify_all();
	});
	constexpr std::chrono::seconds patience{30};
	std::unique_lock lock(questions->mutex);
	questions->ready.wait_for(lock, patience, [&] { return questions->closed || answer->has_value(); });
	return answer->has_value() ? *std::move(*answer) : plainAnswer(503);
}

AppServer::Who AppServer::whoIs(const HttpRequest& request, const WebClient& client) {
	const std::string value = cookieNamed(request.cookies, cookieName(request, client));
	if(!isName(value)) return {};
	const std::scoped_lock lock(signedInMutex_);
	const auto found = signedIn_.find(sha256::hex(value));
	const bool in = found != signedIn_.end() && found->second.until > Clock::now();
	return {.visitor = value, .person = in ? found->second.person : std::string()};
}

WebAdmission AppServer::admit(const HttpRequest& request, const WebClient& client) {
	if(request.path != livePath || web_.render == format::AppWeb::Render::Static) return {.status = 404};
	Who who = whoIs(request, client);
	if(!openToAll_ && who.person.empty()) return {.status = 401};
	WebAdmission admission;
	if(who.visitor.empty()) { // a first page sets no cookie, so that it can be everybody's
		who.visitor = randomName();
		admission.cookie = cookie(cookieName(request, client), who.visitor, client);
	}
	admission.pass = json({{"visitor", who.visitor}, {"person", who.person}}).dump();
	return admission;
}

HttpAnswer AppServer::sign(const HttpRequest& request, const std::string& body, const WebClient& client) {
	const std::string name = cookieName(request, client);
	const std::string before = cookieNamed(request.cookies, name);
	HttpAnswer back{.status = 303, .headers = {{"Location", "/"}}};
	std::optional<std::string> person;
	if(request.path == "/sign-in") {
		if(!options_.people || !signInRate_.allows(client.address)) return plainAnswer(options_.people ? 429 : 404);
		const std::optional<std::string> token = request.form ? formField(body, "token") : std::nullopt;
		person = token ? options_.people->verify(*token) : std::nullopt;
		if(!person) return signInPage(request, true);
	}
	const std::string value = person ? randomName() : std::string();
	const std::scoped_lock lock(signedInMutex_);
	signedIn_.erase(sha256::hex(before));
	if(person) {
		constexpr std::size_t most = 4096;
		if(signedIn_.size() >= most)
			signedIn_.erase(
			    std::ranges::min_element(signedIn_, {}, [](const auto& entry) { return entry.second.until; }));
		signedIn_.insert_or_assign(sha256::hex(value),
		                           SignedIn{.person = *person, .until = Clock::now() + options_.limits.signInTime});
	}
	back.headers.emplace_back("Set-Cookie", cookie(name, value, client));
	return back;
}

HttpAnswer AppServer::signInPage(const HttpRequest& request, bool wrong) const {
	const std::string language = languageFor(request.languages, {"en", "es", "fr"});
	const auto say = [&language](const host::Words& words) { return std::string(words.in(language)); };
	const std::string sheet(assets::liveSheet());
	std::string html = "<!doctype html>\n<html lang=\"" + language + "\">\n<head>\n<meta charset=\"utf-8\">\n" +
	                   "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n" +
	                   "<meta name=\"color-scheme\" content=\"light dark\">\n";
	// Come from another site, the browser kept the cookie to itself: asking again from here brings it
	if(request.site == "cross-site" && !wrong) html += "<meta http-equiv=\"refresh\" content=\"0;url=/\">\n";
	html += "<title>";
	html::escape(html, title_);
	html += "</title>\n<style>" + sheet + "</style>\n</head>\n<body>\n<main class=\"affresco-notice\">\n<h1>";
	html::escape(html, title_);
	html += "</h1>\n";
	if(wrong)
		html += "<p role=\"alert\">" +
		        say({"This access code isn't valid.", "Este código de acceso no es válido.",
		             "Ce code d'accès n'est pas valide."}) +
		        "</p>\n";
	html += "<form method=\"post\" action=\"/sign-in\">\n<label>" +
	        say({"Your access code", "Tu código de acceso", "Votre code d'accès"}) +
	        "<input type=\"password\" name=\"token\" autocomplete=\"current-password\" required autofocus></label>\n" +
	        "<button type=\"submit\">" + say({"Open", "Abrir", "Ouvrir"}) +
	        "</button>\n</form>\n</main>\n</body>\n</html>\n";
	HttpAnswer answer =
	    documentAnswer({.html = std::move(html), .policy = policyFor(sheet, "form-action 'self'")}, neverKept);
	answer.status = wrong ? 403 : 200;
	return answer;
}

/* The pages, on the main thread */

std::unique_ptr<LivePage> AppServer::open(const std::string& person, const Display& display,
                                          const std::string& language) {
	// A name may hold anything: its folder is called by its hash
	const std::filesystem::path data =
	    person.empty() ? std::filesystem::path() : options_.data / "people" / sha256::hex(person).substr(0, 32);
	if(!data.empty()) std::filesystem::create_directories(data);
	return std::make_unique<LivePage>(
	    std::make_unique<AppSession>(application_, loop_, options_.app, data, display, language), *fonts_, shelf_,
	    farewells_, options_.page);
}

WrittenPage AppServer::write(LivePage& page, const ShownPage& shown, const std::string& name,
                             const std::string& language) const {
	FirstPage about = page.about();
	about.language = language;
	about.scripts = scripts_;
	about.session = name;
	return writeFirstPage({{.page = &shown.light, .dark = shown.dark, .width = page.session().display().width}}, about);
}

WrittenPage AppServer::writeStatic(const std::string& language, Pictures& pictures) {
	const std::unique_ptr<LivePage> wide = open({}, likely(false), language), narrow = open({}, likely(true), language);
	const ShownPage first = wide->show(), second = narrow->show();
	FirstPage about = wide->about(), other = narrow->about();
	about.language = language;
	about.pictures.merge(other.pictures);
	for(PageFont& font : other.fonts)
		if(std::ranges::find(about.fonts, font.name, &PageFont::name) == about.fonts.end())
			about.fonts.push_back(std::move(font));
	for(const LivePage* page : {wide.get(), narrow.get()})
		std::ranges::copy(page->pictures(), std::back_inserter(pictures));
	return writeFirstPage({{.page = &first.light, .dark = first.dark, .width = likely(false).width},
	                       {.page = &second.light, .dark = second.dark, .width = likely(true).width}},
	                      about);
}

const AppServer::Made& AppServer::pageForAll(const std::string& language, bool phone) {
	const bool still = web_.render == format::AppWeb::Render::Static;
	const std::string key = language + (phone && !still ? "/phone" : "");
	const auto found = made_.find(key);
	// What a page shows may depend on the time; a static one is the app's version, whatever the time
	if(found != made_.end() && (still || Clock::now() - found->second.at < options_.limits.cacheTime))
		return found->second;
	Made made;
	made.at = Clock::now();
	WrittenPage written;
	if(still) {
		written = writeStatic(language, made.pictures);
	} else {
		const std::unique_ptr<LivePage> page = open({}, likely(phone), language);
		made.shown = page->show();
		made.pictures = page->pictures();
		// Called by what it shows: made again and the same, it is the same page to a browser that has it
		made.name = "=" + sha256::hex(write(*page, made.shown, {}, language).html).substr(0, 32);
		written = write(*page, made.shown, made.name, language);
	}
	made.answer = documentAnswer(written, openToAll_ ? "public, no-cache" : "private, no-cache");
	made.answer.tag = "\"" + sha256::hex(written.html).substr(0, 32) + "\"";
	made.answer.headers.emplace_back("Vary", "Accept-Language, User-Agent, Sec-CH-UA-Mobile");
	made.answer.body = nullptr; // give() has it from the file
	made.file = makeWebFile("text/html; charset=utf-8", std::move(written.html));
	return made_.insert_or_assign(key, std::move(made)).first->second;
}

HttpAnswer AppServer::page(const HttpRequest& request, const Who& who, const WebClient& client) {
	const std::string language = languageFor(request.languages, languages_);
	const bool phone = isPhone(request);
	if(!personal_ && who.person.empty()) {
		const Made& made = pageForAll(language, phone);
		HttpAnswer answer = made.answer;
		if(request.knownTag == answer.tag) {
			answer.status = 304;
			answer.body = nullptr;
			return answer;
		}
		give(answer, made.file, request);
		return answer;
	}
	const auto mine = std::ranges::find_if(
	    visits_, [&who](const auto& entry) { return !who.person.empty() && entry.second.person == who.person; });
	if(mine == visits_.end() && !pageRate_.allows(client.address)) return plainAnswer(429);
	WrittenPage written;
	if(web_.render == format::AppWeb::Render::Static) {
		const std::unique_ptr<LivePage> page = open(who.person, likely(phone), language);
		written = write(*page, page->show(), {}, language);
	} else {
		const auto at = mine != visits_.end() ? mine : visit(who, client, likely(phone), language);
		if(at == visits_.end()) return plainAnswer(503);
		Visit& visit = at->second;
		visit.shown = visit.page->joined() ? visit.page->showing() : visit.page->show();
		written = write(*visit.page, *visit.shown, at->first, language);
	}
	HttpAnswer answer = documentAnswer(written, neverKept);
	give(answer, makeWebFile(answer.type, std::move(written.html)), request);
	return answer;
}

/* The sessions */

bool AppServer::makeRoom(bool waiting) {
	auto oldest = visits_.end();
	for(auto at = visits_.begin(); at != visits_.end(); ++at) {
		const Visit& visit = at->second;
		if(visit.page->joined() || (waiting && !(visit.visitor.empty() && visit.person.empty()))) continue;
		if(oldest == visits_.end() || visit.page->lastSeen() < oldest->second.page->lastSeen()) oldest = at;
	}
	if(oldest == visits_.end()) return false;
	visits_.erase(oldest);
	return true;
}

AppServer::Visits::iterator AppServer::visit(const Who& who, const WebClient& client, const Display& display,
                                             const std::string& language) {
	const auto isTheirs = [&client](const auto& entry) { return entry.second.address == client.address; };
	const auto waits = [](const auto& entry) { return entry.second.visitor.empty() && entry.second.person.empty(); };
	const auto theirs = static_cast<std::size_t>(std::ranges::count_if(visits_, isTheirs));
	if(theirs >= options_.limits.sessionsEach) {
		const auto left = std::ranges::find_if(
		    visits_, [&isTheirs](const auto& entry) { return isTheirs(entry) && !entry.second.page->joined(); });
		if(left == visits_.end()) return visits_.end();
		visits_.erase(left);
	}
	if(visits_.size() >= options_.limits.sessions && !makeRoom(false)) return visits_.end();
	const auto waiting = static_cast<std::size_t>(std::ranges::count_if(visits_, waits));
	if(waiting >= options_.limits.waiting) static_cast<void>(makeRoom(true));
	return visits_
	    .emplace(randomName(), Visit{.page = open(who.person, display, language),
	                                 .visitor = {},
	                                 .person = who.person,
	                                 .address = client.address,
	                                 .shown = std::nullopt})
	    .first;
}

void AppServer::arrive(std::unique_ptr<Channel> socket, const Who& who, const WebClient& client) {
	Channel* const key = socket.get();
	const auto alive = std::make_shared<bool>(true);
	key->onMessage.connect([this, key, alive](const std::string& text) {
		if(!*alive) return;
		*alive = false; // whatever comes next is its page's to hear
		Arriving arriving = std::move(arriving_.extract(key).mapped());
		const std::optional<PageMessage> message = readPageMessage(text);
		if(!message || message->kind != PageMessage::Kind::Hello) return farewells_.add(std::move(arriving.socket));
		join(std::move(arriving.socket), message->hello, arriving.who, arriving.client);
	});
	key->onClosed.connect([this, key, alive] {
		if(!*alive) return;
		*alive = false;
		farewells_.add(std::move(arriving_.extract(key).mapped().socket));
	});
	arriving_.emplace(
	    key,
	    Arriving{.socket = std::move(socket), .who = who, .client = client, .since = Clock::now(), .alive = alive});
}

void AppServer::join(std::unique_ptr<Channel> socket, const PageHello& hello, const Who& who, const WebClient& client) {
	const auto refuse = [&](const char* why) {
		socket->send("{\"end\":\"" + std::string(why) + "\"}");
		farewells_.add(std::move(socket));
	};
	auto at = visits_.find(hello.session);
	// Only its own browser gets a session back, and only the one who signed in gets theirs
	if(at != visits_.end() && (at->second.person != who.person || (who.person.empty() && !at->second.visitor.empty() &&
	                                                               at->second.visitor != who.visitor)))
		at = visits_.end();
	if(at == visits_.end() && !who.person.empty())
		at = std::ranges::find_if(visits_, [&who](const auto& entry) { return entry.second.person == who.person; });
	std::optional<ShownPage> shown;
	PageHello said = hello;
	if(at != visits_.end()) {
		if(at->first != hello.session) said.got = 0; // it showed another one, that ended
		else if(hello.got == 0) shown = std::exchange(at->second.shown, std::nullopt);
	} else {
		if(!pageRate_.allows(client.address)) return refuse("busy");
		try {
			at = visit(who, client, hello.display, languageFor(hello.language, languages_));
		} catch(const std::exception& error) {
			log(LogLevel::Error, std::string("affrescoui_server: a session couldn't be opened: ") + error.what());
			at = visits_.end();
		}
		if(at == visits_.end()) return refuse("busy");
		said.got = 0;
		const auto made = std::ranges::find_if(made_, [&hello](const auto& entry) {
			return !hello.session.empty() && entry.second.name == hello.session;
		});
		if(made != made_.end()) shown = made->second.shown;
	}
	at->second.visitor = who.visitor;
	at->second.address = client.address;
	at->second.page->join(std::move(socket), said, at->first, shown);
}

/* Their turns */

void AppServer::turn() {
	const Clock::time_point now = Clock::now();
	if(now - swept_ >= std::chrono::seconds(1)) sweep(now);
	more_ = false;
	std::vector<std::string> broken;
	for(auto& [name, visit] : visits_) {
		try {
			more_ = visit.page->turn(now) || more_;
		} catch(const std::exception& error) {
			log(LogLevel::Error, std::string("affrescoui_server: a session ended: ") + error.what());
			broken.push_back(name);
		}
	}
	for(const std::string& name : broken) {
		visits_.find(name)->second.page->leave("ended");
		visits_.erase(name);
	}
}

std::chrono::milliseconds AppServer::wait() const {
	using std::chrono::milliseconds;
	if(more_) return milliseconds(0);
	const bool quiet = visits_.empty() && arriving_.empty() && farewells_.size() == 0;
	milliseconds least = quiet ? milliseconds(60'000) : milliseconds(1'000);
	const Clock::time_point now = Clock::now();
	for(const auto& [name, visit] : visits_)
		if(const auto wait = visit.page->wait(now)) least = std::min(least, *wait);
	return least;
}

void AppServer::sweep(Clock::time_point now) {
	swept_ = now;
	farewells_.sweep(now);
	const AppLimits& limits = options_.limits;
	const std::scoped_lock lock(signedInMutex_);
	std::erase_if(signedIn_, [now](const auto& entry) { return entry.second.until <= now; });
	for(auto at = visits_.begin(); at != visits_.end();) {
		const Visit& visit = at->second;
		const auto quiet = now - visit.page->lastSeen();
		if(visit.page->joined()) {
			const bool out = !visit.person.empty() && !signedIn_.contains(sha256::hex(visit.visitor));
			if(out || quiet > limits.idleTime) visit.page->leave("ended");
			++at;
			continue;
		}
		const auto most = !visit.person.empty()   ? limits.personTime
		                  : visit.visitor.empty() ? limits.waitingTime
		                                          : limits.visitorTime;
		at = quiet > most ? visits_.erase(at) : std::next(at);
	}
	constexpr std::chrono::seconds helloTime{10};
	for(auto at = arriving_.begin(); at != arriving_.end();) {
		if(now - at->second.since <= helloTime) {
			++at;
			continue;
		}
		*at->second.alive = false;
		farewells_.add(std::move(at->second.socket));
		at = arriving_.erase(at);
	}
}

} // namespace affresco::server
