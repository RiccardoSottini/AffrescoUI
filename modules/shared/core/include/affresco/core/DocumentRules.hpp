#pragma once

/// @file
/// The DocumentRules interface: what version control needs to know about a document format.

#include "affresco/core/Json.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco {

struct DocumentChange;

/// One permission rule, `author` or `author(pattern)`, for example "studio", "agent(#board)", "*(#statusBar)",
/// "agent(/state/cards)".
struct PermissionRule {
	std::string text;    ///< As written.
	std::string author;  ///< "*", a channel name ("agent" covers "agent/claude-code") or a full author name.
	std::string pattern; ///< Empty: the whole document. Else a JSON Pointer or "#id" path; "*" matches one segment.
};

/// Parses a permission rule. A pattern covers everything inside it; a trailing "/**" says the same.
/// @param text The rule.
/// @return The rule, or std::nullopt if it is malformed.
inline std::optional<PermissionRule> parsePermissionRule(std::string_view text) {
	PermissionRule rule{std::string(text), std::string(text), {}};
	if(const std::size_t open = text.find('('); open != std::string_view::npos) {
		if(!text.ends_with(')')) return std::nullopt;
		rule.author = text.substr(0, open);
		rule.pattern = text.substr(open + 1, text.size() - open - 2);
		if(rule.pattern.ends_with("/**")) rule.pattern.resize(rule.pattern.size() - 3);
		if(rule.pattern.empty() || (rule.pattern[0] != '/' && rule.pattern[0] != '#')) return std::nullopt;
	}
	if(rule.author.empty() || rule.author.find_first_of("() ") != std::string::npos) return std::nullopt;
	return rule;
}

/// What a proposal needs before it merges (the "review" key of the permissions, VERSION_CONTROL.md).
struct ReviewPolicy {
	int approvals = 1;          ///< Approvals from different reviewers.
	int behaviourApprovals = 0; ///< Approvals when it changes behaviour (DocumentRules::behaviourLines()), if more.
	/// Owners per part, like `CODEOWNERS`: a proposal that changes a pattern ("#board", "/colors") needs an
	/// approval from one of its owners (author or channel names), in the order they were written.
	std::vector<std::pair<std::string, std::vector<std::string>>> owners;
	std::string grantsLast; ///< How long a "don't ask again" lasts at most ("8h", "7d"); empty: until revoked.
};

/// Who may run which of a document's commands as a peer (the "run" key of the permissions): rules of their own,
/// which no change rule loop ever sees. A rule is `author` or `author(command)`; its `pattern` holds the command's name
/// or a prefix ending in `*` (empty: every command). Checked deny first, then ask, then allow.
struct RunRules {
	std::vector<PermissionRule> allow; ///< Runs without asking, in the order they were written.
	std::vector<PermissionRule> ask;   ///< Waits for a reviewer or the person, in the order they were written.
	std::vector<PermissionRule> deny;  ///< Never runs, in the order they were written.
};

/// What a document lets each author do: its permission rules, checked deny first, then ask, then allow.
struct Permissions {
	bool configured = false;            ///< false: no rules, so every change applies and anyone reviews.
	std::vector<PermissionRule> allow;  ///< The allow rules, in the order they were written.
	std::vector<PermissionRule> ask;    ///< The ask rules, in the order they were written.
	std::vector<PermissionRule> deny;   ///< The deny rules, in the order they were written.
	std::vector<std::string> reviewers; ///< Who may decide on proposals (author or channel names).
	ReviewPolicy review;                ///< What a proposal needs before it merges.
	RunRules run;                       ///< Who may run which command as a peer (never a change rule).
};

/// What version control needs to know about the documents it stores.
///
/// Version control can patch and keep any JSON; the format that gives the JSON its meaning (format::Rules) says what
/// is valid, where nodes are, and who may change what.
class DocumentRules {
public:
	virtual ~DocumentRules() = default;

	/// Checks that a document is valid.
	/// @param document The document.
	/// @throws DocumentError If it is not; what() names the place.
	virtual void validate(const json& document) const = 0;

	/// Finds a node by id (what "#id" patch paths and rule patterns refer to).
	/// @param document The document.
	/// @param id The id, without '#'.
	/// @return The node's JSON Pointer, or std::nullopt.
	[[nodiscard]] virtual std::optional<std::string> findNode(const json& document, std::string_view id) const = 0;

	/// Whether an open proposal may be added to by others than its author (a revision's "proposal"): each author's
	/// part is then judged under its own author's rules, and nobody accepts a part they wrote. Only for a document that
	/// gives what it holds no authority of its author's. The default: a proposal has one author.
	/// @return true if so.
	[[nodiscard]] virtual bool severalAuthors() const { return false; }
	/// Whether two authors count as one when a change is approved: neither may accept what the other wrote. The
	/// default: those of one channel ("agent" and "agent/claude-code").
	/// @param one An author.
	/// @param other Another.
	/// @return true if so.
	[[nodiscard]] virtual bool sameAuthor(std::string_view one, std::string_view other) const {
		return one.substr(0, one.find('/')) == other.substr(0, other.find('/'));
	}

