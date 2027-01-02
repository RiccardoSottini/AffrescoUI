/// @file
/// format::Rules (Rules.hpp): validating documents and revisions, judging changes before they land (the
/// state-only shortcut, capabilities, controls, references), and their findings, review lines and impact.

#include "affresco/document/Rules.hpp"
#include "affresco/document/Devices.hpp"

#include "affresco/document/Migrate.hpp"
#include "affresco/document/NodeIds.hpp"

#include "Checker.hpp"
#include "Composition.hpp"
#include "ContributionPoints.hpp"
#include "DataRules.hpp"
#include "LensNodes.hpp"
#include "SectionRegistry.hpp"
#include "ServiceRules.hpp"
#include "Limits.hpp"
#include "ProgramRules.hpp"
#include "RulesControl.hpp"
#include "RulesMemo.hpp"
#include "RunRules.hpp"
#include "CommandArguments.hpp"
#include "StateTypes.hpp"

#include <affresco/core/Portable.hpp>
#include <affresco/lisp/Document.hpp>

#include <array>
#include <exception>
#include <format>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <typeinfo>
#include <utility>

namespace affresco::format {

using expect::fail;

namespace {

/// The most findings a rejected revision lists; it says how many more there are.
constexpr std::size_t maxListed = 10;

/// The screen a document builds: itself, or composed with its features (Composition.hpp), its program then the
/// one that runs: the app's own and the files of the features composition merged (lisp::effectiveProgram()).
/// @param document The document.
/// @param storage Holds the composed screen when there is one.
/// @return The screen.
const json& screenOf(const json& document, json& storage) {
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): callers pass documents they hold
	if(!needsComposition(document)) return document;
	Composition composed = compose(document);
	storage = std::move(composed.screen);
	if(!composed.merged.empty() && storage.contains("program"))
		storage["program"] = lisp::effectiveProgram(document, composed.merged);
	return storage;
}

/// The state a document is checked against.
/// @param document The document, with the live state as its "state".
/// @return Its state, or an empty object.
const json& stateOf(const json& document) {
	static const json none = json::object();
	const auto it = document.find("state");
	return it != document.end() ? *it : none;
}

/// Says which type a mismatch breaks, for its message.
/// @param mismatch The mismatch, at "state.<key>..." .
/// @return " (stateTypes.<key>)".
std::string typeNote(const Mismatch& mismatch) {
	const std::string_view place = std::string_view(mismatch.place).substr(std::string_view("state.").size());
	return " (stateTypes." + std::string(place.substr(0, place.find_first_of(".["))) + ")";
}

/// Rejects a revision for the findings it brings, listing at most maxListed of them.
/// @param added The findings the revision brings.
/// @throws DocumentError If there are any.
void failOnFindings(const std::vector<Finding>& added) {
	if(added.empty()) return;
	std::string message = "the checker found:";
	for(std::size_t i = 0; i < added.size() && i < maxListed; ++i) message += (i ? "; " : " ") + added[i].text();
	if(added.size() > maxListed) message += "; and " + std::to_string(added.size() - maxListed) + " more";
	fail("revision", message);
}

/// Refuses a document larger than maxDocumentBytes without its "state", or whose "state" is larger than
/// maxStateBytes.
/// @param document The document.
/// @throws DocumentError If it is.
void checkDocumentSize(const json& document) {
	std::size_t bytes = 0;
	for(const auto& [key, value] : document.items())
		if(key != "state") bytes += key.size() + approximateBytes(value, maxDocumentBytes);
	if(bytes > maxDocumentBytes)
		fail("", "the screen is larger than " + std::to_string(maxDocumentBytes >> 20) + " MiB of JSON");
	if(approximateBytes(stateOf(document), maxStateBytes) > maxStateBytes)
		fail("state", "larger than " + std::to_string(maxStateBytes >> 20) + " MiB of JSON");
}

/// Refuses a revision after which the live state is larger than maxStateBytes, and larger than before.
/// @param before The document with the live state in "state", before the revision.
/// @param after The same, after it.
/// @throws DocumentError If it would be.
void checkStateSize(const json& before, const json& after) {
	const std::size_t now = approximateBytes(stateOf(after), maxStateBytes);
	if(now > maxStateBytes && now > approximateBytes(stateOf(before)))
		fail("revision", "the state would be larger than " + std::to_string(maxStateBytes >> 20) + " MiB of JSON");
}

/// A state key's value and declared type before a revision.
/// @param before The document with the live state in "state", before the revision.
/// @param key The key.
/// @return Its value and its type; nullptr for one it didn't have.
std::pair<const json*, const json*> typedBefore(const json& before, const std::string& key) {
	const json& state = stateOf(before);
	const auto value = state.find(key);
	const auto types = before.find("stateTypes");
	const json* type = nullptr;
	if(types != before.end() && types->is_object())
		if(const auto it = types->find(key); it != types->end()) type = &*it;
	return {value == state.end() ? nullptr : &*value, type};
}

/// Refuses a revision after which the live state matches its types less than before: a value that no longer
/// matches, or a type the state doesn't match. Mismatches that were there before don't block it.
/// @param before The document with the live state in "state", before the revision.
/// @param after The same, after it.
/// @throws DocumentError If it brings a mismatch.
void checkTypedState(const json& before, const json& after) {
	const auto types = after.find("stateTypes");
	if(types == after.end() || !types->is_object()) return;
	const json& state = stateOf(after);
	// Cost follows the change: a key whose value and type are as before matches as it did
	for(const auto& [key, type] : types->items()) {
		const auto value = state.find(key);
		if(value == state.end()) continue;
		const auto [oldValue, oldType] = typedBefore(before, key);
		if(oldValue && oldType && *oldType == type && *oldValue == *value) continue;
		const std::optional<Mismatch> now = typeMismatch(*value, type, "state." + key);
		if(now && !(oldValue && oldType && typeMismatch(*oldValue, *oldType, "state." + key)))
			fail("revision", "the state wouldn't match its types: " + now->text() + typeNote(*now));
	}
}

/// Refuses a revision that changes what can control changes (controlsIn()).
/// @throws DocumentError Always.
[[noreturn]] void failControlsChanged() {
	fail("revision", "permission denied: revisions can't add, change or move accept, reject, preview, endPreview, "
	                 "restore, revert, undo, patch, call, send, connect or respond steps, nor run an action that has "
	                 "them, a native action or a computed one");
}

/// What a judge did, to compare a shortcut with the full judge: "passes", or what it threw and its message.
/// @param error What it threw, or null.
/// @return The text.
std::string outcomeText(const std::exception_ptr& error) {
	if(!error) return "passes";
	try {
		std::rethrow_exception(error);
	} catch(const DocumentError& thrown) {
		return std::string("refuses: ") + thrown.what();
	} catch(const std::exception& thrown) {
		return std::string("throws ") + typeid(thrown).name() + ": " + thrown.what();
	} catch(...) {
		return "throws something else";
	}
}

/// Runs a shortcut and the full judge it stands for, in verify mode: both must pass, or throw the same.
/// @param what Which shortcut, for the message.
/// @param shortcut The shortcut.
/// @param full The full judge.
/// @throws std::logic_error "rules verify: ..." If they disagree; otherwise what the shortcut threw, if anything.
void verified(const char* what, const std::function<void()>& shortcut, const std::function<void()>& full) {
	std::exception_ptr fast, slow;
	try {
		shortcut();
	} catch(...) {
		fast = std::current_exception();
	}
	try {
		full();
	} catch(...) {
		slow = std::current_exception();
	}
	if(const std::string said = outcomeText(fast), meant = outcomeText(slow); said != meant)
		throw std::logic_error(std::string("rules verify: ") + what + ": the shortcut " + said + ", the full judge " +
		                       meant);
	if(fast) std::rethrow_exception(fast);
}

} // namespace

