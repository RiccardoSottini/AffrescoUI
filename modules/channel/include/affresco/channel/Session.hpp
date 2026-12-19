#pragma once

/// @file
/// channel::Session: the live-document protocol over a Channel.

#include "affresco/channel/Limits.hpp"
#include "affresco/core/Channel.hpp"
#include "affresco/core/Commands.hpp"
#include "affresco/core/Json.hpp"
#include "affresco/core/ScreenImages.hpp"
#include "affresco/core/Signal.hpp"
#include "affresco/core/VersionControl.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::channel {

/// The live-document protocol (SCREEN_FORMAT.md, "Live screens") over a Channel.
///
/// The peer on the other end reads the document and its history, sends revisions and, if the document lets it
/// review, decides on proposals, sets the mode and revokes grants. It is told about every commit and every change
/// to the proposals.
/// Everything it sends is authored by `author` (followed by the name it gives itself): a channel can't claim to be
/// someone it isn't. "request" and "reply" messages are not interpreted: they come out of onRelay, stamped with
/// "from", for whoever connects peers to each other. The peer is held to PeerLimits: the size of a message, and how
/// many messages and changes it sends in a given time.
class Session {
public:
	/// Starts the protocol and sends "hello".
	/// @param channel The transport; must outlive the session.
	/// @param versions The document; must outlive the session.
	/// @param author The name the document's permissions know this peer by.
	/// @param catalog What the format offers, for "getCatalog" (may be empty: answered with an empty catalog).
	/// @param images Draws pictures of the screen, for "render" (may be nullptr: such a host has no pictures); must
	/// outlive the session.
	/// @param limits What the peer may send (see PeerLimits for the defaults).
	Session(Channel& channel, VersionControl& versions, std::string author, std::function<json()> catalog = {},
	        ScreenImages* images = nullptr, const PeerLimits& limits = {});
	~Session();

	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	/// Sends a message to the peer, as one line of JSON.
	/// @param message One protocol message. Bytes in its strings that aren't UTF-8 are sent as U+FFFD.
	void send(const json& message);
	/// Sends a message already written by lineOf(): the same bytes as send() of that message, so a message
	/// for many peers is written once.
	/// @param line The message, as lineOf() wrote it.
	void sendText(std::string_view line);
	/// Writes a message as send() sends it: one line of JSON, bytes that aren't UTF-8 written as U+FFFD.
	/// @param message One protocol message.
	/// @return The line, without a line break.
	[[nodiscard]] static std::string lineOf(const json& message);
	/// The name this peer is authored as.
	[[nodiscard]] const std::string& author() const noexcept { return author_; }
	/// The usage summaries (VERSION_CONTROL.md, "Usage"): given whether to clear them first, the summary, or
	/// std::nullopt while they are off.
	using UsageSummary = std::function<std::optional<json>(bool clear)>;
	/// Answers "getUsage" and "clearUsage" from a reviewer (by default they are off).
	/// @param summary The summaries; must not outlive what it reads.
	void setUsage(UsageSummary summary) { usage_ = std::move(summary); }

	/// Answers "fileChanges": a change file by file, which only the host can tell (by default it is off).
	/// @param changes Gives the change the message asks for; may throw DocumentError; must not outlive what it reads.
	void setFileChanges(std::function<json(const json& request)> changes) { fileChanges_ = std::move(changes); }
	/// Answers "getPicks": the elements the person pointed at and has not sent or removed, oldest first (by
	/// default it is off).
	/// @param picks Gives the list of pick records; must not outlive what it reads.
	void setPicks(std::function<json()> picks) { picks_ = std::move(picks); }
	/// Answers "getSource": where a node is written (by default it is off).
	/// @param source Gives the source of the node at `at` ("#id", a JSON Pointer or a definition's address); throws
	/// DocumentError if nothing is there; must not outlive what it reads.
	void setSource(std::function<json(const std::string& at)> source) { source_ = std::move(source); }
	/// Adds "collections" to "getDocument": what each list of the screen holds, by the shapes the host infers (by
	/// default it is off). An empty list isn't said, and a reader whose reads are limited never gets it.
	/// @param collections Gives the list; must not outlive what it reads.
	void setCollections(std::function<json()> collections) { collections_ = std::move(collections); }
	/// Adds "form" to "getDocument": the form the window's size picks, the person's pin aside, as in the pictures
	/// (SCREEN_FORMAT.md, "Forms"); "full" for the root. Not said when empty (a screen without forms).
	/// @param form Gives its name; must not outlive what it reads.
	void setForm(std::function<std::string()> form) { form_ = std::move(form); }

