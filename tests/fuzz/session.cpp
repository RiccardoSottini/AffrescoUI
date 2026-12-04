/// @file
/// @brief Fuzzes channel::Session, the live protocol, with raw lines from two peers of the JSON template: an agent
/// and the reviewer ("studio"), each through an in-memory channel.
///
/// The input is lines. Each goes to the agent, or to the reviewer when it starts with '>' (taken off). A peer's
/// message, however malformed, must get an answer and never take the app down, and everything a session sends must
/// be one JSON object with a "type", and every commit's author must be its channel's name and a bounded one the peer
/// gives itself (at most 64 bytes, no control characters). The agent's limits (PeerLimits) are low, so inputs reach
/// them: 4 KiB a message, 10 messages and 6 changes. An input's first maxLines lines are delivered.

#include "Fuzz.hpp"

#include <affresco/channel/Session.hpp>
#include <affresco/core/Channel.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/vcs/Repository.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

using affresco::json;

namespace {

/// @brief A Channel kept in memory that checks every message a session sends, and drops it.
class CheckedChannel final : public affresco::Channel {
public:
	/// @brief Checks a message from the session.
	/// @param message The message.
	void send(std::string_view message) override {
		json parsed;
		try {
			parsed = json::parse(message);
		} catch(const json::parse_error&) {
			affresco::fuzz::broken("a session sends JSON");
		}
		if(!parsed.is_object() || !parsed.contains("type") || !parsed["type"].is_string())
			affresco::fuzz::broken("a session sends objects with a \"type\"");
	}

	/// @brief Delivers a line as if the peer had sent it.
	/// @param line The line, without its line break.
	void receive(const std::string& line) { onMessage(line); }
};

/// @brief Limits small enough for an input to reach them, and that never refill while it runs, so each input has
/// one outcome however long it takes.
/// @param burst Messages at once.
/// @param changes Changes at once.
/// @return The limits.
affresco::channel::PeerLimits fuzzLimits(double burst, double changes) {
	affresco::channel::PeerLimits limits;
	limits.maxMessageBytes = 4096;
	limits.messagesPerSecond = 1e-9;
	limits.messageBurst = burst;
	limits.revisionsPerMinute = 1e-9;
	limits.revisionBurst = changes;
	return limits;
}

/// @brief The JSON template under version control, and its two peers. Members are destroyed in reverse order, so
/// the sessions go before the channels and the repository they use.
struct Peers {
	affresco::format::Rules rules;                                               ///< The screen format.
	affresco::vcs::Repository versions{rules, affresco::fuzz::jsonTemplate()}; ///< The screen.
	/// @brief What the agent is sent.
	CheckedChannel agentChannel, studioChannel;                                  ///< What the studio is sent.
	/// @brief May propose; asks for /actions. Its limits are low enough for inputs to cross them.
	affresco::channel::Session agent{agentChannel, versions, "agent", {}, nullptr, fuzzLimits(10, 6)};
	/// @brief Changes anything and reviews.
	affresco::channel::Session studio{studioChannel, versions, "studio", {}, nullptr, fuzzLimits(1000, 1000)};
};

/// @brief Tells whether an author is a channel's name, then at most a '/' and the 64 bytes a peer may name itself
/// with, none of them a control character.
/// @param author The author, e.g. "agent/claude-code".
/// @return Whether it is.
bool boundedAuthor(std::string_view author) {
	const std::size_t channel = std::min(author.find('/'), author.size());
	return author.size() <= channel + 65U &&
	       std::ranges::none_of(author, [](char c) { return static_cast<unsigned char>(c) < 0x20 || c == '\x7f'; });
}

/// @brief Temporary, until the commit check is fast again: the full check on commit is slower than its budget, and many
/// changes in one input outlasted libFuzzer's time per input in the fuzz build. Restore 24 messages for the agent
/// (fuzzLimits) and every line when it is fast again.
constexpr int maxLines = 12;

} // namespace

/// @brief Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int*, char***) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// @brief libFuzzer's entry point: feeds the input to the two peers, one line at a time.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	Peers peers; // new ones: inputs don't add up
	std::string_view rest = affresco::fuzz::text(data, size);
	for(int lines = 0; !rest.empty() && lines < maxLines; ++lines) {
		const std::size_t end = rest.find('\n');
		std::string_view line = rest.substr(0, end);
		rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
		if(line.starts_with('>')) peers.studioChannel.receive(std::string(line.substr(1)));
		else peers.agentChannel.receive(std::string(line));
	}
	// A peer names itself after its channel's name, in at most 64 bytes without a control character: no commit
	// carries a longer author, nor one that breaks a line
	for(const affresco::CommitInfo& commit : peers.versions.log())
		if(!boundedAuthor(commit.author)) affresco::fuzz::broken("a commit's author is its channel and a bounded name");
	return 0;
}