Rules::Rules() : sections_(builtInSections()), verify_(environmentVariable("AFFRESCOUI_VERIFY_UPDATES") == "1") {}

namespace {

/// The lines for people of a migration's rewrites.
/// @param rewrites The rewrites.
/// @return Their messages.
std::vector<std::string> linesOf(const std::vector<Rewrite>& rewrites) {
	std::vector<std::string> lines;
	lines.reserve(rewrites.size());
	for(const Rewrite& rewrite : rewrites) lines.push_back(rewrite.message);
	return lines;
}

} // namespace

std::vector<std::string> Rules::upgrade(json& document) const { return linesOf(migrate(document)); }

std::vector<std::string> Rules::upgradeRevision(json& patch) const { return linesOf(migratePatch(patch)); }

void Rules::checkRevision(const json& patch) const {
	if(patch.is_array() && patch.size() > maxRevisionOperations)
		fail("revision.patch", std::to_string(patch.size()) + " operations, more than the " +
		                           std::to_string(maxRevisionOperations) + " a revision may have");
	if(approximateBytes(patch, maxRevisionBytes) > maxRevisionBytes)
		fail("revision.patch",
		     "more than " + std::to_string(maxRevisionBytes >> 20) + " MiB of JSON, more than a revision may have");
}

// The document's own "state" must match its types; the live state is checked by checkChange() and findings()
void Rules::validate(const json& document) const {
	// A document that passed passes again: the same document, judged by the same rules (a state-only change's)
	if(!memos_.memo().knowsValid(document, memos_.generation())) {
		validateInFull(document);
		memos_.memo().rememberValid(document, memos_.generation());
	} else if(verify_) {
		verified("a document validated before", [] {}, [&] { validateInFull(document); });
	}
}

