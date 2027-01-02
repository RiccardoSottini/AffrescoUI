#pragma once

/// @file
/// An app changed while it runs: `propose` and `decide` (README.md, RFC 0009 section 10).

#include <affresco/change/App.hpp>
#include <affresco/change/Impact.hpp>
#include <affresco/change/Keys.hpp>
#include <affresco/change/Uses.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/core/VersionControl.hpp>
#include <affresco/data/Store.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/vcs/Repository.hpp>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::change {

/// The two versions evidence is gathered about. It holds all it needs, so it can be read on any thread.
struct Question {
	std::shared_ptr<const server::Program> before; ///< The program that runs.
	std::shared_ptr<const server::Program> after;  ///< The one proposed.
	json app;                                      ///< The app proposed, its clients too.
	std::vector<std::string> addresses;            ///< What the change touches.
	std::uint64_t seed = 0;                        ///< Where samples come from: the same for the same change.
};

/// The roles each client is for, by the client's name (the app's `:clients {:guest {:for [guest]}}`).
using Audiences = std::map<std::string, std::vector<std::string>, std::less<>>;

/// What whoever runs the app hands to its changes.
struct Host {
	/// The time, in ms since 1970.
	std::function<std::int64_t()> now;
	/// Swaps the program between two runs (Server::use()). It throws to refuse it: nothing has changed then, neither
	/// the history nor the records.
	std::function<void(std::shared_ptr<const server::Program>)> use;
	/// The records a change would meet, or nullptr where they can't be looked at; may be empty.
	std::function<const data::Store*()> records;
	/// The version of the records, for the answer to a change that has landed; may be empty.
	std::function<std::uint64_t()> version;
	/// The runs in flight, and whether a program can go on with each: `[{"id", "workflow", "finished", "goesOn"}]`; may
	/// be empty.
	std::function<json(const server::Program&)> inFlight;
	/// Gathers the evidence besides access and uses: `{"cases": {"verdict", "says", ...}}`. It is called on whatever
	/// thread runs Turn::gather. Empty: a review says that nothing else was gathered.
	std::function<json(const Question&)> evidence;
	/// Keeps a value beside the records, and gives it back (data::Store::keep(), kept()); may be empty.
	std::function<void(const std::string& name, const json& value)> keep;
	/// See keep.
	std::function<json(const std::string& name)> kept;
	/// Tells those who are connected of a change that landed: `{"type": "contract", "role", "commit", "kind"}` for a
	/// role whose contract differs, `{"type": "revision", "client", "commit", "message", "set"}` for a client; may be
	/// empty.
	std::function<void(const json& notice)> tell;
	/// Whom the clients are for, to say when a change makes one ask for what they aren't offered.
	Audiences audiences{};
	/// The app changes only through its infrastructure's rollout (`:changes frozen`).
	bool frozen = false;
};

/// A message that has been begun: what it is answered, or what must be gathered first.
struct Turn {
	/// The answer, when `gather` is empty.
	json answer;
	/// Gathers the evidence: slow, and safe on any thread. What it gives goes to `finish`.
	std::function<json()> gather;
	/// Finishes the turn, on the thread that owns the server. @return The answer.
	std::function<json(const json& evidence)> finish;
};

/// What those who decide on no change may propose, so that none of them takes what the others share. Whoever decides,
/// and their agent, is held only by the history's own bound (vcs::Repository::maxOpenProposals).
struct ProposingLimits {
	static constexpr std::size_t openEach = 3;  ///< Open proposals of one person and their agents.
	static constexpr std::size_t open = 10;     ///< Open proposals of anyone above which theirs wait.
	static constexpr std::size_t eachHour = 30; ///< Proposals and parts of one person in an hour, refused ones too.
	static constexpr std::size_t people = 4096; ///< People whose hour is counted.
};

/// The hash of a review as a person was shown it: what `saw` says and a decision signs. It covers the whole message but
/// its `type`, its `id` and its `saw`.
/// @param message A `proposed` or `checked` message.
/// @return `sha256:` and 64 hex digits.
[[nodiscard]] std::string hashOf(const json& message);

/// The versions of a running app: who may change it, what each change does, who decides, and what was decided.
///
/// Who a message is from is the connection's to say, and never the message's. A change that its author may make alone
/// is shown to them first and lands when they sign what they saw; any other waits for somebody else to. Nobody decides
/// what they wrote, an agent decides nothing, and nothing lands but what was shown.
///
/// One thread calls it: the one that owns the server.
class Changes {
public:
	/// The messages of one decision, in bytes.
	static constexpr std::size_t mostWords = 4000;
	/// The decisions kept with their reviews; older ones keep only the review's hash.
	static constexpr std::size_t mostReviews = 200;

