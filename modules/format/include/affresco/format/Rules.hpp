#pragma once

/// @file
/// @brief format::Rules: the AffrescoUI Screen Format as rules for version control.

#include "affresco/core/DocumentRules.hpp"
#include "affresco/core/Services.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace affresco::data {
class Store;
}

namespace affresco::format {

class SectionRegistry;

namespace detail {

struct RulesMemo; // src/rules/RulesMemo.hpp

/// @brief Holds what a Rules remembers of the documents it judged last (src/rules/RulesMemo.hpp). The rules' own: a
/// copy of the rules starts with an empty memo, never the original's.
class RulesMemos {
public:
	/// @brief An empty memo.
	RulesMemos();
	/// @brief Frees the memo.
	~RulesMemos();
	/// @brief An empty memo, not a copy of the other.
	/// @param other The memo copied from, not read.
	RulesMemos(const RulesMemos& other);
	/// @brief An empty memo, as a copy is.
	/// @param other The memo moved from, left as it was.
	// Not noexcept: it allocates the empty memo, as a copy does
	// NOLINTNEXTLINE(cppcoreguidelines-noexcept-move-operations,performance-noexcept-move-constructor)
	RulesMemos(RulesMemos&& other);
	/// @brief Empties the memo: what the other remembers was judged by other rules.
	/// @param other The other memo.
	/// @return This.
	RulesMemos& operator=(const RulesMemos& other);
	/// @brief Empties the memo, as a copy does.
	/// @param other The memo moved from, left as it was.
	/// @return This.
	// Not noexcept: it allocates the empty memo, as a copy does
	// NOLINTNEXTLINE(cppcoreguidelines-noexcept-move-operations,performance-noexcept-move-constructor)
	RulesMemos& operator=(RulesMemos&& other);

	/// @brief Forgets everything the memo holds: the rules' inputs changed (a native action, the services, the store).
	void invalidate() noexcept { ++generation_; }

	/// @brief The memo.
	/// @return It.
	[[nodiscard]] RulesMemo& memo() const noexcept { return *memo_; }

	/// @brief How many times the memo was forgotten: what it holds from before the last time is stale.
	/// @return The count.
	[[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }

private:
	std::unique_ptr<RulesMemo> memo_; ///< Never null.
	std::uint64_t generation_ = 0;    ///< See generation().
};

} // namespace detail

/// @brief Tells whether a word in a program's code is one a running app gives it: a step, or an expression's function.
/// A tool that reads a program alone doesn't take it for a mistake.
/// @param word The word.
/// @return true if it is.
[[nodiscard]] bool isRunningWord(std::string_view word);

/// @brief The AffrescoUI Screen Format (SCREEN_FORMAT.md) as rules for version control (VERSION_CONTROL.md).
///
/// "permissions" holds rules: `{"allow": [...], "ask": [...], "deny": [...], "reviewers": [...]}`,
/// each rule "author" or "author(pattern)". Without a "permissions" section everyone may change everything.
/// Revisions may never change the permissions or add or alter control steps (accept, reject, preview, restore,
/// revert, undo, patch, call, send, connect, respond), so no author can approve itself. Nor may they refer to state
/// paths, variables, actions, styles, components, parameters, fonts, colours or screens that don't exist
/// (SCREEN_FORMAT.md, "Errors").
///
/// Used on the main thread: the checker compiles expressions through the main thread's cache.
class Rules final : public DocumentRules {
public:
	/// @brief Rules with the built-in sections of the format (SectionRegistry).
	Rules();

