/// @file
/// Fuzzes Sculpt's planners (modules/shared/document/src/sculpt/SculptEdits.hpp, SculptProgram.hpp): the gestures of
/// the input, planned against a vcs::Repository holding a small JSON screen, then one holding the same screen as a
/// program, or against a program the input writes itself, and each plan that edits committed as the person's gesture.
///
/// The input: `{"program"?: "<Lisp text>", "gestures": [{"kind", "address"?, "addresses"?, "to"?, "into"?, "box"?,
/// "width"?, "height"?}, ...]}`, at most 8 gestures; `kind` is move, remove, tuck, untuck, place or resize, and `box`
/// is `[left, top, width, height, parentWidth, parentHeight]`.
/// Besides not crashing, what Sculpt promises must hold:
/// - a planner never throws, and gives the same plan twice;
/// - a refusal and a request say why; a request names the parts it is about; an edit says what it did and edits;
/// - an edit lands as one commit, or is refused (a deny rule) and changes nothing: never half;
/// - in a program, an edit only replaces definitions' texts, and what it lands still builds;
/// - a JSON move moves: the document keeps every node;
/// - the person's revert of what landed gives the document back exactly, every program text byte for byte.

#include "Fuzz.hpp"

#include "sculpt/SculptEdits.hpp"

#include <affresco/format/Rules.hpp>
#include <affresco/lisp/Document.hpp>
#include <affresco/vcs/Repository.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <vector>

using affresco::json;
using affresco::format::SculptPlan;
using affresco::format::SculptStep;

