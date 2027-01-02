/// @file
/// vcs::Repository: commits and main, and checking, judging and landing a revision. Proposals are in
/// RepositoryProposals.cpp, permission rules in PolicyRepository.cpp, change sets in RepositoryChanges.cpp, and
/// keeping it all on disk in RepositoryHistory.cpp.

#include "affresco/vcs/Repository.hpp"

#include "revisions/Budget.hpp"
#include "revisions/Deltas.hpp"
#include "revisions/Revisions.hpp"
#include "revisions/StoreCheck.hpp"
#include "revisions/TreeHash.hpp"
#include "history/HistoryStore.hpp" // complete, for history_ (the constructor destroys it if it throws)
#include "permissions/Permissions.hpp"
#include "Reasons.hpp"
#include "Sha256.hpp"

#include "affresco/core/Log.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <utility>

namespace affresco::vcs {

using expect::fail;

namespace {

/// Refuses a revision that would make the screen nest deeper than maxDocumentNesting. A screen file is trusted
/// and may nest deeper already: then only a revision that makes it deeper still is refused.
/// @param before The document with the live state in "state", before the revision.
/// @param after The same, after it.
/// @throws DocumentError If it would.
void expectShallowEnough(const json& before, const json& after) {
	const int depth = nestingDepth(after);
	if(depth > maxDocumentNesting && depth > nestingDepth(before))
		fail("revision", "the screen would nest " + std::to_string(depth) + " levels deep (the live state one level " +
		                     "inside it), more than " + std::to_string(maxDocumentNesting));
}

/// Reads a whole decimal number.
/// @param text The digits.
/// @return The number, or std::nullopt.
std::optional<std::size_t> digits(std::string_view text) {
	std::size_t value = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if(text.empty() || error != std::errc() || end != text.data() + text.size()) return std::nullopt;
	return value;
}

/// Takes "~n" off the end of a commit's name: how many first parents to go back from it.
/// @param name The name, e.g. "HEAD~2"; keeps what comes before the '~' ("HEAD").
/// @return n: 1 for a '~' alone, 0 without one.
/// @throws DocumentError If what follows the '~' isn't a number.
std::size_t stepsBack(std::string& name) {
	const std::size_t tilde = name.find('~');
	if(tilde == std::string::npos) return 0;
	const auto n = tilde + 1 == name.size() ? std::optional<std::size_t>(1) : digits(name.substr(tilde + 1));
	if(!n) fail("revision", "'" + name + "': expected a number after '~'");
	name.resize(tilde);
	return *n;
}

/// Tells whether a name can be a commit's id or the start of one: 4 to 64 lowercase hex digits.
/// @param name The name.
/// @return true if it can.
bool idPrefix(std::string_view name) {
	return name.size() >= 4 && name.size() <= 64 &&
	       std::ranges::all_of(name, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

/// Fills in the sections a change's places of the document touch, each once, in the order first touched;
/// a place that is the whole document makes it everything.
/// @param change The change.
void describeSections(DocumentChange& change) {
	change.sections.clear();
	for(const std::string& place : change.document) {
		if(place.empty() || place == "/") {
			change.everything = true;
			return;
		}
		const std::string escaped = place.substr(1, place.find('/', 1) - 1);
		const std::string section = (json::json_pointer("/" + escaped)).back(); // "~1" and "~0" read as written
		if(std::ranges::find(change.sections, section) == change.sections.end()) change.sections.push_back(section);
	}
}

/// A program's change, described by what it builds: the places where the tree of before and the tree after
/// differ (detail::delta()), and their sections.
/// @param change The change; its places of the document are replaced.
/// @param before The tree of before.
/// @param after The tree after.
void describeDocument(DocumentChange& change, const json& before, const json& after) {
	change.document.clear();
	for(const json& operation : detail::delta(before, after))
		change.document.push_back(operation["path"].get<std::string>());
	if(change.document.empty()) change.everything = true; // a new object, however alike: nothing it held stays valid
	describeSections(change);
}

/// Brings the live state in line with a program's change of its state. A definition's state is what a key
/// starts from: it follows the definition only while the live value is still the old one, so what the person set is
/// never lost to a change of the program.
/// @param state The live state.
/// @param oldState The program's state before.
/// @param newState The program's state now.
/// @param changed Where the places of the live state set or taken out go.
void followProgramState(json& state, const json& oldState, const json& newState, std::vector<std::string>& changed) {
	const auto untouched = [&](const std::string& key) {
		const auto live = state.find(key);
		return live != state.end() && oldState.contains(key) && *live == oldState[key];
	};
	const auto mark = [&changed](const std::string& key) {
		changed.push_back((json::json_pointer() / key).to_string());
	};
	for(const auto& [key, value] : newState.items())
		if(!state.contains(key) || untouched(key)) {
			if(!state.contains(key) || state[key] != value) mark(key);
			state[key] = value;
		}
	for(const auto& [key, value] : oldState.items())
		if(!newState.contains(key) && untouched(key)) {
			state.erase(key);
			mark(key);
		}
}

/// The top-level sections of the document that applied operations change: each operation's "path", and a move's
/// or a copy's "from"; never "state" (the view's live state); a "test" changes nothing.
/// @param places The operations applied, their paths resolved.
/// @return The sections, each once, in the order first changed; std::nullopt if one names the whole document.
std::optional<std::vector<std::string>> sectionsOf(const json& places) {
	std::vector<std::string> sections;
	for(const json& place : places) {
		const std::string& kind = place["op"].get_ref<const std::string&>();
		if(kind == "test") continue;
		for(const char* key : {"path", "from"}) {
			if(!place.contains(key) || (key == std::string_view("from") && kind != "move" && kind != "copy")) continue;
			const std::string& pointer = place[key].get_ref<const std::string&>();
			if(pointer.empty()) return std::nullopt;
			std::string section = json::json_pointer("/" + pointer.substr(1, pointer.find('/', 1) - 1)).back();
			if(section != "state" && std::ranges::find(sections, section) == sections.end())
				sections.push_back(std::move(section));
		}
	}
	return sections;
}

/// What the last commit stored on this thread wrote out and hashed of its document (testing::lastStore()).
/// @return It, to set.
testing::StoreCount& lastStoreCount() noexcept {
	thread_local testing::StoreCount count;
	return count;
}

/// The sections a revision touched, as storeOnMain() takes them.
/// @param sections Prepared::sections.
/// @return They, or nullptr for every section.
const std::vector<std::string>* sectionsIn(const std::optional<std::vector<std::string>>& sections) {
	return sections ? &*sections : nullptr;
}

/// A document as its program's state section reads it.
/// @param tree What the program builds.
/// @return Its "state", or an empty object if it has none.
/// @throws DocumentError If it isn't an object.
const json& programStateOf(const json& tree) {
	static const json none = json::object();
	const auto state = tree.find("state");
	if(state != tree.end() && !state->is_object()) fail("state", "a program's state must be an object");
	return state == tree.end() ? none : *state;
}

/// What a program builds of a revision's document before and after it, and the trees built for it, so that
/// each is copied only where two places keep it.
struct Builds {
	json ownBefore;               ///< The tree before, when built here.
	json ownAfter;                ///< The tree after, when built here and not the one before.
	const json* before = nullptr; ///< The tree before: ownBefore, main's kept one, or the document itself.
	const json* after = nullptr;  ///< The tree after: ownAfter, *before (a change of the live state only), or the
	                              ///< document itself.

	/// The tree before, if it may be moved from: built here, and not the one after too.
	[[nodiscard]] json* movableBefore() noexcept {
		return before == &ownBefore && after != before ? &ownBefore : nullptr;
	}
	/// The tree after, if it may be moved from: built here.
	[[nodiscard]] json* movableAfter() noexcept {
		if(after == &ownAfter) return &ownAfter;
		return after == &ownBefore ? &ownBefore : nullptr;
	}
	/// Whether the tree after is one a program built, not one of the documents.
	/// @param document The document before.
	/// @param newDocument The document after.
	[[nodiscard]] bool built(const json& document, const json& newDocument) const noexcept {
		return after != &document && after != &newDocument;
	}
};

/// A view of a tree, moved from when it may be.
/// @param movable The tree if it may be moved from, else nullptr.
/// @param tree The tree.
/// @param state The live state.
/// @return detail::view() of it.
json viewOf(json* movable, const json& tree, const json& state) {
	return movable ? detail::view(std::move(*movable), state) : detail::view(tree, state);
}

/// Takes out the empty "assets" a revision's operations made on their way (an asset added to a document
/// without any), unless the document had it.
/// @param after The view after the operations.
/// @param before The view before them.
void dropMadeAssets(json& after, const json& before) {
	const auto assets = after.find("assets");
	if(assets != after.end() && assets->is_object() && assets->empty() && !before.contains("assets"))
		after.erase("assets");
}

/// The document a view gives: the view, with the "state" section the document had.
/// @param view The view.
/// @param document The document.
/// @return The document.
json withStateOf(json view, const json& document) {
	if(document.contains("state")) view["state"] = document["state"];
	else view.erase("state");
	return view;
}

/// How many of a revision's first operations put back what an earlier document held: an undo's, but for the
/// operations it was given to run after it ("then").
/// @param revision The revision.
/// @param changes Its operations.
/// @return Their count, or 0 for a revision that is no undo.
std::size_t restoringOf(const json& revision, const json& changes) {
	const auto undo = revision.find("undo");
	if(undo == revision.end() || !undo->is_object() || !changes.is_array()) return 0;
	const auto then = undo->find("then");
	const std::size_t after = then != undo->end() && then->is_number_unsigned() ? then->get<std::size_t>() : 0U;
	return after < changes.size() ? changes.size() - after : 0U;
}

} // namespace

testing::StoreCount testing::lastStore() noexcept { return lastStoreCount(); }

/// The cache storeOnMain() keeps.
struct Repository::TreeCache {
	detail::TreeHash hash; ///< main's head's text, section by section.
};

void Repository::TreeCacheDeleter::operator()(TreeCache* cache) const noexcept { delete cache; }

Repository::Repository(const DocumentRules& rules, json document) : rules_(rules) {
	if(!rules_.upgrade(document).empty())
		affresco::log(
		    LogLevel::Info,
		    "AffrescoUI history: the screen was written for an older format version, read as the current one");
	rules_.validate(document);
	json builtTree;
	if(const json& shown = judged(document, builtTree); shown.contains("state"))
		state_ = expect::object(shown["state"], "state");

	Commit first;
	first.author = first.committer = "file";
	first.message = "original";
	first.time = detail::utcNow();
	main_.push_back(store(std::move(first), document, nullptr).id);
	document_ = std::move(document);
	built_ = std::move(builtTree);
}

/* Objects */

CommitInfo Repository::info(const Commit& c) {
	CommitInfo result{c.id, c.number, c.parents, c.author, c.committer, c.message, c.time, c.proposal, c.run};
	result.undo = c.undo;
	return result;
}

std::string Repository::describe(const Commit& c) {
	return "revision " + std::to_string(c.number) + " (" + c.id.substr(0, 7) + ")";
}

// The id covers everything that makes the commit what it is, the parents included, so it stands for its history
std::string Repository::idOf(const Commit& commit) {
	std::string object = "tree " + commit.tree + "\n";
	for(const std::string& parent : commit.parents) object += "parent " + parent + "\n";
	object += "author " + commit.author + "\ncommitter " + commit.committer + "\ntime " + commit.time + "\npatch " +
	          detail::sha256(commit.patch.dump()) + "\n";
	if(commit.proposal) object += "proposal " + std::to_string(commit.proposal) + "\n";
	if(!commit.run.is_null()) object += "run " + detail::sha256(commit.run.dump()) + "\n"; // only when it runs any
	if(commit.ownInput) object += "ownInput\n";
	if(commit.gesture) object += "gesture\n";
	if(!commit.undo.is_null()) object += "undo " + detail::sha256(commit.undo.dump()) + "\n"; // only for an undo
	object += "\n" + commit.message;
	return detail::sha256(object);
}

const Repository::Commit& Repository::store(Commit commit, const json& document, const json* parentDocument) {
	const std::string text = document.dump();
	lastStoreCount() = {.serialized = text.size(), .hashed = text.size()};
	commit.tree = detail::sha256(text);
	return keep(std::move(commit), document, parentDocument, nullptr);
}

// Main's head's text is kept by sections (keyed by its tree): a commit writes out and hashes again from its first
// changed section on; the tree is still sha256(document.dump()), the same bytes hashed in the same order
const Repository::Commit& Repository::storeOnMain(Commit commit, const json& document,
                                                  const std::vector<std::string>* sections) {
	const std::string& parentTree = objects_.at(commit.parents.front()).tree;
	std::optional<std::string> tree;
	lastStoreCount() = {};
	if(sections && sections->empty()) {
		tree = parentTree; // the live state only: the document is its parent's
	} else {
		if(!treeCache_) treeCache_.reset(new TreeCache());
		detail::TreeHash& cache = treeCache_->hash;
		if(sections) tree = cache.update(parentTree, document, *sections);
		if(!tree) tree = cache.fill(document);
		lastStoreCount() = {.serialized = cache.serialized(), .hashed = cache.hashed()};
	}
	if(verifyShortcuts_)
		if(const std::string full = detail::sha256(document.dump()); full != *tree)
			affresco::log(LogLevel::Error,
			              "store check: the tree " + *tree + " worked out by sections, but the document's is " + full);
	commit.tree = std::move(*tree);
	return keep(std::move(commit), document, &document_, sections);
}

// A commit keeps the delta from its first parent; every snapshotInterval-th along first parents keeps its document too
const Repository::Commit& Repository::keep(Commit commit, const json& document, const json* parentDocument,
                                           const std::vector<std::string>* sections) {
	commit.id = idOf(commit);
	if(const auto known = objects_.find(commit.id); known != objects_.end()) return known->second;

	if(!parentDocument) commit.delta = json();
	else if(!sections) commit.delta = detail::delta(*parentDocument, document);
	else commit.delta = sections->empty() ? json::array() : detail::delta(*parentDocument, document, *sections);
	if(verifyShortcuts_ && parentDocument && sections)
		if(const json full = detail::delta(*parentDocument, document); full != commit.delta)
			affresco::log(LogLevel::Error, "store check: the delta of " + describe(commit) +
			                                   " worked out by sections is " + commit.delta.dump() + ", but in full " +
			                                   full.dump());
	commit.sinceSnapshot = parentDocument ? objects_.at(commit.parents.front()).sinceSnapshot + 1 : 0;
	commit.snapshot.reset();
	if(!parentDocument || commit.sinceSnapshot >= snapshotInterval) {
		commit.snapshot = std::make_shared<const json>(document);
		commit.sinceSnapshot = 0;
	}
	const std::string id = commit.id;
	return objects_.emplace(id, std::move(commit)).first->second;
}

const Repository::Commit& Repository::find(const json& revision) const {
	if(revision.is_number_integer()) {
		const auto n = revision.get<long long>();
		if(n < 0 || std::cmp_greater_equal(n, main_.size()))
			fail("revision", "no revision " + std::to_string(n) + " (main is at revision " +
			                     std::to_string(main_.size() - 1) + ")");
		return objects_.at(main_[static_cast<std::size_t>(n)]);
	}
	if(!revision.is_string())
		fail("revision", R"(expected a revision number or a commit (an id, "HEAD~1", "main", "proposal/2"))");

	std::string name = revision.get<std::string>();
	const std::size_t back = stepsBack(name);
	const Commit* commit = &named(name);
	for(std::size_t i = 0; i < back; ++i) {
		if(commit->parents.empty()) fail("revision", "'" + revision.get<std::string>() + "' goes back past revision 0");
		commit = &objects_.at(commit->parents.front());
	}
	return *commit;
}

// "HEAD" or "main", "proposal/<n>", or a commit's id or the start of one
const Repository::Commit& Repository::named(const std::string& name) const {
	if(name == "HEAD" || name == "main") return mainHead();
	if(name.starts_with("proposal/")) {
		const auto id = digits(name.substr(9));
		const Proposal* proposal = id && *id <= 1'000'000 ? findProposal(static_cast<int>(*id)) : nullptr;
		if(!proposal) fail("revision", "no open proposal '" + name + "'");
		return objects_.at(proposal->head);
	}
	if(!idPrefix(name)) fail("revision", "unknown revision '" + name + "'");
	const Commit* commit = nullptr;
	for(const auto& [id, object] : objects_) {
		if(!id.starts_with(name)) continue;
		if(commit) fail("revision", "'" + name + "' is ambiguous: give more of the commit id");
		commit = &object;
	}
	if(!commit) fail("revision", "no commit '" + name + "'");
	return *commit;
}

Repository::Proposal* Repository::findProposal(int id) {
	const auto it = std::ranges::find(proposals_, id, &Proposal::id);
	return it == proposals_.end() ? nullptr : &*it;
}

const Repository::Proposal* Repository::findProposal(int id) const {
	const auto it = std::ranges::find(proposals_, id, &Proposal::id);
	return it == proposals_.end() ? nullptr : &*it;
}

void Repository::refreshBuilt() {
	json tree;
	static_cast<void>(judged(document_, tree));
	built_ = std::move(tree);
}

void Repository::documentChanged() {
	refreshBuilt();
	if(observer_) observer_->documentChanged();
}

void Repository::proposalsChanged() {
	if(observer_) observer_->proposalsChanged();
	onReviewChanged();
}

/* Checks */

const json& Repository::judged(const json& source, json& storage) const {
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass documents they hold
	if(!source.contains("program")) return source;
	std::optional<json> tree = rules_.built(source);
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass documents they hold
	if(!tree) return source;
	storage = std::move(*tree);
	return storage;
}

const json& Repository::rewriteProgramEdit(const json& operation, const json& view, json& storage) const {
	const auto path = operation.is_object() ? operation.find("path") : operation.end();
	const bool edit = operation.is_object() && path != operation.end() && path->is_string() &&
	                  path->get_ref<const std::string&>().starts_with("/program/");
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass operations they hold
	if(!edit) return operation;
	storage = operation;
	rules_.rewriteOperation(view, storage);
	return storage;
}

// Main's head's tree is kept (built_, committedBuilt_), so it isn't built again for each revision on it
const json& Repository::treeOf(const json& document, json& storage) const {
	const json* kept = &document == &document_                              ? &built_
	                   : showsPreview() && &document == &committedDocument_ ? &committedBuilt_
	                                                                        : nullptr;
	if(!kept) return judged(document, storage);
	const json& tree = kept->is_null() ? document : *kept;
	if(verifyShortcuts_) {
		json full;
		if(judged(document, full) != tree)
			affresco::log(LogLevel::Error, "build check: the tree kept for main's head isn't what it builds");
	}
	return tree;
}

// Each tree is copied only where two places keep it: one built here is moved into its view
const json* Repository::judgeProgram(Prepared& result, const json& document, const json& newDocument, json& after,
                                     bool sources) const {
	if(!document.contains("program") && !newDocument.contains("program")) return nullptr;
	Builds builds;
	builds.before = &treeOf(document, builds.ownBefore);
	const bool same = result.sections && result.sections->empty(); // only the live state: it builds what it built
	builds.after = same ? builds.before : &judged(newDocument, builds.ownAfter);
	if(json full; same && verifyShortcuts_ && judged(newDocument, full) != *builds.after)
		affresco::log(LogLevel::Error, "build check: a change of the live state only changed what the program builds");
	followProgramState(result.state, programStateOf(*builds.before), programStateOf(*builds.after),
	                   result.programState);

	json source = std::move(result.before);
	result.before = viewOf(builds.movableBefore(), *builds.before, source["state"]);
	if(sources) {
		result.sourceBefore = std::move(source);
		result.sourceAfter = std::move(after);
	}
	json* const movable = builds.movableAfter();
	const bool built = builds.built(document, newDocument); // else it builds nothing
	if(built && !result.documentKept) {                     // what the new version shows; null if it builds nothing
		result.built = movable ? std::move(*movable) : json(*builds.after);
		after = detail::view(result.built, result.state);
		return &result.built;
	}
	after = viewOf(movable, *builds.after, result.state);
	return built && !movable ? builds.after : nullptr;
}

std::string Repository::hintFor(const json& view, const std::string& path) const {
	const std::string hint = rules_.pathHint(view, path);
	return hint.empty() ? "" : " (" + hint + ")";
}

// The first path of a failed operation that finds nothing: "from" for a move or a copy, else "path"
std::string Repository::pathsHint(const json& view, const json& paths) const {
	for(const json& path : paths) {
		const json& written = path[0];
		const json& resolved = path[1];
		if(!written.is_string() || !resolved.is_string()) continue;
		if(const std::string hint = hintFor(view, written.get<std::string>()); !hint.empty())
			return " at " + resolved.get<std::string>() + hint;
	}
	return "";
}

// "#id/rest" -> the JSON Pointer of the node with that id + "/rest"
std::string Repository::resolvePath(const json& view, const std::string& path, const std::string& where) const {
	if(!path.starts_with('#')) return path;

	const std::size_t slash = path.find('/');
	const std::string id = path.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
	const auto pointer = rules_.findNode(view, id);
	if(!pointer) fail(where, "no node with id '" + id + "'" + hintFor(view, path));
	return *pointer + (slash == std::string::npos ? "" : path.substr(slash));
}

void Repository::checkParent(const json& revision) const {
	if(!revision.contains("parent")) return;
	const Commit& parent = find(revision["parent"]);
	if(parent.id != main_.back())
		fail("revision.parent", "conflict: based on " + describe(parent) + ", but main is at " + describe(mainHead()) +
		                            ": read the screen again");
}

// "set" becomes "replace" or "add"; nodes added without an id get one, in the commit too, so history and diffs
// always show it. An undo's put nodes back as they were: one that had no id gets none, nor the id of the node it
// takes the place of
json Repository::normalise(json& op, const json& written, const json& view, bool names) const {
	std::string kind = op.value("op", "");
	if(kind == "set") {
		kind = detail::locate(view, op["path"].get<std::string>()) ? "replace" : "add";
		op["op"] = kind;
	}
	if(names && (kind == "add" || kind == "replace") && op.contains("value") && op["path"].is_string())
		rules_.nameNodes(view, op["path"].get<std::string>(), kind == "replace", op["value"]);

	json stored = written;
	if(stored.value("op", "") == "set") stored["op"] = kind;
	if(op.contains("value")) stored["value"] = op["value"];
	return stored;
}

void Repository::apply(json& view, json op, const json& written, const std::string& where) const {
	// The paths as written ("#title/colr") for the hint, and resolved, to say where it failed: arrays said so, as two
	// pairs that begin with strings would make an object of them
	const json paths = json::array({json::array({written.value("from", json()), op.value("from", json())}),
	                                json::array({written.value("path", json()), op.value("path", json())})});
	try {
		detail::applyOperation(view, std::move(op), where);
	} catch(const json::exception& error) {
		fail(where, detail::reasonOf(error) + pathsHint(view, paths));
	}
}

// What a "test" reads isn't touched; what a "move" takes from is
void Repository::resolvePaths(json& op, const std::string& kind, const json& view, const std::string& where,
                              std::vector<std::string>& touches) const {
	for(const char* key : {"path", "from"}) {
		if(!op.contains(key)) continue;
		op[key] = resolvePath(view, expect::string(op[key], where + "." + key), where + "." + key);
		if(kind != "test" && (key == std::string_view("path") || kind == "move"))
			if(std::string touched = detail::area(rules_, view, op[key]);
			   std::ranges::find(touches, touched) == touches.end())
				touches.push_back(std::move(touched));
	}
}

// One operation at a time, on the document as rules see it ("/state" is the live state), so "#id" paths find nodes
// that earlier operations added or moved
void Repository::applyPatch(const json& patch, Prepared& result, json& after, detail::RevisionBudget& budget,
                            json& places, std::size_t restoring) const {
	for(std::size_t i = 0; i < patch.size(); ++i) {
		const std::string at = std::format("revision.patch[{}]", i);
		json rewritten;
		const json& asWritten = rewriteProgramEdit(patch[i], after, rewritten);
		json op = expect::object(asWritten, at);
		const std::string written = op.contains("path") && op["path"].is_string() ? op["path"].get<std::string>() : "";
		const std::string kind = op.contains("op") && op["op"].is_string() ? op["op"].get<std::string>() : "";
		const std::string where = std::format("{} ({} {})", at, kind, written);
		if(kind == "set")
			static_cast<void>(expect::string(op.value("path", json()), at + ".path")); // normalise reads it
		resolvePaths(op, kind, after, where, result.touches);
		// A document without assets has an empty "assets" section, which the first one adds to
		if(op.contains("path") && op["path"].is_string() && op["path"].get<std::string>().starts_with("/assets/") &&
		   !after.contains("assets"))
			after["assets"] = json::object();
		result.patch.push_back(normalise(op, asWritten, after, i >= restoring));
		json place = {{"op", op.value("op", "")}};
		for(const char* key : {"path", "from"})
			if(op.contains(key)) place[key] = op[key];
		places.push_back(std::move(place));
		budget.spend(after, op, where);
		apply(after, std::move(op), asWritten, where);
	}
}

void Repository::finishPrepared(Prepared& result, const json& document, json& after, const json& places,
                                const PrepareOptions& options) const {
	if(!after.is_object() || !after.contains("state") || !after["state"].is_object())
		fail("revision.patch", "the state must stay an object");
	dropMadeAssets(after, result.before);
	checkManifest(result.before, after); // every asset names bytes the history holds, of its size and type

	// The document keeps the "state" section it was loaded with; the live state is separate
	result.sections = sectionsOf(places);
	result.state = after["state"];
	const bool unchanged = result.sections && result.sections->empty();
	if(unchanged && options.keepUnchanged) {
		result.documentKept = true;
	} else if(unchanged) {
		result.document = document; // what the view holds of it, which only the live state changed in
	} else {
		result.document = withStateOf(after, document);
	}
	if(unchanged && verifyShortcuts_ && withStateOf(after, document) != document)
		affresco::log(LogLevel::Error, "build check: a change of the live state only changed the document");
	expectShallowEnough(result.before, after);
	detail::expectNarrowEnough(result.before, after);

	const json& newDocument = result.documentKept ? document : result.document;
	const json* built = judgeProgram(result, document, newDocument, after, options.sources);
	judgeChange(result.before, after, changeFrom(places, result.programState)); // with the live state
	rules_.validateBuilt(newDocument, built);
	result.after = std::move(after);
}

Repository::Prepared Repository::prepare(const json& patch, const json& document, const json& state) const {
	return prepare(patch, document, state, PrepareOptions{});
}

Repository::Prepared Repository::prepare(const json& patch, const json& document, const json& state,
                                         const PrepareOptions& options) const {
	if(!patch.is_array()) fail("revision.patch", "expected a JSON Patch array");
	rules_.checkRevision(patch); // before any of it is applied

	detail::RevisionBudget budget(patch); // before any work: a peer's revision may be made to be slow
	Prepared result;
	result.before = detail::view(document, state);
	json after = result.before;
	json places = json::array();
	applyPatch(patch, result, after, budget, places, options.restoring);
	finishPrepared(result, document, after, places, options);
	return result;
}

/* Changes */

// The observer refusing the new version rolls everything back
// The files on disk keep what they were written as: the upgrade is one more commit on top
void Repository::upgradeHead(json upgraded) {
	Commit commit;
	commit.author = commit.committer = "format";
	commit.message = "format version 2";
	commit.time = detail::utcNow();
	commit.patch = detail::delta(document_, upgraded);
	commit.parents.push_back(main_.back());
	commit.number = mainHead().number + 1;
	main_.push_back(store(std::move(commit), upgraded, &document_).id);
	document_ = std::move(upgraded);
}

const Repository::Commit& Repository::land(Commit commit, json document, json state) {
	Prepared next;
	next.document = std::move(document);
	next.state = std::move(state);
	return landRevision(std::move(commit), next, false);
}

DocumentChange Repository::changeOf(const Commit& commit, const Prepared& next) {
	if(!commit.undo.is_null() || commit.message.starts_with("Restore ")) return {}; // everything
	return changeFrom(commit.patch, next.programState);
}

DocumentChange Repository::changeFrom(const json& patch, const std::vector<std::string>& programState) {
	DocumentChange change;
	change.everything = false;
	const auto add = [&change](const json& place) {
		if(!place.is_string()) return;
		const std::string& text = place.get_ref<const std::string&>();
		if(text == "/state" || text.starts_with("/state/")) change.state.push_back(text.substr(6)); // in the state
		else change.document.push_back(text);
	};
	for(const json& operation : patch) {
		add(operation.value("path", json()));
		if(operation.value("op", json()) == "move") add(operation.value("from", json())); // a copy's source stays
	}
	change.state.insert(change.state.end(), programState.begin(), programState.end());
	describeSections(change);
	return change;
}

void Repository::documentChangedWith(const DocumentChange& change) {
	if(observer_) observer_->documentChangedWith(change);
}

void Repository::announceLanded(DocumentChange& change, Prepared& next, bool described, const json* oldDocument,
                                const json& oldBuilt) {
	if(!oldDocument) {
		change.before = &document();
	} else {
		if(described) built_ = std::move(next.built);
		else refreshBuilt();
		const json& shownBefore = oldBuilt.is_null() ? *oldDocument : oldBuilt;
		if(described && !(oldBuilt.is_null() && built_.is_null())) describeDocument(change, shownBefore, document());
		change.before = &shownBefore;
	}
	documentChangedWith(change);
}

// The trees of before live until the observer returns: it may compare what it kept with them
const Repository::Commit& Repository::landRevision(Commit commit, Prepared& next, bool described) {
	// an import's revisions say everything: the observer hears each of them, then the import as a whole
	DocumentChange change = described && !importing_ ? changeOf(commit, next) : DocumentChange{};
	const bool sameDocument = !change.everything && change.document.empty(); // a change of the live state only
	endPreview();
	if(next.documentKept && !sameDocument) { // said to change the document, which is what it was: as a new one
		next.document = document_;
		next.built = built_;
		next.documentKept = false;
	}
	commit.parents.insert(commit.parents.begin(), main_.back());
	commit.number = mainHead().number + 1;
	recordStateChange(commit, state_, next.state);
	const json& newDocument = next.documentKept ? document_ : next.document;
	const Commit& stored = described && !importing_
	                           ? storeOnMain(std::move(commit), newDocument, sectionsIn(next.sections))
	                           : store(std::move(commit), newDocument, &document_);

	main_.push_back(stored.id);
	json oldState = std::exchange(state_, std::move(next.state));
	json oldDocument, oldBuilt;
	if(!sameDocument) {
		oldDocument =
		    std::exchange(document_, std::move(next.document)); // moved, never copied: the commit keeps a delta
		oldBuilt = std::exchange(built_, json());
	}
	try {
		announceLanded(change, next, described, sameDocument ? nullptr : &oldDocument, oldBuilt);
	} catch(const DocumentError&) {
		main_.pop_back();
		state_ = std::move(oldState);
		if(!sameDocument) {
			document_ = std::move(oldDocument);
			built_ = std::move(oldBuilt);
		}
		documentChanged(); // everything: the observer may have kept part of the refused version
		throw;
	}
	if(!importing_) {
		const bool rebased = rebaseProposals();
		saveHistory(); // before anyone hears of it
		onCommit(info(stored));
		if(rebased) proposalsChanged();
	}
	return stored;
}

std::optional<std::string> Repository::commit(const json& revision) {
	if(forward_ && !following_) {
		const RevisionResult taken = forward_(revision);
		return taken.status == RevisionStatus::Rejected ? std::optional(taken.error) : std::nullopt;
	}
	try {
		expect::object(revision, "revision");
		const std::string author = detail::authorOf(revision);
		if(revision.contains("undo")) checkUndo(revision, author);
		checkParent(revision);
		StagedBlobs staged(blobs_);
		const json run = runOf(revision);
		const json changes = changesOf(revision, staged);
		Prepared next = prepare(changes, mainDocument(), committedState(),
		                        {.keepUnchanged = true, .restoring = restoringOf(revision, changes)});
		if(!run.is_null()) rules_.checkRun(next.after, run);
		if(!following_)
			if(const Verdict verdict = evaluate(next.before, next.after, author, false);
			   verdict.kind == Verdict::Kind::Deny)
				fail("revision", verdict.reason);

		Commit c;
		c.author = c.committer = author;
		c.message = detail::messageOf(revision);
		c.time = detail::utcNow();
		c.patch = std::move(next.patch);
		c.run = run;
		c.ownInput = ownInput_;
		c.gesture = gesture_;
		c.undo = revision.value("undo", json());
		landRevision(std::move(c), next);
		staged.keep();
	} catch(const DocumentError& error) {
		return error.what();
	}
	return std::nullopt;
}

std::optional<std::string> Repository::commitOwnInput(const json& revision) {
	const auto patch = revision.find("patch");
	if(!revision.is_object() || patch == revision.end() || !patch->is_array())
		return "revision: the person's own change is a patch of the program";
	for(const json& op : *patch) {
		const bool inside = op.is_object() && op.contains("path") && op["path"].is_string() &&
		                    op["path"].get_ref<const std::string&>().starts_with("/program/");
		if(!inside || op.contains("from")) return "revision: the person's own change only reaches /program/";
	}
	ownInput_ = true;
	try {
		std::optional<std::string> refused = commit(revision);
		ownInput_ = false;
		return refused;
	} catch(...) {
		ownInput_ = false;
		throw;
	}
}

std::optional<std::string> Repository::commitGesture(const json& revision) {
	const bool was = std::exchange(gesture_, true);
	try {
		std::optional<std::string> refused = commit(revision);
		gesture_ = was;
		return refused;
	} catch(...) {
		gesture_ = was;
		throw;
	}
}

RevisionResult Repository::proposeGesture(const json& revision) {
	const bool was = std::exchange(gesture_, true);
	try {
		RevisionResult result = propose(revision);
		gesture_ = was;
		return result;
	} catch(...) {
		gesture_ = was;
		throw;
	}
}

void Repository::judgeChange(const json& before, const json& after, const DocumentChange& change) const {
	if(following_) return; // judged where it landed first
	if(ownInput_) rules_.checkOwnChange(before, after);
	else rules_.checkChangeWith(before, after, change);
}

RevisionResult Repository::submit(const json& revision) {
	return forward_ ? forward_(revision) : submitRevision(revision, false, {});
}

RevisionResult Repository::propose(const json& revision) {
	return forward_ ? forward_(revision) : submitRevision(revision, true, {});
}

RevisionResult Repository::submitRevision(const json& revision, bool alwaysReview, const Opening& opening) {
	const int number = mainHead().number;
	try {
		expect::object(revision, "revision");
		if(alwaysReview && revision.contains("proposal")) fail("revision.proposal", "it opens a proposal of its own");
		// Evidence is what the host draws and plays itself: an author naming any of it is trying to fake it
		for(const char* key : {"evidence", "behaviour"})
			if(revision.contains(key)) fail(std::string("revision.") + key, "the host gathers it itself");
		const std::string author = detail::authorOf(revision);
		StagedBlobs staged(blobs_); // what its assets bring: gone again unless it lands or is proposed
		const json changes = changesOf(revision, staged);
		checkReadable(changes, author);
		if(revision.contains("undo")) checkUndo(revision, author); // before a push: an undo is never pushed
		if(revision.contains("proposal")) {
			RevisionResult pushed = push(revision, author, changes);
			staged.keep();
			return pushed;
		}

		checkParent(revision);
		const json run = runOf(revision);
		Prepared next = prepare(changes, mainDocument(), committedState(),
		                        {.keepUnchanged = true, .restoring = restoringOf(revision, changes)});
		if(!run.is_null()) rules_.checkRun(next.after, run);
		const Verdict verdict = evaluate(next.before, next.after, author, true, run);

		if(verdict.kind == Verdict::Kind::Deny) fail("revision", verdict.reason);

		// An undo that takes out what later changes built, or rebuilds one, is the person's choice: always proposed
		const bool undoReviewed = undoNeedsReview(revision.value("undo", json())) && !mayTakeOut(author);
		if(verdict.kind == Verdict::Kind::Ask || alwaysReview || undoReviewed) {
			const std::string channel = detail::channelOf(author);
			if(std::ranges::count_if(proposals_, [&](const Proposal& p) {
				   return detail::channelOf(p.author) == channel;
			   }) >= static_cast<std::ptrdiff_t>(maxOpenProposals))
				return {RevisionStatus::Rejected,
				        number,
				        {},
				        0,
				        "too many open proposals from '" + channel +
				            "': wait for the reviewer, or push to one of them"};

			Proposal proposal;
			proposal.id = nextProposal_;
			proposal.author = author;
			proposal.message = detail::messageOf(revision);
			proposal.time = detail::utcNow();
			proposal.base = proposal.head = main_.back();
			proposal.leftOut = opening.leftOut;
			proposal.personOnly = opening.personOnly;
			extend(proposal, revision, author, changes);
			++nextProposal_;
			proposals_.push_back(std::move(proposal));
			staged.keep();
			saveHistory();
			proposalsChanged();
			return {RevisionStatus::Proposed, number, proposals_.back().head, proposals_.back().id, {}};
		}

		Commit c;
		c.author = c.committer = author;
		c.message = detail::messageOf(revision);
		c.time = detail::utcNow();
		c.patch = std::move(next.patch);
		c.run = run;
		c.undo = revision.value("undo", json());
		const Commit& landed = landRevision(std::move(c), next);
		staged.keep();
		return {RevisionStatus::Applied, landed.number, landed.id, 0, {}};
	} catch(const DocumentError& error) {
		return {RevisionStatus::Rejected, number, {}, 0, error.what()};
	}
}

// As submit() judges a new revision, on main's head; one that can't apply is denied, with the reason
Repository::Judgement Repository::judge(const json& revision) const {
	try {
		expect::object(revision, "revision");
		const std::string author = detail::authorOf(revision);
		StagedBlobs staged(blobs_); // a judgement keeps nothing
		const json changes = changesOf(revision, staged);
		checkReadable(changes, author);
		const json run = runOf(revision);
		const Prepared next = prepare(changes, mainDocument(), committedState());
		if(!run.is_null()) rules_.checkRun(next.after, run);
		const Verdict verdict = evaluate(next.before, next.after, author, true, run);
		static constexpr std::array<const char*, 3> decisions = {"allow", "ask", "deny"};
		return {decisions.at(static_cast<std::size_t>(verdict.kind)), verdict.reason};
	} catch(const DocumentError& error) {
		return {"deny", error.what()};
	}
}

} // namespace affresco::vcs
