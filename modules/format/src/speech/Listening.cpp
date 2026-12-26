/// @file
/// format::Listening: one listening at a time, its words written where the caret is, and what ends it.

#include "Listening.hpp"
#include "Engine.hpp"

#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

constexpr double tickMs = 250.0;   ///< How often a listening is looked at.
constexpr float loudLevel = 0.3f;  ///< A level that counts as something being said (speech::Handlers::level).
constexpr float levelStep = 0.05f; ///< The steps the level shows in, so a steady room updates nothing.

/// What the mark says in a language.
struct MarkText {
	std::string_view language; ///< The language, two letters.
	std::string_view text;     ///< The words.
};

/// The mark's words: the window's own, which no document changes.
constexpr std::array<MarkText, 3> markTexts{{
    {"en", "Microphone on · Esc to cancel"},
    {"es", "Micrófono activado · Esc para cancelar"},
    {"fr", "Micro activé · Échap pour annuler"},
}};

/// The mark's words for a locale.
/// @param locale The locale's tag.
/// @return The words; English for a language it doesn't speak.
std::string markText(std::string_view locale) {
	for(const MarkText& mark : markTexts)
		if(mark.language == locale.substr(0, 2)) return std::string(mark.text);
	return std::string(markTexts.front().text);
}

/// A character read from UTF-8.
struct Character {
	char32_t code = 0;    ///< The code point; 0 for bytes that are none.
	std::size_t size = 1; ///< How many bytes it takes.
};

/// The first character of a text, checked: an overlong form, a surrogate or a cut one is none.
/// @param text The text, not empty.
/// @return The character.
Character firstCharacter(std::string_view text) {
	const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(text[at]); };
	const unsigned char lead = byte(0);
	if(lead < 0x80U) return {lead, 1};
	const std::size_t size = lead >= 0xF0U ? 4 : lead >= 0xE0U ? 3 : 2;
	if(lead < 0xC2U || lead > 0xF4U || text.size() < size) return {};
	char32_t code = lead & (0xFFU >> (size + 1U));
	for(std::size_t at = 1; at < size; ++at) {
		if((byte(at) & 0xC0U) != 0x80U) return {};
		code = (code << 6U) | (byte(at) & 0x3FU);
	}
	constexpr std::array<char32_t, 5> smallest{0, 0, 0x80, 0x800, 0x10000};
	if(code < smallest.at(size) || (code >= 0xD800U && code <= 0xDFFFU) || code > 0x10FFFFU) return {};
	return {code, size};
}

/// Whether a character has no place in what a person says: a control, or one that turns the text's direction, which
/// could show other words than those there are.
/// @param code The character.
/// @return true if it is dropped.
bool unwelcome(char32_t code) {
	return code < 0x20U || (code >= 0x7FU && code <= 0x9FU) || code == 0x061CU || code == 0x200EU || code == 0x200FU ||
	       (code >= 0x202AU && code <= 0x202EU) || (code >= 0x2066U && code <= 0x2069U) || code == 0xFEFFU;
}

/// Words as they are written: an engine's text is checked like any input. Line breaks and tabs become spaces, runs of
/// spaces one, and what isn't UTF-8 or has no place in speech goes.
/// @param given The engine's text.
/// @return The words, at most Listening::maxWords bytes, with no space at either end.
std::string cleaned(std::string_view given) {
	std::string words;
	bool space = false;
	while(!given.empty()) {
		const Character character = firstCharacter(given);
		const std::string_view bytes = given.substr(0, character.size);
		given.remove_prefix(character.size);
		if(character.code == U' ' || character.code == U'\n' || character.code == U'\r' || character.code == U'\t') {
			space = !words.empty();
			continue;
		}
		if(unwelcome(character.code)) continue;
		if(words.size() + bytes.size() + 1 > Listening::maxWords) break;
		if(std::exchange(space, false)) words += ' ';
		words += bytes;
	}
	return words;
}

/// Whether a language is written without spaces between words.
/// @param language Its tag.
/// @return true for Chinese, Japanese, Thai, Lao, Khmer and Burmese.
bool withoutSpaces(std::string_view language) {
	constexpr std::array<std::string_view, 6> languages{"zh", "ja", "th", "lo", "km", "my"};
	return std::ranges::contains(languages, language.substr(0, 2));
}

