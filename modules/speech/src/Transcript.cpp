/// @file
/// speech::Transcript: which results go on with an utterance, and which start the next one.

#include "Transcript.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace affresco::speech {

namespace {

/// How many bytes two texts start with in common, in any case of ASCII letters.
/// @param a A text.
/// @param b Another.
/// @return The count.
std::size_t commonStart(std::string_view a, std::string_view b) {
	const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
	const auto ends = std::ranges::mismatch(a, b, {}, lower, lower);
	return static_cast<std::size_t>(std::distance(a.begin(), ends.in1));
}

} // namespace

void Transcript::add(std::string_view text, bool ends) {
	if(text.empty()) return; // the last result of some engines
	const std::size_t common = commonStart(current_, text);
	// The next utterance shares no start with one that ended; without that word of the engine, only a text both much
	// shorter and different is one, as an engine may take back its first word as it hears more
	const bool another = ended_ ? common * 2 < std::min(current_.size(), text.size())
	                            : text.size() * 2 < current_.size() && common * 2 < text.size();
	if(another) next();
	current_ = text;
	ended_ = ends;
}

void Transcript::next() {
	if(!current_.empty() && !before_.empty()) before_ += ' ';
	before_ += current_;
	current_.clear();
	ended_ = false;
}

std::string Transcript::text() const {
	if(before_.empty() || current_.empty()) return before_ + current_;
	return before_ + ' ' + current_;
}

bool nobodySpoke(std::string_view domain, long code) noexcept {
	constexpr long noSpeechDetected = 1110; // "No speech detected"
	return domain == "kAFAssistantErrorDomain" && code == noSpeechDetected;
}

bool dictationOff(std::string_view domain, long code) noexcept {
	constexpr long disabled = 201; // "Siri and Dictation are disabled"
	return domain == "kLSRErrorDomain" && code == disabled;
}

} // namespace affresco::speech