void Rules::validateInFull(const json& document) const {
	const std::shared_ptr<const json> built = lisp::hasProgram(document) ? builtTree(document) : nullptr;
	const json& doc = built ? *built : document; // what a program builds is judged like any document
	sections_->validate(doc);
	checkDocumentSize(doc);
	// As written, then as built: a program can spell a name its text doesn't hold ("\u0049", `(str "lens" "Set")`).
	// The layer answers only its own calls and roots as it runs, too
	if(const std::optional<LensNameProblem> lens = lensNameProblem(document)) fail(lens->place, lens->problem);
	if(built)
		if(const std::optional<LensNameProblem> lens = lensNameProblem(*built)) fail(lens->place, lens->problem);
	json composed;
	if(needsComposition(doc)) { // its features must fit, and what they merge must be valid too
		composed = composeOrFail(doc);
		sections_->validate(composed);
	}
	const json& screen = composed.is_null() ? doc : composed;
	if(const std::optional<std::string> problem = devicePlacesProblem(screen)) {
		const std::size_t colon = problem->find(": ");
		fail(problem->substr(0, colon), problem->substr(colon + 2));
	}
	checkDataDocument(screen);       // queries read declared collections and fields
	checkCommandArgumentsOf(screen); // typed, and the parameters of the function a command runs
	const std::vector<Mismatch> mismatches = stateMismatches(screen, stateOf(screen));
	if(!mismatches.empty()) fail(mismatches.front().place, mismatches.front().problem + typeNote(mismatches.front()));
}

// In root, then screens, templates and components (NodeIds.hpp), then the features' views (Composition.hpp)
std::optional<std::string> Rules::findNode(const json& doc, std::string_view nodeId) const {
	if(auto found = findNodeWithId(doc, nodeId)) return found;
	return findFeatureNode(doc, nodeId);
}

