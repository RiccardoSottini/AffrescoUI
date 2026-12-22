#pragma once

/// @file
/// format::Asks: the requests a screen's own person sends its agents ("ask" steps), and their replies.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

struct Engine;

/// The requests the screen sent to the peers connected to it, each with its replies and the proposals its
/// replier made since: the "requests" variable.
///
/// A request goes out after the event (Runtime::onAsk), from the author "user"; a reply comes back through
/// Runtime::receiveReply() and runs the action "ask:reply". A reply is never an approval: while its action runs, the
/// steps that decide for the person (accept, reject, restore, revert, undo) are refused (deciding()). Invariants: at
/// most maxRequests requests (the oldest finished one goes first), maxReplies replies each, texts at most maxText
/// bytes. Callers: the "ask" step, Runtime::receiveReply(), the "requests" variable, the review steps. Main thread
/// only.
class Asks {
public:
	static constexpr std::size_t maxRequests = 64;          ///< Requests kept; the oldest finished one goes first.
	static constexpr std::size_t maxReplies = 256;          ///< Replies kept per request; the oldest goes first.
	static constexpr std::size_t maxAsk = 16384;            ///< The longest request, in bytes.
	static constexpr std::size_t maxOptions = 8192;         ///< The most bytes of a request's options, as JSON.
	static constexpr std::size_t maxText = 65536;           ///< A reply's text and error are cut to this many bytes.
	static constexpr std::size_t maxFrom = 256;             ///< A replier's name is cut to this many bytes.
	static constexpr std::size_t maxSketches = 8;           ///< Requests whose drawing is kept, the newest.
	static constexpr std::string_view action = "ask:reply"; ///< The action a reply runs, if the screen has it.

	/// A ledger for an engine.
	/// @param engine The runtime; outlives this object.
	explicit Asks(Engine& engine) : engine_(engine) {}

	Asks(const Asks&) = delete;
	Asks& operator=(const Asks&) = delete;
	Asks(Asks&&) = delete;
	Asks& operator=(Asks&&) = delete;
	~Asks() = default;

	/// Records a request and sends it to the peers after the event (Runtime::onAsk).
	/// @param text What the person asks.
	/// @param where The step, for errors.
	/// @param options What the agents are told with it (`options`: e.g. the model to use), an object or null.
	/// @param attachments What the person attached for it: the attachments' metadata (VersionControl::attachment()),
	/// sent as the request's "attachments"; never their bytes.
	/// @param picks What the person pointed at or drew for it: the engine's pick records (Picks), sent as the request's
	/// "picks", a drawing's without its ink. The drawing, with its ink, is kept for the landed check (receive()) while
	/// the request is one of the newest maxSketches that had one.
	/// @return The request's id, unique across runs ("ask-<milliseconds>-<n>").
	/// @throws DocumentError If the text is empty or longer than maxAsk, the options aren't an object of at most
	/// maxOptions bytes, or the picks hold more than one drawing.
	std::string send(const std::string& text, const std::string& where, const json& options = json(),
	                 const json& attachments = json::array(), const json& picks = json::array());

	/// Cancels a request still in progress ("sent" or "working"): it becomes "cancelled", the peers are told
	/// after the event (`{"type": "cancel", "request", "from": "user", "source": "screen"}`), and its later replies
	/// are dropped.
	/// @param id The request.
	/// @return Whether it was one of the screen's requests in progress.
	bool cancel(const std::string& id);

	/// Takes a reply to one of the screen's requests: records it, finds the proposals its replier made since
	/// the request, and runs "ask:reply" with `{"request", "from", "text", "done", "error", "proposals", "time"}`, and
	/// `"drawn": {"<proposal id>": {"inside", "outside"}}` (landed()) if the request carried a drawing still kept.
	/// @param reply `{"request": id, "from"?, "text"?, "done"? (true), "error"?}`; fields of the wrong type are
	/// ignored. One not done, with no text and no error, only marks the request "working".
	/// @return false if it answers no request of the screen's (it is for another peer). A reply to a cancelled request
	/// is the screen's, and dropped.
	bool receive(const json& reply);

	/// The requests, oldest first: `[{"id", "text", "time", "state", "replies", "proposals"}]`. "state" is
	/// "sent", "working" (a reply that isn't done), "answered", "failed" or "cancelled"; times are milliseconds since
	/// 1970.
	/// @return The "requests" variable.
	[[nodiscard]] json list() const;

	/// The drawing a request carried, with its ink, for the proposals made in reply to it.
	/// @param proposal A proposal's id.
	/// @return The newest kept drawing of a request the proposal was reported for, or std::nullopt.
	[[nodiscard]] std::optional<json> sketchFor(int proposal) const;

	/// A drawing a request carried, with its ink, by the id the picks table gave it.
	/// @param id The drawing's id ("pick-3").
	/// @return It, or std::nullopt if no kept request carried it.
	[[nodiscard]] std::optional<json> sketch(std::string_view id) const;

	/// Whether a reply's action is running: the steps that decide for the person are refused.
	/// @return It.
	[[nodiscard]] bool deciding() const noexcept { return replying_; }

private:
	/// A request and what came back.
	struct Request {
		std::string id;                      ///< Its id.
		std::string text;                    ///< What the person asked.
		std::int64_t time = 0;               ///< When, in milliseconds since 1970.
		std::string state = "sent";          ///< See list().
		json replies = json::array();        ///< `[{"from", "text", "time", "done", "error"?}]`, oldest first.
		json proposals = json::array();      ///< The ids of the proposals its repliers made since.
		std::map<int, std::string> heads;    ///< The open proposals when it was sent: id to head.
		std::map<int, std::string> reported; ///< The proposals reported for it: id to the head reported.
		json sketch = nullptr;               ///< The drawing it carried, with its ink, while kept; else null.
	};

	/// Where a request's proposals landed against the drawing it carried (landed()).
	/// @param request The request; its sketch is a drawing.
	/// @param proposals The proposals' ids.
	/// @return `{"<id>": {"inside", "outside"}}`.
	json drawnFor(const Request& request, const json& proposals) const;

	/// Keeps the drawing of the newest maxSketches requests that carried one; the older ones' go.
	void forgetOldSketches();

	/// Finds the proposals a replier opened or pushed to since a request, not reported for it yet.
	/// @param request The request.
	/// @param from The replier: proposals by an author of the same channel count (the part before '/').
	/// @return Their ids.
	json newProposals(Request& request, std::string_view from) const;

	/// Makes room for one more request: drops the oldest finished one, or the oldest.
	void makeRoom();

	/// Sends a message to the peers after the event (Runtime::onAsk), or at once without a window.
	/// @param message The message.
	void relay(json message);

	Engine& engine_;               ///< The runtime.
	std::deque<Request> requests_; ///< See list().
	std::uint64_t sent_ = 0;       ///< Requests sent in this run, for their ids.
	bool replying_ = false;        ///< See deciding().
};

} // namespace affresco::format