/// Whether a text ends (or starts) where words need no space.
/// @param character The character beside the words.
/// @param open The characters that hold them without one.
/// @return true if it is a space or one of those.
bool holds(char character, std::string_view open) {
	return character == ' ' || character == '\n' || character == '\t' || open.contains(character);
}

/// The byte a caret is at in a text.
/// @param text The text, with "\n" between lines.
/// @param caret The caret, in lines and characters.
/// @return The offset, at most the text's size.
std::size_t offsetOf(std::string_view text, TextPosition caret) {
	std::size_t at = 0;
	for(std::size_t line = 0; line < caret.line; ++line) {
		const std::size_t end = text.find('\n', at);
		if(end == std::string_view::npos) return text.size();
		at = end + 1;
	}
	for(std::size_t column = 0; column < caret.column && at < text.size() && text[at] != '\n'; ++column)
		at += firstCharacter(text.substr(at)).size;
	return std::min(at, text.size());
}

/// The caret at a byte of a text.
/// @param text The text up to there.
/// @return The caret, in lines and characters.
TextPosition caretAfter(std::string_view text) {
	TextPosition caret{};
	while(!text.empty()) {
		const Character character = firstCharacter(text);
		if(character.code == U'\n') {
			++caret.line;
			caret.column = 0;
		} else ++caret.column;
		text.remove_prefix(character.size);
	}
	return caret;
}

} // namespace

/* What the step asks */

void Listening::setRecogniser(std::shared_ptr<speech::Recogniser> recogniser) {
	shutDown();
	recogniser_ = std::move(recogniser);
	variableChanged();
}

void Listening::start(ListenRequest request, Window& window) {
	request_ = std::move(request);
	place_.reset();
	words_.clear();
	level_ = 0.0f;
	heard_ = false;
	fieldSeen_ = false;
	fieldMissed_ = 0;
	held_ = HeldPlace::hold(engine_.versions.state(), request_.into);
	enter(Phase::Starting);
	if(!held_) {
		fail({"failed", "'" + request_.path + "' isn't a text the words can go to"});
		return;
	}
	written_ = current();
	if(!recogniser_) {
		fail({"none", "nothing here recognises speech"});
		return;
	}
	if(const std::optional<speech::Problem> problem = recogniser_->problem()) {
		fail(*problem);
		return;
	}
	request_.language = spokenLanguage();
	window_ = &window;
	mark_ = window.showListening(
	    {markText(engine_.document.strings().locale()), [this](ListeningEnd why) { windowEnded(why); }});
	if(mark_ == 0) { // no mark, no microphone
		fail({"failed", "the window can't show that the microphone is on"});
		return;
	}
	timer_ = engine_.scheduler.once(tickMs, [this] { tick(); });
	session_ = recogniser_->listen({request_.language}, handlers());
}

void Listening::stop() {
	if(phase_ == Phase::Starting) { // nothing was heard: there are no last words to wait for
		end(&ListenRequest::cancelled, json::object());
		return;
	}
	if(phase_ != Phase::On) return;
	level_ = 0.0f;
	enter(Phase::Finishing);
	if(session_) session_->stop();
}

std::string Listening::spokenLanguage() const {
	const std::string& asked = request_.language.empty() ? engine_.document.strings().locale() : request_.language;
	const std::string& own = engine_.document.hostLocale();
	return !asked.contains('-') && own.starts_with(asked + "-") ? own : asked;
}

void Listening::cancel() {
	if(!active()) return;
	if(place_ && target() && !changed()) put(place_->before + place_->after, place_->marked);
	end(&ListenRequest::cancelled, json::object());
}

void Listening::shutDown() noexcept {
	session_.reset();
	hideMark();
	if(timer_ != 0) engine_.scheduler.cancelOnce(std::exchange(timer_, 0));
	request_.outcome.reset(); // and the handlers, which hold the step's variables
	request_.done = request_.cancelled = request_.failed = nullptr;
	held_.reset();
	phase_ = Phase::Off;
}