	/// Starts from an app. @param app The app (appOf()). @param host What it is handed.
	/// @throws DocumentError If it can't run.
	Changes(json app, Host host);
	~Changes();
	Changes(const Changes&) = delete;
	Changes& operator=(const Changes&) = delete;
	Changes(Changes&&) = delete;
	Changes& operator=(Changes&&) = delete;

	/// Keeps the history in a folder, and goes on from the one that is there. Call it first, then serve program().
	/// @param folder The folder. @return What it found.
	/// @throws DocumentError If the history there is damaged.
	vcs::Repository::OpenedHistory openHistory(const std::filesystem::path& folder);

	/// The program that runs, at its commit. @return It.
	[[nodiscard]] const std::shared_ptr<const server::Program>& program() const noexcept { return program_; }
	/// The app that runs, as versioned. @return It.
	[[nodiscard]] const json& app() const { return repository_.sourceDocument(); }
	/// The versions its models had at an earlier commit, for whoever still holds that contract
	/// (server::Request::knows). @param commit The commit, whole. @return They, or nullptr if the app never ran it.
	[[nodiscard]] std::shared_ptr<const std::map<std::string, int>> versionsAt(const std::string& commit);
	/// Its history and its open proposals: to read. @return They.
	[[nodiscard]] const vcs::Repository& history() const noexcept { return repository_; }
	/// The people's keys. @return They.
	[[nodiscard]] const Keys& keys() const noexcept { return keys_; }
	/// Takes a key as somebody's: see Keys::add(). @param person Their id. @param key It. @return Why not, or nothing.
	std::optional<std::string> addKey(const std::string& person, std::string_view key);
	/// Reads the keys again, for one that was given or taken back beside this.
	void readKeys();
	/// Who uses what, to be told of each `hello` and each call. @return It.
	[[nodiscard]] Uses& uses() noexcept { return uses_; }
	/// Keeps what uses() holds, now. What is decided is kept when it is.
	void keepUses() const;
	/// The changes that wait for somebody to decide, for whoever may: `[{"id": "p_3", "author", "message", "reason",
	/// "time", "changes", "touches", "review"}]`; `review` is what was gathered about it, or null.
	/// @param viewer Who is told: one of those who keep the app (server::keeps()). @return They.
	[[nodiscard]] json waiting(const server::Viewer& viewer) const;
	/// What was decided, oldest first: `{"proposal", "decision", "saw", "words", "by", "signature", "time", "commit",
	/// "review"}`. @return It.
	[[nodiscard]] const std::vector<json>& decisions() const noexcept { return decisions_; }

	/// Takes a message, `propose` or `decide`, or `review` to be shown a proposal again. Everything in it is untrusted.
	/// Whoever doesn't keep the app (server::keeps()) is answered in short: neither what the program says nor what a
	/// change would do to it.
	/// @param viewer Who is connected, as they are now (Server::asNow()).
	/// @param message `{"type", "id", ...}`.
	/// @return Its answer, or what must be gathered first. A refusal is an answer: it throws nothing for what a message
	/// holds.
	[[nodiscard]] Turn begin(const server::Viewer& viewer, const json& message);
	/// begin(), with the evidence gathered at once. @param viewer Who. @param message What. @return The answer.
	[[nodiscard]] json take(const server::Viewer& viewer, const json& message);

private:
	/// Hears of each version from the repository, and swaps the program.
	class Swapping;
	/// What is being shown: the two versions, compared.
	struct Judged;

	/// begin(), answered whole. @param viewer Who. @param message What. @return See begin().
	Turn begun(const server::Viewer& viewer, const json& message);
	/// Begins `propose`. @param viewer Who. @param message What. @return See begin().
	Turn propose(const server::Viewer& viewer, const json& message);
	/// Adds a part to an open proposal (`onto`), for the person whose it is, or their agent, and for whoever decides.
	/// @param viewer Who. @param author They, as the permissions name them. @param message What. @return See begin().
	Turn partOf(const server::Viewer& viewer, const std::string& author, const json& message);
	/// Shows the proposal that a revision opened or grew. @param result What became of it. @param viewer Who is shown
	/// it. @param id The message's id. @return See begin().
	Turn opened(const RevisionResult& result, const server::Viewer& viewer, const json& id);
	/// Whether somebody decides on changes: a person who reviews them. @param viewer Who. @param author They, as the
	/// permissions name them. @return Whether they do.
	[[nodiscard]] bool decides(const server::Viewer& viewer, const std::string& author) const;
	/// Whether somebody proposes more than one person may. @param viewer Who. @param author They, as the permissions
	/// name them. @param adds Whether it is a part of an open proposal. @return Why it isn't taken, or std::nullopt.
	std::optional<std::string> tooMuch(const server::Viewer& viewer, const std::string& author, bool adds);
	/// Refuses a change of clients alone that would need what the people they are for aren't offered: it could never
	/// work.
	/// @param viewer Who. @param revision It, as version control reads it. @param onto The proposal it is added to, or
	/// 0.
	/// @param id The message's id. @return The refusal, or null.
	[[nodiscard]] json misplaced(const server::Viewer& viewer, const json& revision, int onto, const json& id) const;
	/// A review as somebody is shown it (Told.hpp). @param viewer Who. @param review It, whole. @return It.
	[[nodiscard]] json shownTo(const server::Viewer& viewer, json review) const;
	/// Begins `review`. @param viewer Who. @param message What. @return See begin().
	Turn show(const server::Viewer& viewer, const json& message);
	/// Answers `decide`. @param viewer Who. @param message What. @return The answer.
	json decide(const server::Viewer& viewer, const json& message);
	/// Why a message says no decision. @param message It. @return Why, or std::nullopt.
	[[nodiscard]] static std::optional<std::string> misshapen(const json& message);
	/// Settles a decision that may be taken. @param decision It. @param signature Its signature. @param message The
	/// message. @param viewer Who decides. @param author They, as the permissions name them. @return The answer.
	json settle(const Signed& decision, const std::string& signature, const json& message, const server::Viewer& viewer,
	            const std::string& author);