	/// Reads a document's permission rules.
	/// @param document The document.
	/// @return The rules; parts that are locked for everyone are among the deny rules.
	[[nodiscard]] virtual Permissions permissions(const json& document) const = 0;

	/// What a document builds, when it holds something that does (a `program`): the tree every rule, the
	/// renderer and the reader of a document read, with the source kept in it. The source is what is versioned and
	/// hashed; rules judge this. The default: nothing builds, and a document is what it says.
	/// @param document The document as versioned.
	/// @return The tree, or std::nullopt if the document is as it says.
	/// @throws DocumentError If it can't be built, naming the definition.
	// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a default that implementations override
	[[nodiscard]] virtual std::optional<json> built([[maybe_unused]] const json& document) const {
		return std::nullopt;
	}

	/// Rewrites an operation that addresses inside a source's text (a keyword inside a definition) into one on
	/// the whole value, as history keeps it: a plain replace, so that text and structure can't disagree. Called only
	/// for paths at "/program/". The default rewrites nothing.
	/// @param document The document as it is before the operation, with the live state as its "state".
	/// @param operation The operation, changed in place.
	/// @throws DocumentError If it can't be done.
	virtual void rewriteOperation([[maybe_unused]] const json& document, [[maybe_unused]] json& operation) const {}

	/// Checks changes the format forbids for everyone (for example editing the permissions).
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @throws DocumentError If the change is forbidden.
	virtual void checkChange(const json& before, const json& after) const = 0;
	/// checkChange() for a change of a program the person made by their own input
	/// (VersionControl::commitOwnInput()): what is refused to everyone stays refused; only what a revision can't add
	/// because the person alone may is let past. By default, nothing is.
	/// @param before The document before.
	/// @param after The document after.
	/// @throws DocumentError If it is refused.
	virtual void checkOwnChange(const json& before, const json& after) const { checkChange(before, after); }
	/// checkChange(), told what the revision's patch touched, for rules that can judge only that part. By
	/// default the whole change (checkChange()). A name of its own: an overload would be hidden in every
	/// implementation that overrides only checkChange().
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @param change The places and sections the applied patch touched (DocumentChange), worked out by the version
	/// control from what it applied, never by the author; `everything` when it can't say.
	/// @throws DocumentError If the change is forbidden.
	virtual void checkChangeWith(const json& before, const json& after, const DocumentChange& change) const {
		static_cast<void>(change);
		checkChange(before, after);
	}
	/// validate(), given what the document builds when the caller has built it already. By default validate().
	/// @param document The document.
	/// @param built What built() gives for it, or nullptr if the caller didn't build it.
	/// @throws DocumentError If it is not valid.
	virtual void validateBuilt(const json& document, const json* built) const {
		static_cast<void>(built);
		validate(document);
	}

	/// Brings a document written for an older version of the format to the current one, in place, before it is
	/// validated (a version 1 screen read as version 2). The default changes nothing.
	/// @param document The document.
	/// @return One line for each change made; empty if the document is current.
	[[nodiscard]] virtual std::vector<std::string> upgrade([[maybe_unused]] json& document) const { return {}; }

	/// Brings a revision's patch written for an older version of the format to the current one, in place (a
	/// revision of a version 1 change set). The default changes nothing.
	/// @param patch The revision's operations, as JSON Patch.
	/// @return One line for each change made.
	[[nodiscard]] virtual std::vector<std::string> upgradeRevision([[maybe_unused]] json& patch) const { return {}; }

	/// Checks a revision's size before any of it is applied, so a peer can't make the screen do unbounded
	/// work. The default takes any size.
	/// @param patch The revision's operations, as JSON Patch.
	/// @throws DocumentError If it is too large.
	virtual void checkRevision([[maybe_unused]] const json& patch) const {}

	/// Tells whether a change alters what runs where a rule's pattern points, beyond the tree there: a program's
	/// definition that runs when an action would, whose text isn't in the actions it builds. The `ask` and `deny` rules
	/// and the owners of a part count such a change as one to what the pattern covers; `allow` rules don't, so nothing
	/// is let through that the pattern doesn't name. The default: nothing runs that the tree doesn't hold.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @param pattern The rule's pattern (VersionControl's rules: a JSON Pointer or "#id" path; empty for everything).
	/// @return true if it does.
	[[nodiscard]] virtual bool changesCodeUnder([[maybe_unused]] const json& before, [[maybe_unused]] const json& after,
	                                            [[maybe_unused]] std::string_view pattern) const {
		return false;
	}