json Listening::variable() const {
	constexpr std::array<const char*, 4> names{"off", "starting", "listening", "finishing"};
	json now = {{"state", names.at(static_cast<std::size_t>(phase_))},
	            {"level", std::round(static_cast<double>(level_) * 100.0) / 100.0},
	            {"into", active() ? json(request_.path) : json()},
	            {"available", true},
	            {"reason", nullptr},
	            {"message", nullptr}};
	const std::optional<speech::Problem> problem =
	    recogniser_ ? recogniser_->problem()
		            : std::optional<speech::Problem>({"none", "nothing here recognises speech"});
	if(problem) {
		now["available"] = false;
		now["reason"] = problem->code;
		now["message"] = problem->message;
	}
	return now;
}

/* What the session and the window tell */

speech::Handlers Listening::handlers() {
	speech::Handlers told;
	told.started = [this] {
		if(phase_ != Phase::Starting) return;
		enter(Phase::On);
		lastLoud_ = lastWords_ = since_;
		if(window_) window_->listeningLive(mark_);
	};
	told.partial = [this](const std::string& words) {
		if(phase_ == Phase::On || phase_ == Phase::Finishing) (void)write(words);
	};
	told.level = [this](float level) {
		if(phase_ != Phase::On || !std::isfinite(level)) return;
		if(level >= loudLevel) {
			heard_ = true;
			lastLoud_ = engine_.now();
		}
		const float shown = std::round(std::clamp(level, 0.0f, 1.0f) / levelStep) * levelStep;
		if(shown == level_) return;
		level_ = shown;
		variableChanged();
	};
	told.off = [this] {
		if(phase_ == Phase::Finishing) hideMark();
	};
	told.finished = [this](const std::string& words) {
		if(!active() || !write(words)) return;
		if(words_.empty()) fail({"nothing", "no words were heard"});
		else end(&ListenRequest::done, {{"result", words_}});
	};
	told.failed = [this](const speech::Problem& problem) {
		if(active()) fail(problem);
	};
	return told;
}

void Listening::windowEnded(ListeningEnd why) {
	if(why == ListeningEnd::Cancelled) cancel();
	else if(why == ListeningEnd::Closed) end(nullptr, json::object()); // no one is there to hear more
	else stop();
}

void Listening::tick() {
	timer_ = 0;
	if(!active() || endIfTaken() || endIfLate()) return;
	if(fieldGone() || (phase_ == Phase::On && overdue())) stop();
	if(active()) timer_ = engine_.scheduler.once(tickMs, [this] { tick(); });
}

bool Listening::endIfTaken() {
	if(target() && !changed()) return false;
	if(words_.empty()) end(&ListenRequest::cancelled, json::object()); // nothing was written
	else end(&ListenRequest::done, {{"result", words_}});
	return true;
}

bool Listening::endIfLate() {
	const double lasted = engine_.now() - since_;
	if(phase_ == Phase::Starting && lasted > startingSeconds) fail({"timeout", "the microphone didn't go on"});
	else if(phase_ == Phase::Finishing && mark_ != 0 && lasted > offSeconds)
		fail({"timeout", "the microphone didn't go off when asked, and was ended"}); // with the session
	else if(phase_ == Phase::Finishing && lasted > finishingSeconds) fail({"timeout", "the last words didn't come"});
	return !active();
}

bool Listening::fieldGone() {
	if(phase_ == Phase::Finishing) return false;
	if(editor()) {
		fieldSeen_ = true;
		fieldMissed_ = 0;
	} else if(fieldSeen_) ++fieldMissed_;
	return fieldMissed_ >= 2;
}

bool Listening::overdue() const {
	const double now = engine_.now();
	if(now - since_ >= maxSeconds) return true;
	if(words_.empty() ? now - since_ >= noWordsSeconds : now - lastWords_ >= sameWordsSeconds) return true;
	return now - std::max(lastLoud_, lastWords_) >= (heard_ ? quietSeconds : nothingSeconds);
}

/* The text */