namespace {

/// Reads "permissions.review" (checked by the permissions section).
/// @param review The value, or null.
/// @return The policy; the defaults where a key is missing.
ReviewPolicy reviewPolicyOf(const json& review) {
	ReviewPolicy policy;
	if(!review.is_object()) return policy;
	policy.approvals = review.value("approvals", 1);
	policy.behaviourApprovals = review.value("behaviourApprovals", 0);
	policy.grantsLast = review.value("grantsLast", std::string());
	// A named copy: before C++23 (P2718) a temporary in the range expression ends before the loop's body
	for(const json owners = review.value("owners", json::object()); const auto& [pattern, names] : owners.items())
		policy.owners.emplace_back(pattern, names.get<std::vector<std::string>>());
	return policy;
}

/// Reads a list of permission rules, such as "permissions.allow" (checked by the permissions section).
/// @param section "permissions".
/// @param key The list's key.
/// @param into Gets the rules.
void readRules(const json& section, const char* key, std::vector<PermissionRule>& into) {
	for(const json& text : section.value(key, json::array()))
		if(const auto rule = parsePermissionRule(text.get<std::string>())) into.push_back(*rule);
}

/// Reads "permissions" (checked by the permissions section).
/// @param section Its value, an object.
/// @param result Gets its rules, reviewers and review policy.
void readPermissions(const json& section, Permissions& result) {
	result.configured = true;
	readRules(section, "allow", result.allow);
	readRules(section, "ask", result.ask);
	readRules(section, "deny", result.deny);
	for(const json& name : section.value("reviewers", json::array()))
		result.reviewers.push_back(name.get<std::string>());
	result.review = reviewPolicyOf(section.value("review", json()));
	result.run = readRunRules(section.value("run", json()));
}

/// Denies every node with "locked": true to everyone, in a node and its children.
/// @param node The node (its depth is bounded by the parser's).
/// @param deny Gets a rule for each.
void denyLocked(const json& node, std::vector<PermissionRule>& deny) {
	if(!node.is_object()) return;
	if(node.contains("locked") && node["locked"] == true && node.contains("id") && node["id"].is_string())
		if(auto rule = parsePermissionRule("*(#" + node["id"].get<std::string>() + ")"))
			deny.push_back(std::move(*rule));
	if(node.contains("children") && node["children"].is_array())
		for(const json& child : node["children"]) denyLocked(child, deny);
}

} // namespace

// "permissions" as rules, plus every node with "locked": true denied to everyone, in root and in each form
Permissions Rules::permissions(const json& doc) const {
	Permissions result;
	if(doc.contains("permissions") && doc["permissions"].is_object()) readPermissions(doc["permissions"], result);
	if(doc.contains("root")) denyLocked(doc["root"], result.deny);
	for(const char* section : {"screens", "templates", "overlays"})
		if(doc.contains(section) && doc[section].is_object())
			for(const auto& [name, node] : doc[section].items()) denyLocked(node, result.deny);
	if(doc.contains("forms") && doc["forms"].is_object()) // a form's tree is checked like root
		for(const auto& [name, form] : doc["forms"].items())
			if(form.is_object() && form.contains("node")) denyLocked(form["node"], result.deny);
	return result;
}

// On the composed screens: what a feature brings is checked as if the app had it
void Rules::checkChange(const json& rawBefore, const json& rawAfter) const { judgeChange(rawBefore, rawAfter, true); }

void Rules::checkOwnChange(const json& rawBefore, const json& rawAfter) const {
	judgeChange(rawBefore, rawAfter, false);
}

void Rules::judgeChange(const json& rawBefore, const json& rawAfter, bool scanControls) const {
	if(!stateOnly(rawBefore, rawAfter, scanControls)) {
		judgeInFull(rawBefore, rawAfter, scanControls);
		if(!needsComposition(rawAfter) && sameButState(rawBefore, rawAfter))
			memos_.memo().rememberStateOnlyPasses(rawAfter, scanControls, memos_.generation());
		return;
	}
	if(!verify_) return judgeStateChange(rawBefore, rawAfter, scanControls);
	verified(
	    "a change of the state only", [&] { judgeStateChange(rawBefore, rawAfter, scanControls); },
	    [&] { judgeInFull(rawBefore, rawAfter, scanControls); });
}

bool Rules::stateOnly(const json& rawBefore, const json& rawAfter, bool scanControls) const {
	// Composition reads the state (a feature's "when"): a composed document's judges may change with it
	return !needsComposition(rawBefore) && !needsComposition(rawAfter) && sameButState(rawBefore, rawAfter) &&
	       memos_.memo().knowsStateOnlyPasses(rawAfter, scanControls, memos_.generation());
}