	/// What a change does that a person must always review, whoever makes it and whatever the rules allow (for example
	/// a new step that writes files). Version control turns any line into a proposal. The default has none.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @return One line for each such use, e.g. "uses files.write (writes files in 'workspace')".
	[[nodiscard]] virtual std::vector<std::string> reviewLines([[maybe_unused]] const json& before,
	                                                           [[maybe_unused]] const json& after) const {
		return {};
	}

	/// What a change does that only the person may accept, whoever makes it and whatever the rules, mode or grants
	/// allow (for example a change of the sounds a screen plays): version control makes it a proposal no other reviewer
	/// can accept. Assets and "run" steps always are, without this. The default has none.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @return One line for each, e.g. "changes the audio section".
	[[nodiscard]] virtual std::vector<std::string> personLines([[maybe_unused]] const json& before,
	                                                           [[maybe_unused]] const json& after) const {
		return {};
	}
	/// Checks the steps a revision runs once when it lands ("run"): what an action may hold, none that
	/// controls changes or reaches outside, nothing the document doesn't define.
	/// @param document The document they run on (after the revision), with the live state as its "state".
	/// @param steps The steps.
	/// @throws DocumentError If they may not run; the default refuses every one.
	virtual void checkRun([[maybe_unused]] const json& document, [[maybe_unused]] const json& steps) const {
		throw DocumentError("AffrescoUI screen: revision.run: this document runs no steps");
	}
	/// Checks an asset's bytes beyond their first bytes (assetBytesProblem() passed): a picture decodes, a
	/// sound is one the decoders play. The default checks nothing more.
	/// @param name The asset's name.
	/// @param type Its media type.
	/// @param bytes Its bytes.
	/// @return Details for people and agents (`duration`, `width`, `height`), or an empty object.
	/// @throws DocumentError If they aren't what the type says.
	[[nodiscard]] virtual json checkAsset([[maybe_unused]] std::string_view name,
	                                      [[maybe_unused]] std::string_view type,
	                                      [[maybe_unused]] std::string_view bytes) const {
		return json::object();
	}
	/// What a change does to behaviour, as lines for a reviewer: actions, steps, events and bindings added,
	/// removed or changed. A review policy may ask more approvals for these (ReviewPolicy::behaviourApprovals), and a
	/// proposal's evidence shows them. The default has none.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @return One line for each, e.g. "changes the action 'save'".
	[[nodiscard]] virtual std::vector<std::string> behaviourLines([[maybe_unused]] const json& before,
	                                                              [[maybe_unused]] const json& after) const {
		return {};
	}

	/// The layers a change touches, for a reviewer: for example `{"view": 2, "logic": 0, "model": [], "data": "none",
	/// "state": 0}` (VERSION_CONTROL.md, "Impact per layer"). Proposals carry it. The default has none (null).
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @return The impact, or null.
	// NOLINTNEXTLINE(readability-convert-member-functions-to-static): a default that implementations override
	[[nodiscard]] virtual json impact([[maybe_unused]] const json& before, [[maybe_unused]] const json& after) const {
		return nullptr;
	}

	/// What a change leaves out without being refused, as lines for the person: for example a feature that no longer
	/// fits once an earlier change is undone. An undo's plan shows them as warnings. The default has none.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @return One line for each, e.g. "the command 'export' no longer has a menu item".
	[[nodiscard]] virtual std::vector<std::string> brokenLines([[maybe_unused]] const json& before,
	                                                           [[maybe_unused]] const json& after) const {
		return {};
	}

	/// Gives ids to the nodes a revision puts somewhere without one, before the change is applied, so that the
	/// commit, the history and every diff show them. The default gives none (a format without nodes).
	/// @param document The document as it is before the operation, with the live state as its "state".
	/// @param pointer Where the value goes (a JSON Pointer, "#id" paths resolved).
	/// @param replaces true if the value replaces what is there, false if it is added.
	/// @param value The value, changed in place.
	virtual void nameNodes([[maybe_unused]] const json& document, [[maybe_unused]] std::string_view pointer,
	                       [[maybe_unused]] bool replaces, [[maybe_unused]] json& value) const {}

	/// A one-line hint for a path in a revision that finds nothing ("did you mean '#statusBar'?"), for the
	/// error that rejects it. The default has none.
	/// @param document The document the path was read in, with the live state as its "state".
	/// @param path The path as written: a JSON Pointer or a "#id" path.
	/// @return The hint, or "".
	[[nodiscard]] virtual std::string pathHint([[maybe_unused]] const json& document,
	                                           [[maybe_unused]] std::string_view path) const {
		return {};
	}
};

} // namespace affresco