	/// Answers the command messages (getCommands, runCommand, undoRun, withdrawRun, allowRun, denyRun, revokeRun) and
	/// adds the runs to "review" and "getDocument" (by default they are off: "this host runs no commands").
	/// @param commands The screen's commands (outlive the session, or are replaced first), or nullptr.
	void setCommands(CommandService* commands);

	Signal<const json&> onRelay; ///< A "request" or "reply" for other peers, with "from" set.

private:
	/// A message from the peer being handled.
	struct Incoming {
		const json& message; ///< The message, a JSON object.
		std::string type;    ///< Its "type" ("" if it has none, or one that isn't a string).
		json id;             ///< Its "id", echoed in the answer (null if none).
		std::string author;  ///< Who it is authored as (see authorOf()).
		/// The message itself, which handleChange() may move from, so a revision isn't copied: once it has,
		/// nothing reads `message` again. nullptr when the message isn't the session's own to move.
		json* owned = nullptr;
	};

	/// Handles one message from the peer; malformed or refused ones get an "error" or "rejected" answer.
	/// @param line The message.
	void handle(const std::string& line);
	/// Passes a message handle() read to its group, or relays it; an unknown type gets an "error".
	/// @param in The message.
	/// @throws DocumentError, json::exception If it is malformed or refused (handle() answers "rejected").
	void dispatch(const Incoming& in);
	/// Holds a message to the peer's limits before it is parsed: one over the message rate or the size gets an
	/// "error" (without an "id": it isn't read), and costs the app no more.
	/// @param line The message.
	/// @return Whether to handle it.
	bool admit(const std::string& line);
	/// Notes that the peer went over a limit: logged once, until a message is admitted again.
	/// @param what The limit, e.g. "too many messages: at most 100 a second".
	void overLimit(const std::string& what);
	/// Parses a line from the peer, answering "error" if it isn't a JSON object.
	/// @param line The line.
	/// @return The message, or std::nullopt.
	std::optional<json> read(const std::string& line);
	/// The author a message is recorded under: this channel's, plus the name the peer gives itself after '/'.
	/// @param message The message.
	/// @return E.g. "agent" or "agent/claude-code".
	[[nodiscard]] std::string authorOf(const json& message) const;
	/// Answers a change: "applied", "proposed" or "rejected".
	/// @param in The message.
	/// @param result What happened to it.
	void reply(const Incoming& in, const RevisionResult& result);
	/// Handles revision, restore, revert and undo.
	/// @param in The message.
	/// @return false if it is none of these.
	/// @throws DocumentError If it is malformed.
	bool handleChange(const Incoming& in);
	/// Handles accept, reject, preview, endPreview, setMode and revoke (reviewers only).
	/// @param in The message.
	/// @return false if it is none of these.
	/// @throws DocumentError If it is malformed.
	bool handleReview(const Incoming& in);
	/// Carries out a reviewer's decision (handleReview(), once the peer may review).
	/// @param in The message: accept, reject, preview, endPreview, setMode or revoke.
	/// @return Why it was refused, or std::nullopt.
	/// @throws DocumentError If it is malformed.
	std::optional<std::string> decide(const Incoming& in);
	/// Turns the host's inspector on or off (handleReview(), once the peer may review).
	/// @param in The message: `{"type": "inspect", "on": bool}`.
	/// @return Why it was refused, or std::nullopt.
	/// @throws DocumentError If it is malformed.
	std::optional<std::string> inspect(const Incoming& in);
	/// The "proposal" a review message names.
	/// @param in The message.
	/// @return The proposal's id.
	/// @throws DocumentError If it has none, or it isn't a whole number.
	static int proposalOf(const Incoming& in);
	/// Handles getDocument, getCatalog, getHistory, diff, exportChanges and render.
	/// @param in The message.
	/// @return false if it is none of these.
	/// @throws DocumentError If it is malformed.
	bool handleQuery(const Incoming& in);
	/// Answers getDocument: the document as this author may read it, the review state, and the runs.
	/// @param in The message.
	void sendDocument(const Incoming& in);
	/// Answers "render" with a picture of the screen: `{"type": "image", "format": "png", "data": base64, ...}`.
	/// @param in The message: `proposal` (optional) and `scale` (1 by default, at most ScreenImages::maxScale).
	/// @throws DocumentError If it is malformed, over the rate of pictures, or the picture can't be drawn.
	void sendImage(const Incoming& in);
	/// Answers "getEvidence" with what a proposal does, gathered by the host (VERSION_CONTROL.md, "Evidence"):
	/// `{"type": "evidence", "proposal", "evidence": {"before", "after", "region", "behaviour", "scenarios"}}`.
	/// @param in The message: `proposal`, and `scale` as for render.
	/// @throws DocumentError If it is malformed, over the rate of pictures, or the evidence can't be gathered.
	void sendEvidence(const Incoming& in);
	/// Handles blame: `{"type": "blame", "target": "#board"}` gives the commit on main that last changed it.
	/// @param in The message.
	/// @return false if it isn't one.
	/// @throws DocumentError If it is malformed, or the target isn't there.
	bool handleBlame(const Incoming& in);
	/// Handles getPicks and getSource (Picks.cpp), reads the host answers through setPicks() and setSource().
	/// @param in The message.
	/// @return false if it is neither.
	/// @throws DocumentError If it is malformed, the host keeps no answer, or the node isn't there.
	bool handlePickRead(const Incoming& in);
	/// Handles convert (Convert.cpp): `{"type": "convert", "notation": "lisp", "text": "..."}` answers
	/// `{"type": "converted", "value": ...}`, and with `value` instead of `text`, the value's `text` in the notation.
	/// @param in The message.
	/// @return false if it isn't one.
	/// @throws DocumentError If it is malformed, or the text isn't a value in the notation (a NotationError, with the
	/// line and column).
	bool handleConvert(const Incoming& in);
	/// Handles getCommands, runCommand, undoRun, withdrawRun, allowRun, denyRun and revokeRun (SessionCommands.cpp).
	/// @param in The message.
	/// @return false if it is none of these.
	/// @throws DocumentError If it is refused.
	bool handleCommands(const Incoming& in);
	/// The "review" message: proposals, preview, mode and grants; and the runs, with commands (setCommands()).
	[[nodiscard]] json reviewState() const;
	/// The "review" message, for a caller that already read the peer's view and the head.
	/// @param limited Whether the peer's reads are limited (VersionControl::readable()).
	/// @param revision Main's head revision.
	/// @return The message.
	[[nodiscard]] json reviewState(bool limited, int revision) const;
	/// A commit's details as a peer may read them: one whose data rules limit its reads never gets the steps it
	/// ran (`run`) nor what it undid (`undo`), which can quote values those rules hide.
	/// @param commit The commit.
	/// @param limited Whether the peer's reads are limited.
	/// @return toJson(commit), without `run` and `undo` when @p limited.
	[[nodiscard]] static json commitFor(const CommitInfo& commit, bool limited);
	/// The newest commits on main a "getHistory" asks for (like `git log -n`), oldest first, as this peer may
	/// read them (commitFor()).
	/// @param message The message: its "limit", or all without one.
	/// @return The entries.
	[[nodiscard]] json historyOf(const json& message) const;
	/// Adds what a program's document is written as to a message that carries the document, as `source`: its
	/// `document` is what it builds, with its definitions. A reader whose reads are limited gets only the masked
	/// document.
	/// @param message The message.
	/// @param limited Whether the peer's reads are limited.
	void addSource(json& message, bool limited) const;

