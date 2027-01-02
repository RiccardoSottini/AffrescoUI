#pragma once

/// @file
/// Plays a conformance file against a server, however it is reached.

#include "affresco/conform/Exchange.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace affresco::conform {

/// A request of an exchange, with its names filled in.
struct Asked {
	std::string who{};                            ///< Who sends it: `guest`; `nobody` isn't signed in.
	std::string method{};                         ///< `GET`.
	std::string path{};                           ///< `/api/menu?course=main`.
	std::map<std::string, std::string> headers{}; ///< Its headers.
	std::optional<json> body{};                   ///< Its body, if it has one.
	std::string stream{};                         ///< What the exchange calls the event stream it asks for, or "".
};

/// What a server answered.
struct Said {
	int status = 0;                               ///< The status.
	std::map<std::string, std::string> headers{}; ///< Its headers, by lower-case name.
	bool hasHeaders = true; ///< Whether they are known: else what a file says of them isn't looked at.
	json body = nullptr;    ///< Its body; a text if it isn't JSON.
};

/// An event of a stream.
struct Told {
	std::string event{}; ///< Its name.
	std::string id{};    ///< Its id.
	json data = nullptr; ///< What it says.
};

/// A way to a server. The live binding is played on a connection for each of whom a file speaks for, which their
/// `hello` opens.
class Way {
public:
	Way() = default;
	virtual ~Way() = default;
	Way(const Way&) = delete;
	Way& operator=(const Way&) = delete;
	Way(Way&&) = delete;
	Way& operator=(Way&&) = delete;

	/// Whether it can speak for somebody. @param who `guest`. @return true if so.
	[[nodiscard]] virtual bool speaksFor(const std::string& who) const = 0;
	/// Brings about something no message can, or knows that it is so. @param need What a file needs, in its words.
	/// @return Whether it is so now.
	virtual bool arrange(const std::string& need) = 0;
	/// Sends a request, and waits for its answer: for a stream, for its beginning. @param asked It. @return The answer.
	/// @throws std::runtime_error With a sentence, if there is none.
	virtual Said ask(const Asked& asked) = 0;
	/// Waits for the next event of a stream. @param stream What the exchange calls it. @return It, or std::nullopt if
	/// none comes.
	virtual std::optional<Told> next(const std::string& stream) = 0;
	/// Whether the live binding can be reached. @return false unless a way says otherwise.
	virtual bool live() { return false; }
	/// Sends a message of the live binding. A `hello` opens a connection, in place of the one that they had, and signs
	/// them in unless it says how itself. @param who `guest`. @param message It.
	/// @throws std::runtime_error With a sentence, if it can't be sent.
	virtual void say(const std::string& who, const json& message);
	/// Waits for the next message on somebody's connection. @param who They. @return It, or std::nullopt if none comes.
	virtual std::optional<json> hear(const std::string& who);
	/// Signs a decision on a change with somebody's own key. @param who They. @param decision `{"proposal", "decision",
	/// "saw", "words"}`. @return The signature; std::nullopt if there is no key of theirs, and then the file is
	/// skipped.
	virtual std::optional<std::string> sign(const std::string& who, const json& decision);
};

/// How a file went.
struct Played {
	/// Whether the server did as it says.
	enum class How : std::uint8_t {
		Kept,   ///< It did.
		Broken, ///< It didn't.
		Skipped ///< The file can't be played here.
	};
	How how = How::Kept;  ///< See How.
	std::size_t line = 0; ///< Where it stopped.
	std::string why{};    ///< What was wrong, or what is missing.
};

/// Plays a file. @param exchange It. @param way The way to the server. @param names Starts the names it uses.
/// @return How it went.
[[nodiscard]] Played play(const Exchange& exchange, Way& way, Names names);

} // namespace affresco::conform
