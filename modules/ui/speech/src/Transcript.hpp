#pragma once

/// @file
/// speech::Transcript: the whole text of a session, from a recogniser that starts its text again after each pause.

#include <string>
#include <string_view>

namespace affresco::speech {

/// Gathers a recogniser's results into one text. An engine gives each utterance's text again and again as it grows, and
/// after a pause may start the next one from nothing, or go on with the whole: both read as one text here.
class Transcript {
public:
	/// Takes a result.
	/// @param text The engine's text now.
	/// @param ends Whether the engine says the utterance ends with it.
	void add(std::string_view text, bool ends);
	/// Keeps what was said so far: the next result starts from nothing.
	void next();
	/// The whole text.
	/// @return It.
	[[nodiscard]] std::string text() const;

private:
	std::string before_;  ///< The utterances that ended, joined by spaces.
	std::string current_; ///< The one going on.
	bool ended_ = false;  ///< The engine said it ended: another text than it, grown, is the next one.
};

/// Whether an error macOS's recogniser ends a task with only says that nobody spoke for a while, so the next task may
/// go on: any other one lasts, and is told.
/// @param domain The error's domain.
/// @param code Its code there.
/// @return true if it does.
[[nodiscard]] bool nobodySpoke(std::string_view domain, long code) noexcept;

/// Whether an error macOS's recogniser ends a task with says that Siri and Dictation are both off in the system's
/// settings: it recognises nothing until the person turns one on.
/// @param domain The error's domain.
/// @param code Its code there.
/// @return true if it does.
[[nodiscard]] bool dictationOff(std::string_view domain, long code) noexcept;

} // namespace affresco::speech