	/// @brief Checks the top-level sections, each as its SectionRegistry entry says: none unknown, "version" (1) and
	/// "root" there, "actions", "components", "channels", "persist", "permissions" and the others well formed.
	/// @param document The document.
	/// @throws DocumentError If something is wrong; what() names the place.
	void validate(const json& document) const override;
	/// @brief What a document's `program` builds, beside its other sections (lisp::buildDocument()).
	/// @param document The document as versioned.
	/// @return The tree, with `program` kept; std::nullopt without a program.
	/// @throws DocumentError If it can't be built, naming the definition.
	[[nodiscard]] std::optional<json> built(const json& document) const override;
	/// @brief The places of the built tree that a revision changed, from what the build in part of the later version
	/// knew (lisp::changedPlaces()), without comparing the whole trees: for the repository to say what a revision
	/// changed, and to redraw no more than that.
	/// @param before The document before the revision, as versioned.
	/// @param after The document after it.
	/// @return JSON pointers into the built tree: a program's places, and each other section that differs, with
	/// `/program` if it did; std::nullopt if either has no program.
	/// @throws DocumentError If either can't be built.
	[[nodiscard]] static std::optional<std::vector<std::string>> changedPlaces(const json& before, const json& after);
	/// @brief Turns an edit of one keyword inside a definition (`/program/file/name/:title`) into a replace of its
	/// text, every other byte kept (lisp::replaceKeyword()).
	/// @param document The document before the operation.
	/// @param operation The operation, changed in place when it is such an edit.
	/// @throws DocumentError If it can't be done: no such keyword, or a value that isn't one form.
	void rewriteOperation(const json& document, json& operation) const override;
	/// @brief A pattern on the actions (`/actions`, or a path inside it) also covers a change of a program's definition
	/// that can run when an action would (programRunsChanged()). A narrower pattern than `/actions` is judged as it:
	/// the code is not told apart by action.
	/// @param before The document now.
	/// @param after The document after the change.
	/// @param pattern The rule's pattern.
	/// @return true if it is on the actions and such a definition changed.
	[[nodiscard]] bool changesCodeUnder(const json& before, const json& after, std::string_view pattern) const override;

	/// @brief Finds a node by "id" in "root", then in "screens", "templates", "overlays" and the components
	/// (findNodeWithId()).
	/// @param document The document.
	/// @param id The id.
	/// @return The node's JSON Pointer, or std::nullopt.
	[[nodiscard]] std::optional<std::string> findNode(const json& document, std::string_view id) const override;

	/// @brief Reads "permissions": its allow, ask and deny rules and its reviewers. Nodes with `"locked": true` are
	/// denied to everyone ("*(#id)").
	/// @param document The document.
	/// @return The rules.
	[[nodiscard]] Permissions permissions(const json& document) const override;

	/// @brief Forbids changing "permissions" (or another capability section, such as "services"), adding or altering
	/// control steps, adding uses of services the document doesn't declare or methods kept from revisions (RFC 0002),
	/// and referring to what the screen doesn't define (findings that were there before don't count).
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @throws DocumentError If the change is forbidden; what() lists the new findings, each with its place.
	void checkChange(const json& before, const json& after) const override;
	/// @brief checkChange() but for the scan of what reaches a control step: the person's own input may change that.
	/// Capabilities, granted actions, services and models stay refused.
	/// @param before The document now, with the live state as its "state".
	/// @param after The document after the change, with the live state after it.
	/// @throws DocumentError If the change is refused.
	void checkOwnChange(const json& before, const json& after) const override;

	/// @brief Migrates a version 1 document to version 2 (format::migrate()).
	/// @param document The document, changed in place.
	/// @return One line for each rewrite.
	[[nodiscard]] std::vector<std::string> upgrade(json& document) const override;

	/// @brief Migrates a version 1 revision's patch (format::migratePatch()).
	/// @param patch The patch, changed in place.
	/// @return One line for each rewrite.
	[[nodiscard]] std::vector<std::string> upgradeRevision(json& patch) const override;

	/// @brief Refuses a revision of more than 100,000 operations, or of more than 16 MiB written as JSON
	/// (SECURITY.md, "Limits").
	/// @param patch The revision's operations, as JSON Patch.
	/// @throws DocumentError If it is larger.
	void checkRevision(const json& patch) const override;

	/// @brief Gives readable ids (NodeNamer) to the nodes a revision adds or puts in place without one: a node, a
	/// list of "children", or a section of screens, templates or components. A node that replaces one keeps that
	/// one's id.
	/// @param document The document before the operation.
	/// @param pointer Where the value goes.
	/// @param replaces true if the value replaces what is there.
	/// @param value The value, changed in place.
	void nameNodes(const json& document, std::string_view pointer, bool replaces, json& value) const override;