// Every judge but the state's reads the document without its state, and judged it so (stateOnly()): each would pass
// again. What reads the state runs as judgeInFull() runs it, in its order
void Rules::judgeStateChange(const json& before, const json& after, bool scanControls) const {
	checkTypedState(before, after);
	checkStateSize(before, after);
	// controlsIn() of each is what the rest of it finds, the same for both, and what the state's values bring
	if(scanControls && stateControlsIn(before) != stateControlsIn(after)) failControlsChanged();
	if(!sameStateShapes(stateOf(before), stateOf(after))) judgeReferences(before, after);
}

void Rules::judgeInFull(const json& rawBefore, const json& rawAfter, bool scanControls) const {
	judgeCapabilities(rawBefore, rawAfter);
	checkAudioChange(rawBefore, rawAfter); // sounds of the screen's files or its assets only; the person accepts them
	checkProgramChange(rawBefore, rawAfter);
	json composedBefore, composedAfter;
	const json& before = screenOf(rawBefore, composedBefore);
	const json& after = screenOf(rawAfter, composedAfter);

	checkTypedState(before, after);
	checkStateSize(before, after);
	judgeControls(rawBefore, rawAfter, before, after, scanControls);
	checkServiceUses(before, after, services_);
	checkModelChange(before, after, data_); // a migration where the records must change, and records that fit
	judgeReferences(before, after);
}

void Rules::judgeCapabilities(const json& rawBefore, const json& rawAfter) const {
	for(const SectionType& section : sections_->sections()) {
		if(!section.capability) continue;
		if(rawBefore.value(section.name, json()) != rawAfter.value(section.name, json()))
			fail("revision", "permission denied: revisions can't change \"" + section.name + "\"");
	}
}

void Rules::judgeControls(const json& rawBefore, const json& rawAfter, const json& before, const json& after,
                          bool scanControls) {
	const auto granted = grantedActions(rawBefore); // the host's: a revision can't change what its points pass on
	if(granted != grantedActions(rawAfter))
		fail("revision", "permission denied: revisions can't change the actions a contribution point passes on");
	if(!scanControls) return;
	if(controlsIn(before, granted) != controlsIn(after, granted)) failControlsChanged();
	if(const auto altered = alteredControlDefinition(before, after, granted))
		fail("revision",
		     "permission denied: revisions can't change \"" + *altered +
		         "\", a definition that runs a control step (accept, call, signIn...), one that does, or one "
		         "named like one");
}

void Rules::judgeReferences(const json& before, const json& after) const {
	// What a revision refers to must exist, so a typo is rejected before a reviewer sees it. Findings that were there
	// before don't block it: the revision didn't bring them. (Most screens have none: then one check is enough.)
	auto now = check(after, stateOf(after), nativeActions_);
	if(now && now->empty()) return;
	auto old = now ? check(before, stateOf(before), nativeActions_) : std::nullopt;
	if(!old || !now) { // too large to check: ids still are, as a node given a locked one's id first would pass for it
		now = duplicateIdFindings(after);
		old = duplicateIdFindings(before);
	}
	failOnFindings(introduced(*old, *now));
}

std::vector<std::string> Rules::findings(const json& document, const json& state) const {
	std::vector<std::string> lines;
	json composed;
	if(needsComposition(document)) { // features that don't fit are left out: say why
		Composition composition = compose(document);
		lines = std::move(composition.problems);
		composed = std::move(composition.screen);
		if(!composition.merged.empty() && composed.contains("program"))
			composed["program"] = lisp::effectiveProgram(document, composition.merged);
	}
	const json& screen = composed.is_null() ? document : composed;
	for(const Mismatch& mismatch : stateMismatches(screen, state)) // a state kept on disk may predate its types
		lines.push_back(mismatch.text() + typeNote(mismatch));
	const auto found = check(screen, state, nativeActions_);
	if(!found) {
		lines.emplace_back("not checked: the screen is larger than the checker's limit");
		return lines;
	}
	for(const Finding& finding : *found) lines.push_back(finding.text());
	return lines;
}