	Channel& channel_;                   ///< The transport.
	VersionControl& versions_;           ///< The document.
	std::string author_;                 ///< See author().
	std::function<json()> catalog_;      ///< For "getCatalog".
	ScreenImages* images_ = nullptr;     ///< For "render" (may be nullptr).
	PeerLimits limits_;                  ///< What the peer may send.
	TokenBucket messageRate_;            ///< Messages of any kind.
	TokenBucket revisionRate_;           ///< Changes.
	TokenBucket pictureRate_;            ///< Pictures ("render"), at the rate of changes: each draws the whole screen.
	TokenBucket runRate_;                ///< Command runs (runCommand, undoRun).
	CommandService* commands_ = nullptr; ///< The screen's commands (setCommands()), or none.
	Connection commandsChanged_ = 0;     ///< On commands_->onChanged: the runs in "review".
	/// Held while commands_ is set: an answer the service gives after a wait holds it weakly and is dropped once
	/// the session leaves the service (setCommands()), so it never reaches a session that is gone.
	std::shared_ptr<bool> commandsAlive_;
	std::vector<int> waitingRuns_; ///< This peer's runs that wait for a decision: denied when it leaves.
	bool limited_ = false;         ///< Over a limit now (see overLimit()).
	Connection messages_ = 0, decisions_ = 0, commits_ = 0, reviews_ = 0; ///< On onReviewChanged; dropped at the end.
	/// @var messages_
	/// On the channel's onMessage; dropped at the end.
	/// @var decisions_
	/// On onDecision; dropped at the end.
	/// @var commits_
	/// On onCommit; dropped at the end.
	UsageSummary usage_;                             ///< For "getUsage" and "clearUsage" (empty: off).
	std::function<json(const json&)> fileChanges_;   ///< Answers "fileChanges".
	std::function<json()> picks_;                    ///< Answers "getPicks".
	std::function<json(const std::string&)> source_; ///< Answers "getSource".
	std::function<json()> collections_;              ///< getDocument's "collections".
	std::function<std::string()> form_;              ///< getDocument's "form".
};

} // namespace affresco::channel
