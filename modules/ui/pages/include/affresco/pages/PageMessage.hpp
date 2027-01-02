#pragma once

/// @file
/// What a page's script says to its server (web/live.js), read with bounds. Pure functions, fuzzed
/// (tests/fuzz/web_request.cpp): anyone who can open the page can send anything.
///
/// A message is a letter and what follows it:
/// - `h {"session", "language", "got", "early", "width", "height", "scale", "dark", "touch", "contrast"}`: the page is
/// here, first;
/// - `d {"width", "height", "scale", "dark", "touch", "contrast"}`: what it is seen on changed;
/// - `i12 {...}`: what the person did, the 12th thing in this page, as html::decodeInput() reads it;
/// - `g7`: the page shows the server's 7th message;
/// - `l`: the page couldn't apply a message: it asks for everything again;
/// - `e+`, `e-`, `e:...`: the engine that loads behind the page begins its connection, ends it, or says something
/// (PageEngine.hpp);
/// - `s`: the engine shows the app: hand it what the person is in the middle of;
/// - `b`: the page shows the app itself again.

#include "affresco/pages/AppSession.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::pages {

/// What a page says first.
struct PageHello {
	std::string session{};   ///< The session it shows, or the name of the page made for everybody it shows.
	std::string language{};  ///< The language of the page.
	std::uint64_t got = 0;   ///< The last message of the server's it applied; 0 for none.
	std::uint64_t early = 0; ///< The last thing the person did before the first message came.
	Display display{};       ///< What it is seen on.
};

/// A message of a page.
struct PageMessage {
	/// What it is.
	enum class Kind : std::uint8_t {
		Hello,   ///< See PageHello.
		Display, ///< The page is seen on something else now.
		Input,   ///< The person did something.
		Got,     ///< The page applied a message.
		Lost,    ///< It couldn't.
		Engine,  ///< The engine behind the page says something.
		Switch,  ///< The engine can take the page over.
		Back     ///< It doesn't: the page goes on.
	};

	Kind kind = Kind::Lost;   ///< What it is.
	PageHello hello{};        ///< Hello; its display is also Display's.
	std::uint64_t number = 0; ///< Input's, from 1, and Got's.
	html::Input input{};      ///< Input's.
	std::string engine{};     ///< Engine's: the whole of it.
};

/// The message that ends a page's session.
/// @param why Why, for the page's script: "ended", "busy".
/// @return It.
[[nodiscard]] std::string endMessage(std::string_view why);

/// Reads a message.
/// @param text It.
/// @return What it says; std::nullopt when it isn't one.
[[nodiscard]] std::optional<PageMessage> readPageMessage(std::string_view text);

} // namespace affresco::pages