	/// @brief Says what a path that finds nothing may have meant: the nearest id for "#id", else, at the first part of
	/// a JSON Pointer that isn't there, the nearest key, the size of a list or the kind of a value.
	/// @param document The document the path was read in.
	/// @param path The path as written.
	/// @return The hint, or "" if the whole path is there.
	[[nodiscard]] std::string pathHint(const json& document, std::string_view path) const override;

	/// @brief Checks a screen without running it: what it refers to but doesn't define (SCREEN_FORMAT.md, "Errors").
	/// @param document The document.
	/// @param state The state to check against (the live state of a running screen).
	/// @return One line per finding, with its place and a hint; empty if there are none.
	[[nodiscard]] std::vector<std::string> findings(const json& document, const json& state) const;

	/// @brief Lets documents name an action the application registered (Screen::onAction) without a finding.
	/// @param name The action.
	void addNativeAction(std::string name);

	/// @brief Sets the screen's services, so a revision is checked against what their methods are and do.
	/// @param services The services (outlive the rules, or are replaced first), or nullptr: then a revision may add
	/// uses of declared services only, each one reviewed.
	void setServices(const services::Services* services) noexcept {
		services_ = services;
		memos_.invalidate();
	}

	/// @brief One line for each use of a service method that writes or runs that the change adds (or of one the
	/// services can't describe): version control makes such a change a proposal, whoever makes it.
	/// @param before The document now.
	/// @param after The document after the change.
	/// @return The lines, e.g. "uses files.write (writes: ...)".
	[[nodiscard]] std::vector<std::string> reviewLines(const json& before, const json& after) const override;

	/// @brief What only the person accepts (VERSION_CONTROL.md, "Assets"): a service step that writes or runs (the
	/// lines of reviewLines() for it), a sound added, changed or removed in the "audio" section, and a node made to
	/// show an asset (`"file": "asset:<name>"`) (AssetRules.cpp).
	/// @param before The document now.
	/// @param after The document after the change.
	/// @return The lines, e.g. "uses files.write (writes: ...)", "changes the sound 'song' (asset:beat.mp3)", "shows
	/// the asset 'moon.svg' in #cover".
	[[nodiscard]] std::vector<std::string> personLines(const json& before, const json& after) const override;
	/// @brief Checks a revision's "run" steps as an action the document gained: no control step and no way to run one
	/// (checkChange()), nothing it doesn't define, at most 1 MiB written as JSON.
	/// @param document The document they run on, with the live state as its "state".
	/// @param steps The steps.
	/// @throws DocumentError If they may not run.
	void checkRun(const json& document, const json& steps) const override;
	/// @brief Checks an asset's bytes with the decoders that will read them: a picture decodes (Bitmap::decode, as
	/// image nodes and the image step read it), a sound decodes (the audio module, when it is built), JSON parses.
	/// @param name The asset's name.
	/// @param type Its type.
	/// @param bytes Its bytes.
	/// @return `{"width", "height"}` of a picture, `{"duration"}` of a sound (seconds), or an empty object.
	/// @throws DocumentError If they don't.
	[[nodiscard]] json checkAsset(std::string_view name, std::string_view type, std::string_view bytes) const override;
	/// @brief One line for each part of the screen's behaviour the change adds, removes or changes: actions, shortcuts,
	/// watches, onLoad, computed values, and each node's handlers, steps and bindings (BehaviourLines.cpp).
	/// @param before The document now.
	/// @param after The document after the change.
	/// @return The lines, e.g. "changes the action 'save'", "adds onClick to #addCard".
	[[nodiscard]] std::vector<std::string> behaviourLines(const json& before, const json& after) const override;

	/// @brief Sets the screen's record store, so a change to the models dry-runs on a copy of it before it is accepted
	/// and its review says how many records it changes (src/data/DataRules.hpp).
	/// @param store The store (outlives the rules, or is replaced first), or nullptr: then models are checked alone.
	void setData(const data::Store* store) noexcept {
		data_ = store;
		memos_.invalidate();
	}

