/// @file
/// Plays conformance files (Player.hpp).

#include "affresco/conform/Player.hpp"

#include <stdexcept>
#include <utility>

namespace affresco::conform {

namespace {

using How = Played::How; ///< How a file went.

/// Plays one file.
class Player {
public:
	/// Starts. @param way The way to the server. @param names The values.
	Player(Way& way, Names names) : way_(way), names_(std::move(names)) {}

	/// Plays a line. @param line It. @return What stops the file there, or std::nullopt.
	std::optional<Played> line(const Line& line) {
		switch(line.kind) {
		case LineKind::Note:
			return std::nullopt;
		case LineKind::Needs:
			return needs(line);
		case LineKind::Request:
			return request(line);
		case LineKind::Answer:
			return answer(line);
		case LineKind::Event:
			return event(line);
		case LineKind::Live:
			return way_.live() ? live(line) : skipped(line, "the live binding isn't played here");
		}
		return std::nullopt;
	}

private:
	/// The file can't be played. @param line Where. @param why What is missing. @return That.
	static Played skipped(const Line& line, std::string why) {
		return {.how = How::Skipped, .line = line.number, .why = std::move(why)};
	}
	/// The server did otherwise. @param line Where. @param why What it did. @return That.
	static Played broken(const Line& line, std::string why) {
		return {.how = How::Broken, .line = line.number, .why = std::move(why)};
	}
	/// Sees that something is so. @param line The line. @return What stops the file, or std::nullopt.
	std::optional<Played> needs(const Line& line) {
		const auto need = line.message["needs"].get<std::string>();
		if(way_.arrange(need)) return std::nullopt;
		return skipped(line, "it needs " + need);
	}
	/// Sends a request. @param line The line. @return What stops the file, or std::nullopt.
	std::optional<Played> request(const Line& line) {
		const json& message = line.message;
		Asked asked;
		asked.who = message["from"].get<std::string>();
		if(asked.who != "nobody" && !way_.speaksFor(asked.who))
			return skipped(line, "nobody is signed in as " + asked.who);
		for(std::size_t left = message.value("times", std::size_t{1}); left > 0; --left) {
			asked.method = message["method"].get<std::string>();
			asked.path = names_.filled(message["path"]).get<std::string>();
			const json headers = message.value("headers", json::object());
			for(const auto& [name, value] : headers.items()) {
				const json filled = names_.filled(value);
				asked.headers[name] = filled.is_string() ? filled.get<std::string>() : filled.dump();
			}
			if(message.contains("body")) asked.body = names_.filled(message["body"]);
			asked.stream = message.value("stream", "");
			said_ = way_.ask(asked);
		}
		return std::nullopt;
	}
	/// Compares an answer. @param line The line. @return What stops the file, or std::nullopt.
	std::optional<Played> answer(const Line& line) {
		const std::optional<Said> last = std::exchange(said_, std::nullopt);
		if(!last) return broken(line, "nothing was asked");
		const Said& said = *last;
		const json& message = line.message;
		if(message["status"] != said.status)
			return broken(line, "the status must be " + message["status"].dump() + ", and was " +
			                        std::to_string(said.status) + ": " + said.body.dump().substr(0, 300));
		if(said.hasHeaders) {
			if(auto what = names_.differs(message.value("headers", json::object()), said.headers, "headers"))
				return broken(line, std::move(*what));
		}
		if(!message.contains("body")) return std::nullopt;
		if(auto what = names_.differs(message["body"], said.body, "body")) return broken(line, std::move(*what));
		return std::nullopt;
	}
	/// Compares a stream's next event. @param line The line. @return What stops the file, or std::nullopt.
	std::optional<Played> event(const Line& line) {
		const json& message = line.message;
		const std::optional<Told> told = way_.next(message["stream"].get<std::string>());
		if(!told) return broken(line, "no event came");
		const json whole = {{"event", told->event}, {"id", told->id}, {"data", told->data}};
		json expected = {{"event", message["event"]}};
		for(const char* key : {"id", "data"})
			if(message.contains(key)) expected[key] = message[key];
		if(auto what = names_.differs(expected, whole, "event")) return broken(line, std::move(*what));
		return std::nullopt;
	}

	/// Sends a message of the live binding, or compares the next one. @param line The line.
	/// @return What stops the file, or std::nullopt.
	std::optional<Played> live(const Line& line) {
		json message = line.message;
		const auto from = message["from"].get<std::string>();
		const std::string to = message.value("to", speaker_);
		message.erase("from");
		message.erase("to");
		if(from != "server") {
			if(from != "nobody" && !way_.speaksFor(from)) return skipped(line, "nobody is signed in as " + from);
			speaker_ = from;
			message = names_.filled(message);
			if(const auto signature = message.find("signature");
			   signature != message.end() && signature->is_object() && signature->contains("signed")) {
				const std::optional<std::string> made = way_.sign(from, (*signature)["signed"]);
				if(!made) return skipped(line, "nothing signs for " + from);
				*signature = *made;
			}
			way_.say(from, message);
			return std::nullopt;
		}
		const std::optional<json> heard = way_.hear(to);
		if(!heard) return broken(line, "no message came to " + to);
		if(auto what = names_.differs(message, *heard, "message"))
			return broken(line, std::move(*what) + ", in " + heard->dump().substr(0, 300));
		return std::nullopt;
	}

	Way& way_;                 ///< The way to the server.
	Names names_;              ///< The values.
	std::optional<Said> said_; ///< The answer that no line has looked at yet.
	std::string speaker_;      ///< Who last sent a message of the live binding.
};

} // namespace

void Way::say(const std::string& who, const json& /*message*/) {
	throw std::runtime_error(who + " has no connection here");
}

std::optional<json> Way::hear(const std::string& /*who*/) { return std::nullopt; }

std::optional<std::string> Way::sign(const std::string& /*who*/, const json& /*decision*/) { return std::nullopt; }

Played play(const Exchange& exchange, Way& way, Names names) {
	Player player(way, std::move(names));
	for(const Line& line : exchange.lines) {
		try {
			if(auto stopped = player.line(line)) return *stopped;
		} catch(const std::exception& error) {
			return {.how = How::Broken, .line = line.number, .why = error.what()};
		}
	}
	return {};
}

} // namespace affresco::conform
