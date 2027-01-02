#pragma once

/// @file
/// affresco::speech::Recogniser: turns what the person says into text, whatever does it. The format module's
/// `listen` step uses one without knowing which: the system's own recogniser, a local server, or a test's.
///
/// The interface carries text and a level, never audio: what an engine heard stays inside it. An engine recognises on
/// the person's own computer, keeps no audio once the session ends, and says so in problem() when it can't.

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace affresco::speech {

/// Why nothing can be recognised, or why a session failed.
struct Problem {
	/// What went wrong, for code: `none` (this build or system has no engine), `setup` (one can be set up, and isn't),
	/// `permission` (the person or the system refused the microphone or recognition), `language` (not recognised on
	/// this computer), `dictation` (macOS recognises nothing while its Dictation is off), `device` (no microphone, or
	/// it stopped), `failed` (the engine did), or `timeout`.
	std::string code;
	std::string message; ///< The same for people, in English.
};

/// What a session is asked to recognise.
struct Request {
	std::string language; ///< The language spoken, as a BCP 47 tag ("en", "fr-CA"); empty for the engine's own choice.
};

/// What a session tells its caller, each on the main thread, never inside Recogniser::listen() or
/// Session::stop().
///
/// At most one of finished and failed is called, once, and nothing after it: the microphone is off by then. A handler
/// may destroy the session.
struct Handlers {
	std::function<void()> started; ///< The microphone is on: called once, before any other but failed.
	/// The whole text heard so far, replacing the one before: earlier words may change as more is heard.
	std::function<void(const std::string& text)> partial;
	/// The microphone is off, once the session was stopped: called as soon as it is, before the words that remain. A
	/// caller destroys a session that doesn't say so within about a second.
	std::function<void()> off;
	std::function<void(const std::string& text)> finished; ///< The final text, once the session was stopped or ended.
	/// How loud the microphone is now, from 0 (silence) to 1: under 0.3 for a quiet room, about 0.5 and more for
	/// speech.
	std::function<void(float level)> level;
	std::function<void(const Problem& problem)> failed; ///< The session ended for this; what partial gave stands.
};

/// A session under way. Destroying it cancels it: the microphone goes off at once, the audio is forgotten and no
/// handler runs any more. Main thread only.
class Session {
public:
	/// Makes one.
	Session() = default;
	virtual ~Session() = default;
	Session(const Session&) = delete;
	Session(Session&&) = delete;
	Session& operator=(const Session&) = delete;
	Session& operator=(Session&&) = delete;

	/// Turns the microphone off and asks for the text of what was heard: Handlers::off, then finished (or failed)
	/// follow.
	/// Calling it again changes nothing.
	virtual void stop() = 0;
};

/// Something that recognises speech on the person's own computer. Main thread only.
class Recogniser {
public:
	/// Makes one.
	Recogniser() = default;
	virtual ~Recogniser() = default;
	Recogniser(const Recogniser&) = delete;
	Recogniser(Recogniser&&) = delete;
	Recogniser& operator=(const Recogniser&) = delete;
	Recogniser& operator=(Recogniser&&) = delete;

	/// Why a session couldn't start now, as far as can be told without asking the person or opening the microphone. It
	/// is cheap: a screen may ask it whenever it draws.
	/// @return The problem, or nullopt if one may start.
	[[nodiscard]] virtual std::optional<Problem> problem() const = 0;
	/// Turns the microphone on and starts recognising; the system may ask the person first. One session at a time: a
	/// caller ends the one before.
	/// @param request What to recognise.
	/// @param handlers What hears it.
	/// @return The session, never nullptr: what goes wrong comes to Handlers::failed.
	[[nodiscard]] virtual std::unique_ptr<Session> listen(Request request, Handlers handlers) = 0;
};

} // namespace affresco::speech