	/// @brief The layers a change touches, computed from what it changes: `{"view": n, "logic": n, "model": [changes
	/// with their class], "data": "none" | "migrates N records" | "destructive: ..."}` (VERSION_CONTROL.md).
	/// @param before The document now.
	/// @param after The document after the change.
	/// @return The impact.
	[[nodiscard]] json impact(const json& before, const json& after) const override;

	/// @brief The features a change would leave out: the composition problems the document after it has and the
	/// document before it has not, as lines for the person, at most 16 (BrokenLines.cpp). Two compositions; nothing
	/// for a document without features or imports. Never throws: a document that can't be composed gives one line.
	/// @param before The document now.
	/// @param after The document after the change.
	/// @return The lines, e.g. "the feature 'wordCount' would be left out: features.wordCount.requires.points: ...".
	[[nodiscard]] std::vector<std::string> brokenLines(const json& before, const json& after) const override;

private:
	/// @brief What checkChange() and checkOwnChange() share.
	/// @param before The document before.
	/// @param after The document after.
	/// @param scanControls Whether what reaches a control step may not change.
	void judgeChange(const json& before, const json& after, bool scanControls) const;

	/// @brief Whether judgeChange() may judge a change by its state alone: the documents are equal but for their state,
	/// neither is composed (composition reads the state), and a full judge passed a change of this document's state
	/// only (with the controls scanned, if they are now): every judge that doesn't read the state passes again.
	/// @param before The document before.
	/// @param after The document after.
	/// @param scanControls Whether what reaches a control step may not change.
	/// @return true if it may.
	[[nodiscard]] bool stateOnly(const json& before, const json& after, bool scanControls) const;

	/// @brief Judges a change of the state only (stateOnly()): the judges that read the state, in judgeInFull()'s
	/// order; the checker only when a key's shape changes, as it reads nothing else of the state.
	/// @param before The document before.
	/// @param after The document after.
	/// @param scanControls Whether what reaches a control step may not change.
	void judgeStateChange(const json& before, const json& after, bool scanControls) const;

	/// @brief Every judge of a change, in order.
	/// @param rawBefore The document before, as written.
	/// @param rawAfter The document after, as written.
	/// @param scanControls Whether what reaches a control step may not change.
	void judgeInFull(const json& rawBefore, const json& rawAfter, bool scanControls) const;

	/// @brief Refuses a change of a capability section (SectionRegistry): revisions can't grant themselves anything.
	/// @param rawBefore The document before, as written.
	/// @param rawAfter The document after, as written.
	void judgeCapabilities(const json& rawBefore, const json& rawAfter) const;

	/// @brief Refuses a change of what a contribution point passes on and, if @p scanControls, of what can control
	/// changes: control steps, what reaches them, and the program's definitions that do.
	/// @param rawBefore The document before, as written.
	/// @param rawAfter The document after, as written.
	/// @param before The screen before (composed, if it has features).
	/// @param after The screen after.
	/// @param scanControls Whether what reaches a control step may not change.
	static void judgeControls(const json& rawBefore, const json& rawAfter, const json& before, const json& after,
	                          bool scanControls);

	/// @brief Refuses a change that brings a finding of the checker (a reference to something that doesn't exist).
	/// @param before The screen before, with the live state as its "state".
	/// @param after The screen after.
	void judgeReferences(const json& before, const json& after) const;

	/// @brief Every check of validate(), in order.
	/// @param document The document.
	void validateInFull(const json& document) const;

	std::set<std::string, std::less<>> nativeActions_; ///< From addNativeAction().
	std::shared_ptr<const SectionRegistry> sections_;  ///< The sections; shared by copies, never changed.
	const services::Services* services_ = nullptr;     ///< See setServices().
	const data::Store* data_ = nullptr;                ///< See setData().
	/// @brief Verify mode (AFFRESCOUI_VERIFY_UPDATES=1 as the rules are made): every shortcut also runs the full judge,
	/// and throws std::logic_error ("rules verify: ...") when the two disagree. For tests and fuzzing.
	bool verify_ = false;
	detail::RulesMemos memos_; ///< What the rules remember of the documents they judged last.
};

} // namespace affresco::format