bool Listening::write(const std::string& words) {
	if(endIfTaken()) return false;
	const std::string clean = cleaned(words);
	if(clean == words_) return true;
	TextEditor* const field = editor();
	if(!place_) { // the first words: they go where the caret is now
		const std::string text = current();
		const std::size_t at = field && field->text() == text ? offsetOf(text, field->caret()) : text.size();
		place_ = Place{text.substr(0, at), text.substr(at), marked()};
	}
	const bool spaced = !clean.empty() && !withoutSpaces(request_.language);
	std::string text = place_->before;
	if(spaced && !text.empty() && !holds(text.back(), "([{\"'/-")) text += ' ';
	text += clean;
	const std::string caretText = text;
	if(spaced && !place_->after.empty() && !holds(place_->after.front(), ")]}\"'/-.,;:!?")) text += ' ';
	text += place_->after;
	words_ = clean;
	heard_ = true;
	lastWords_ = engine_.now();
	put(text, (place_->before + place_->after).empty() ? MarkedParts{} : place_->marked);
	if(field && active()) { // the caret after the words, as if they were typed
		field->setText(text);
		field->selectRange(caretAfter(caretText), caretAfter(caretText));
	}
	return active();
}

std::optional<json::json_pointer> Listening::target() const {
	return held_ ? held_->now(engine_.versions.state()) : std::nullopt;
}

std::string Listening::current() const {
	const std::optional<json::json_pointer> into = target();
	const json* const value = into ? findInState(engine_.versions.state(), *into) : nullptr;
	return value && value->is_string() ? value->get<std::string>() : std::string();
}

MarkedParts Listening::marked() const {
	const std::optional<json::json_pointer> into = target();
	return into ? engine_.deviceWrites.marks().parts(into->to_string()) : MarkedParts{};
}

void Listening::put(const std::string& text, const MarkedParts& marked) {
	const std::optional<json::json_pointer> into = target();
	if(!into) return;
	try {
		statePlace(engine_.versions.state(), *into, request_.where + ".into") = text;
		written_ = text;
		MarkedReads around{.marks = &engine_.deviceWrites.marks()};
		around.note(marked);
		const DocumentContext::MarkedScope told(engine_.document, &around);
		engine_.document.markStateChanged(*into);
		engine_.reconciler.requestStateUpdate();
	} catch(const DocumentError& error) { // a revision took the place away
		fail({"failed", error.what()});
	}
}

TextEditor* Listening::editor() const {
	const std::optional<json::json_pointer> into = target();
	if(!into) return nullptr;
	TextEditor* first = nullptr;
	for(const auto& [panel, record] : engine_.reconciler.records()) {
		if(!record.bind || !panel->isShown()) continue;
		const auto* field = dynamic_cast<const TextEditor*>(panel);
		if(!field) continue;
		try {
			const auto context = engine_.document.context(*record.locals, json::object());
			if(statePointer(*record.bind, context, record.path + ".bind") != *into) continue;
		} catch(const DocumentError&) {
			continue; // bound to a setting, say
		}
		auto* const found = const_cast<TextEditor*>(field); // NOLINT(cppcoreguidelines-pro-type-const-cast): a panel
		                                                    // of the window's own tree, which the map keys as const
		if(record.focused) return found;
		if(!first) first = found;
	}
	return first;
}

/* How it ends */

void Listening::end(std::function<void()> ListenRequest::* handler, json vars) {
	const bool was = active();
	const ListenRequest request = std::exchange(request_, {});
	shutDown();
	level_ = 0.0f;
	variableChanged();
	if(!was || !handler || !(request.*handler)) return;
	request.outcome->vars = std::move(vars);
	// Never inside the session's or the window's own call
	engine_.scheduler.defer([run = request.*handler] { run(); });
}

void Listening::fail(const speech::Problem& problem) {
	const bool heard = active() && request_.failed != nullptr;
	if(!heard) engine_.report("AffrescoUI screen: listen: " + problem.message);
	end(&ListenRequest::failed, {{"error", {{"code", problem.code}, {"message", problem.message}}}});
}

void Listening::enter(Phase phase) {
	phase_ = phase;
	since_ = engine_.now();
	variableChanged();
}

void Listening::variableChanged() {
	engine_.document.markVariableChanged("listening");
	if(engine_.window) engine_.reconciler.requestStateUpdate();
}

void Listening::hideMark() noexcept {
	if(window_ && mark_ != 0) window_->hideListening(mark_);
	window_ = nullptr;
	mark_ = 0;
}

} // namespace affresco::format