void Rules::addNativeAction(std::string name) {
	nativeActions_.insert(std::move(name));
	memos_.invalidate();
}

// The program a document runs holds its features' files: their service uses and record writes are the app's
std::vector<std::string> Rules::reviewLines(const json& before, const json& after) const {
	json keptBefore, keptAfter;
	const json& ran = runningView(before, keptBefore, false);
	const json& runs = runningView(after, keptAfter, false);
	std::vector<std::string> lines = serviceReviewLines(ran, runs, services_);
	std::vector<std::string> data = dataReviewLines(ran, runs, data_);
	lines.insert(lines.end(), std::make_move_iterator(data.begin()), std::make_move_iterator(data.end()));
	addExtensionReviewLines(before, after, lines);
	return lines;
}

json Rules::impact(const json& before, const json& after) const {
	json keptBefore, keptAfter;
	json impact = dataImpact(runningView(before, keptBefore, false), runningView(after, keptAfter, false), data_);
	// What the tree doesn't show
	impact["logic"] = impact["logic"].get<std::size_t>() + programLogic(before, after);
	return impact;
}

/* The rules of permissions.run (RunRules.hpp) */

std::optional<PermissionRule> parseRunRule(std::string_view text) {
	PermissionRule rule{std::string(text), std::string(text), {}};
	if(const std::size_t open = text.find('('); open != std::string_view::npos) {
		if(!text.ends_with(')') || open + 2 == text.size()) return std::nullopt;
		rule.author = text.substr(0, open);
		rule.pattern = text.substr(open + 1, text.size() - open - 2);
		if(rule.pattern.find_first_of("() ") != std::string::npos) return std::nullopt;
		if(rule.pattern.find('*') < rule.pattern.size() - 1) return std::nullopt; // a star ends a prefix only
		if(rule.pattern == "*") rule.pattern.clear();
	}
	if(rule.author.empty() || rule.author.find_first_of("() ") != std::string::npos) return std::nullopt;
	return rule;
}

void checkRunRules(const json& value, const std::string& place) {
	for(const auto& [key, list] : expect::object(value, place).items()) {
		const std::string at = std::format("{}.{}", place, key);
		if(key != "allow" && key != "ask" && key != "deny")
			expect::fail(at, "unknown property (expected allow, ask or deny)");
		if(!list.is_array()) expect::fail(at, "expected a list of rules");
		if(list.size() > maxRunRules) expect::fail(at, "at most 64 rules");
		for(std::size_t i = 0; i < list.size(); ++i) {
			const std::string item = at + "[" + std::to_string(i) + "]";
			const std::string text = expect::string(list[i], item);
			if(text.size() > maxRunRuleBytes) expect::fail(item, "a rule is at most 256 bytes");
			if(text.starts_with("role:")) expect::fail(place, "roles aren't supported in run rules yet");
			const std::size_t open = text.find('(');
			if(open != std::string::npos && open + 1 < text.size() && (text[open + 1] == '/' || text[open + 1] == '#'))
				expect::fail(item, "run rules name commands, like agent(moveCard)");
			if(!parseRunRule(text))
				expect::fail(item,
				             "expected \"author\" or \"author(command)\", the command a name or a prefix ending in "
				             "'*', like agent(moveCard)");
		}
	}
}

RunRules readRunRules(const json& value) {
	RunRules rules;
	if(!value.is_object()) return rules;
	for(auto [key, into] : std::to_array<std::pair<const char*, std::vector<PermissionRule>*>>(
	        {{"allow", &rules.allow}, {"ask", &rules.ask}, {"deny", &rules.deny}}))
		for(const json& text : value.value(key, json::array()))
			if(text.is_string())
				if(std::optional<PermissionRule> rule = parseRunRule(text.get<std::string>()))
					into->push_back(*std::move(rule));
	return rules;
}

} // namespace affresco::format