namespace {

/// The most gestures one input plays.
constexpr std::size_t mostGestures = 8;

/// A screen with something of each kind a gesture meets: rows and columns, a board placing by offsets and anchors,
/// sizes in pixels and percent, a repeat, a component used twice, a tucked part, a part a handler names, and a
/// dialog not shown.
constexpr const char* kScreen = R"lisp(
(defview badge "A view used twice." [text]
  `(label :text ~text :width 40))
(defscreen page :state {:items ["a" "b" "c"] :open false}
  (column#body
    ; the toolbar's comment, with a string holding ")" and "("
    (row#toolbar (label#open :text "Open (o)") (label#save :text "Save)" :width 30) (label#more :text "More" :tucked true))
    (row#middle
      (column#sidebar :width "25%" (label#keep :text "Keep") ~(badge "one"))
      (column#main :grow 1
        (panel#board :height 200
          (label#note :text "Note" :x 10 :y "10%" :width 40 :height 20)
          (label#pin :text "Pin" :anchors {:right 10 :bottom 10} :width 20 :height 20))
        (column#list :repeat {:for "item" :in "state.items"} (label#item :text "{{item}}"))
        ~(badge "two")))
    (label#go :text "Go" :height 20 :onClick [{:scrollTo "#keep"}])
    (column#dialog :visible "{{state.open}}" (label#only :text "Only"))))
)lisp";

/// Every kind of node a document holds, counted: a move keeps the count.
/// @param value A document or a part of it.
/// @return How many objects with a "type" or an "id" it holds under "root", "components" and "forms".
std::size_t nodesIn(const json& value) {
	std::size_t count = 0;
	if(value.is_object() && (value.contains("type") || value.contains("id"))) ++count;
	if(value.is_object() || value.is_array())
		for(const json& child : value) count += nodesIn(child);
	return count;
}

/// A text of the input, or "".
/// @param gesture A gesture of the input.
/// @param key Its key.
/// @return The text there, at most maxSculptAddress + 8 bytes, so the planners' own limit is reached.
std::string textOf(const json& gesture, const char* key) {
	const json* value = gesture.contains(key) ? &gesture[key] : nullptr;
	if(value == nullptr || !value->is_string()) return {};
	return value->get<std::string>().substr(0, affresco::format::maxSculptAddress + 8U);
}

/// The addresses of a gesture: its "addresses", else its "address".
/// @param gesture A gesture of the input.
/// @return At most maxSculptParts + 2 addresses.
std::vector<std::string> addressesOf(const json& gesture) {
	std::vector<std::string> addresses;
	if(gesture.contains("addresses") && gesture["addresses"].is_array())
		for(const json& address : gesture["addresses"])
			if(address.is_string() && addresses.size() < affresco::format::maxSculptParts + 2U)
				addresses.push_back(address.get<std::string>());
	if(addresses.empty()) addresses.push_back(textOf(gesture, "address"));
	return addresses;
}

/// The box of a gesture, from its "box" of six numbers (any that isn't one is 0).
/// @param gesture A gesture of the input.
/// @return The box.
affresco::format::SculptBox boxOf(const json& gesture) {
	std::array<double, 6> values{};
	if(gesture.contains("box") && gesture["box"].is_array())
		for(std::size_t at = 0; at < 6U && at < gesture["box"].size(); ++at)
			if(gesture["box"][at].is_number()) values[at] = gesture["box"][at].get<double>();
	return {.left = values[0],
	        .top = values[1],
	        .width = values[2],
	        .height = values[3],
	        .parentWidth = values[4],
	        .parentHeight = values[5]};
}

/// A flag of a gesture.
/// @param gesture A gesture of the input.
/// @param key The flag's name.
/// @param otherwise What it is when the gesture holds no boolean there.
/// @return The flag.
bool flagOf(const json& gesture, const char* key, bool otherwise) {
	const auto found = gesture.find(key);
	return found != gesture.end() && found->is_boolean() ? found->get<bool>() : otherwise;
}

/// Plans a gesture of the input.
/// @param documents The documents.
/// @param gesture The gesture.
/// @return Its plan; a refusal for an unknown kind.
SculptPlan planOf(const affresco::format::SculptDocuments& documents, const json& gesture) {
	namespace format = affresco::format;
	const std::string kind = textOf(gesture, "kind");
	const std::vector<std::string> addresses = addressesOf(gesture);
	if(kind == "move") {
		const json to = gesture.value("to", json(0));
		const std::size_t index = to.is_number_unsigned() ? to.get<std::size_t>() : 0U;
		return format::planMove(documents, addresses.front(), index, textOf(gesture, "into"));
	}
	if(kind == "remove") return format::planRemove(documents, addresses);
	if(kind == "tuck" || kind == "untuck") return format::planTuck(documents, addresses, kind == "tuck");
	if(kind == "place") return format::planPlace(documents, addresses.front(), boxOf(gesture));
	if(kind == "resize")
		return format::planResize(documents, addresses.front(), boxOf(gesture), flagOf(gesture, "width", true),
		                          flagOf(gesture, "height", false));
	return {};
}

/// Checks a plan's shape: why for a refusal or a request, parts for a request, an edit's text and operations.
/// @param plan The plan.
/// @param program Whether the document holds a program: then an edit only replaces definitions' texts.
void checkShape(const SculptPlan& plan, bool program) {
	if(plan.text.empty()) affresco::fuzz::broken("every plan says what it did, or why not");
	if(plan.step == SculptStep::Ask && plan.parts.empty()) affresco::fuzz::broken("a request names its parts");
	if(plan.step != SculptStep::Edit) return;
	if(!plan.patch.is_array() || plan.patch.empty()) affresco::fuzz::broken("an edit edits");
	if(!program) return;
	for(const json& operation : plan.patch)
		if(operation.value("op", "") != "replace" || !operation.value("path", "").starts_with("/program/") ||
		   !operation.contains("value") || !operation["value"].is_string())
			affresco::fuzz::broken("a program's edit only replaces definitions' texts");
}

/// Lands an edit as the person's gesture, checks it, and reverts it.
/// @param repository The repository; left as it was.
/// @param plan The edit.
/// @param gesture The gesture.
/// @param program Whether the document holds a program.
void land(affresco::vcs::Repository& repository, const SculptPlan& plan, const json& gesture, bool program) {
	const json source = repository.sourceDocument();
	const json built = repository.document();
	const int head = repository.head().number;
	const json revision = {{"author", "user"}, {"message", "Sculpt: " + plan.text}, {"patch", plan.patch}};
	if(const std::optional<std::string> error = repository.commitGesture(revision)) {
		if(repository.head().number != head || repository.sourceDocument() != source)
			affresco::fuzz::broken("a gesture refused changes nothing");
		return;
	}
	if(repository.head().number != head + 1) affresco::fuzz::broken("a gesture lands as one commit");
	if(textOf(gesture, "kind") == "move" && !program && nodesIn(repository.document()) != nodesIn(built))
		affresco::fuzz::broken("a move keeps every node");
	if(program) static_cast<void>(affresco::lisp::buildDocument(repository.sourceDocument())); // still builds
	if(repository.commit(repository.revertRevision("HEAD", "user")))
		affresco::fuzz::broken("the person reverts their own gesture");
	if(repository.sourceDocument().dump() != source.dump())
		affresco::fuzz::broken("a revert gives the document back byte for byte");
}

/// Plays one gesture: plans it twice, then lands what edits and reverts it.
/// @param repository The repository; left as it was.
/// @param gesture The gesture.
void play(affresco::vcs::Repository& repository, const json& gesture) {
	const bool program = affresco::lisp::hasProgram(repository.sourceDocument());
	const json source = repository.sourceDocument();
	const json built = repository.document();
	SculptPlan plan;
	try {
		plan = planOf({.built = &built, .source = &source}, gesture);
		const SculptPlan again = planOf({.built = &built, .source = &source}, gesture);
		if(again.step != plan.step || again.patch != plan.patch || again.text != plan.text)
			affresco::fuzz::broken("the same gesture gives the same plan");
	} catch(const std::exception&) {
		affresco::fuzz::broken("a planner never throws: Screen::sculpt() doesn't catch");
	}
	checkShape(plan, program);
	if(plan.step == SculptStep::Edit) land(repository, plan, gesture, program);
}

/// Plays the input's gestures on a repository holding a document.
/// @param document The document.
/// @param gestures The gestures.
void playAll(const json& document, const json& gestures) {
	static const affresco::format::Rules rules;
	std::optional<affresco::vcs::Repository> repository;
	try {
		repository.emplace(rules, document);
	} catch(const affresco::DocumentError&) {
		return; // a document that doesn't build is refused before any gesture (lisp.cpp fuzzes that)
	}
	std::size_t played = 0;
	for(const json& gesture : gestures)
		if(gesture.is_object() && played++ < mostGestures) play(*repository, gesture);
}

} // namespace

/// Silences the log before the first input: a refused gesture logs a warning.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point: the input is the JSON text described above.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	json input;
	try {
		input = affresco::parseUntrusted(affresco::fuzz::text(data, size));
	} catch(const std::exception&) {
		return 0; // not JSON: json.cpp fuzzes that
	}
	if(!input.is_object() || !input.contains("gestures") || !input["gestures"].is_array()) return 0;
	if(input.contains("program") && input["program"].is_string()) {
		json document;
		try {
			document = affresco::lisp::sourceDocument(input["program"].get<std::string>(), "index.screen.lisp");
		} catch(const affresco::DocumentError&) {
			return 0; // a program that doesn't read is refused before any gesture (lisp.cpp fuzzes that)
		}
		playAll(document, input["gestures"]);
		return 0;
	}
	static const json program = affresco::lisp::sourceDocument(kScreen, "index.screen.lisp");
	static const json screen = [] {
		json built = affresco::lisp::buildDocument(program);
		built.erase("program");
		return built;
	}();
	playAll(screen, input["gestures"]);
	playAll(program, input["gestures"]);
	return 0;
}
