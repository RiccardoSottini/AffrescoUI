/// @file
/// @brief Fuzzes a revision submitted to a vcs::Repository loaded with the JSON template, as a peer's "revision"
/// message is: compact edits or JSON Patch, judged by the template's permission rules; the same revision on a
/// document that holds a program, whose every edit is built; and on one whose feature holds a program too, for the
/// revisions that add, change and remove `/features/<name>` records with programs.
///
/// Besides not crashing, the rules VERSION_CONTROL.md promises must hold:
/// - a revision that isn't applied changes nothing (revisions are atomic);
/// - one that is applied, directly or once a reviewer accepts it, is undone exactly by reverting it;
/// - in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`), no "store check" or "build check" error: a commit stored, and a
///   revision judged, from what was kept of main's head agree with the full work.

#include "Fuzz.hpp"

#include <affresco/format/Rules.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <string>
#include <string_view>

using affresco::json;
using affresco::RevisionStatus;

namespace {

/// @brief A document and its state, to compare with later.
struct Snapshot {
	std::string document; ///< The document, as JSON text (so the order of keys counts).
	std::string state;    ///< The live state, likewise.
	int head;             ///< main's revision number.

	/// @brief Takes one.
	/// @param repository The repository.
	explicit Snapshot(const affresco::vcs::Repository& repository)
	    : document(repository.document().dump()), state(repository.state().dump()), head(repository.head().number) {}

	/// @brief Tells whether two snapshots hold the same values, whatever the order of their keys.
	/// @param other Another snapshot.
	/// @return true if the documents and the states are equal.
	[[nodiscard]] bool sameValues(const Snapshot& other) const {
		return nlohmann::json::parse(document) == nlohmann::json::parse(other.document) &&
		       nlohmann::json::parse(state) == nlohmann::json::parse(other.state);
	}
};

/// @brief Submits a revision as a Session does: a malformed one is refused.
/// @param repository The repository.
/// @param revision The revision.
/// @return What happened.
affresco::RevisionResult submit(affresco::vcs::Repository& repository, const json& revision) {
	try {
		return repository.submit(revision);
	} catch(const json::exception& error) {
		return {RevisionStatus::Rejected, repository.head().number, {}, 0, error.what()};
	}
}

/// @brief Reverts main's head as the reviewer, and checks that this brings back what was there before it.
/// @param repository The repository, its head just applied.
/// @param before The repository before that.
void checkRevert(affresco::vcs::Repository& repository, const Snapshot& before) {
	json revert;
	try {
		revert = repository.revertRevision("HEAD", "studio");
	} catch(const affresco::DocumentError&) {
		return; // e.g. the commit changed nothing
	}
	if(submit(repository, revert).status != RevisionStatus::Applied) return; // e.g. a deny rule: refused both ways
	if(!Snapshot(repository).sameValues(before)) affresco::fuzz::broken("reverting a commit restores what it changed");
}

/// @brief A program with something of each kind of definition, for the revisions on `/program/...`.
constexpr const char* kProgram = R"lisp(
(defn save "Reaches outside." [] (call "x"))
(defn helper "Only a function." [n] (inc n))
(def rooms "A value." [1 2])
(defmacro twice "A macro." [x] `(do ~x ~x))
(defcommand go "A command." :title "Go" [] (helper 1))
(defcustom size 3 "A setting." :type integer)
(defkey "mod+g" go)
(defhook after-go "A hook point.")
(add-hook after-go helper)
(remove-hook after-go save)
(advice helper :before go)
(defscreen main :state {:n 1} :permissions {:allow ["studio"] :reviewers ["studio"]} (column#list (label#a :text "A")))
)lisp";

/// @brief A feature's record that holds a program, for the revisions on `/features/...`: its own state, a function and
/// a command; the revisions add what reaches a step it may not run, for the run-time check (Programs::checkStep()).
constexpr const char* kFeature = R"json({
  "release": "1.0.0", "source": "revision", "enabled": true, "order": 0,
  "provides": {"program": {"feature.lisp": {
    "state.tally": "(defstate tally {:n 0} \"Its state.\")",
    "tally-bump": "(defn tally-bump \"Counts.\" [] (set \"state.tally.n\" 1))",
    "tally.go": "(defcommand tally.go \"Counts.\" :title \"Tally\" [] (tally-bump))"}}}})json";

/// @brief The program's document with a feature whose record holds a program.
/// @return It.
json featureDocument() {
	json document = affresco::lisp::sourceDocument(kProgram, "app.lisp");
	document["features"]["tally"] = json::parse(kFeature);
	return document;
}

/// @brief Submits a revision to a repository, and checks what VERSION_CONTROL.md promises of it.
/// @param repository The repository, which it changes.
/// @param revision The revision.
void judge(affresco::vcs::Repository& repository, const json& revision) {
	const Snapshot before(repository);
	const affresco::RevisionResult result = submit(repository, revision);

	if(result.status != RevisionStatus::Applied) {
		const Snapshot after(repository);
		if(after.document != before.document || after.state != before.state || after.head != before.head)
			affresco::fuzz::broken("a revision that isn't applied changes nothing");
	}
	if(result.status == RevisionStatus::Proposed) {
		static_cast<void>(repository.proposalDiff(result.proposal));
		if(repository.accept(result.proposal, {"studio", result.commit, false})) return; // e.g. its own author
	}
	if(result.status != RevisionStatus::Rejected) {
		static_cast<void>(repository.diff(0, "HEAD"));
		static_cast<void>(repository.programAuthors());
		checkRevert(repository, before);
	}
}

} // namespace

/// @brief Silences the log before the first input, but for a "store check" or "build check" error, and turns verify
/// mode on.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int*, char***) {
	affresco::setLogSink([](affresco::LogLevel, std::string_view message) {
		if(message.contains("store check")) affresco::fuzz::broken("a commit stored by sections is stored as in full");
		if(message.contains("build check")) affresco::fuzz::broken("what is kept of a build is what a build gives");
	});
	::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1); // every repository made checks its shorter ways in full too
	return 0;
}

/// @brief libFuzzer's entry point: the input is the revision's JSON text.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	json revision;
	try {
		revision = affresco::parseUntrusted(affresco::fuzz::text(data, size));
	} catch(const std::exception&) {
		return 0; // not JSON: refused before it reaches version control (json.cpp fuzzes that)
	}

	static const affresco::format::Rules rules;
	// A new one each time: inputs don't add up. An edit of a program is judged on the program alone, which costs far
	// less
	if(!affresco::fuzz::text(data, size).contains("/program")) {
		affresco::vcs::Repository repository(rules, affresco::fuzz::jsonTemplate());
		judge(repository, revision);
	}
	affresco::vcs::Repository program(rules, affresco::lisp::sourceDocument(kProgram, "app.lisp"));
	judge(program, revision);
	// Installing, changing and removing a feature's program, judged as a change of its definitions
	if(affresco::fuzz::text(data, size).contains("/features")) {
		static const json withFeature = featureDocument();
		affresco::vcs::Repository features(rules, withFeature);
		judge(features, revision);
	}
	return 0;
}