	/// The revision a message holds, as version control takes it. @param author Whose. @param message The message.
	/// @return It.
	[[nodiscard]] json revisionOf(const std::string& author, const json& message) const;
	/// An author's own change, which they may make alone: shown to them, or landed if they signed what they saw.
	/// @param viewer Who. @param revision It. @param message The message. @return See begin().
	Turn alone(const server::Viewer& viewer, const json& revision, const json& message);
	/// Lands an author's own change. @param viewer Who. @param revision It. @param review What they saw.
	/// @param message The message. @return The answer.
	json land(const server::Viewer& viewer, const json& revision, const json& review, const json& message);
	/// Shows a change, gathering its evidence first unless it has been. @param key What names it, with its versions.
	/// @param after The app after it. @param about What the message says of it besides. @param viewer Who is shown it.
	/// @param id The message's id. @return See begin().
	Turn shown(const std::string& key, const json& after, json about, const server::Viewer& viewer, const json& id);
	/// Compares the app that runs with another. @param after The other. @param about What the message says besides.
	/// @return The review, without the evidence.
	[[nodiscard]] json compared(const json& after, json about) const;
	/// A proposal's review. @param proposal It. @param viewer Who is shown it. @param id The message's id.
	/// @return See begin().
	Turn reviewOf(const ProposalInfo& proposal, const server::Viewer& viewer, const json& id);
	/// What names a proposal's review: its versions. @param proposal It. @return The key.
	[[nodiscard]] static std::string keyOf(const ProposalInfo& proposal);
	/// The app a proposal makes. @param proposal It. @return It.
	[[nodiscard]] json appAfter(int proposal) const;
	/// An open proposal. @param name `p_32`. @return It, or std::nullopt.
	[[nodiscard]] std::optional<ProposalInfo> named(const json& name) const;
	/// A review that was shown. @param key See keyOf(). @return It, or nullptr.
	[[nodiscard]] const json* seen(const std::string& key) const;
	/// Keeps a review to be decided on. @param key What names it. @param review It.
	void remember(const std::string& key, json review);
	/// Keeps a decision. @param decision It. @param signature Its signature. @param review What was seen. @param commit
	/// The commit it made, or "".
	void record(const Signed& decision, const std::string& signature, const json& review, const std::string& commit);
	/// Tells of a change that landed. @param before The app before. @param old The program before. @param message Why.
	void tell(const json& before, const server::Program& old, const std::string& message) const;
	/// Runs what the repository holds now. @throws DocumentError If the host refuses it.
	void swap();
	/// The answer to a change that landed. @param id The message's id. @param proposal The proposal, or "".
	/// @return It.
	[[nodiscard]] json committed(const json& id, const std::string& proposal) const;

	Host host_;                                                                         ///< See Host.
	AppRules rules_;                                                                    ///< What version control asks.
	vcs::Repository repository_;                                                        ///< The versions.
	std::unique_ptr<Swapping> swapping_;                                                ///< Hears of them.
	std::shared_ptr<const server::Program> program_;                                    ///< What runs.
	Keys keys_;                                                                         ///< See keys().
	Uses uses_;                                                                         ///< See uses().
	std::map<std::string, std::shared_ptr<const std::map<std::string, int>>> versions_; ///< See versionsAt().
	std::vector<json> decisions_;                                                       ///< See decisions().
	std::deque<std::pair<std::string, json>> reviews_;      ///< The reviews shown last, whole, by keyOf().
	std::map<std::string, std::deque<std::int64_t>> tries_; ///< When each person who doesn't decide proposed lately.
};

} // namespace affresco::change
