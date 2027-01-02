/// @file
/// Fuzzes what the person pointed at or drew, as the in-process agent reads it (modules/ui/intelligence/src/Picks.hpp):
/// any JSON as a request's "picks", through pointedAt() and pickBlock() against a small program and a small JSON
/// screen, and the input itself through pickBlock(), as a caller that didn't clean it would pass it.
///
/// Besides not crashing, the records must stay within their bounds (at most 4 picks, each with a "node" text, then at
/// most 1 drawing of at most 8 marks and never its ink) and the block within its size: a header line and, for each of
/// the 4 picks and the drawing, at most maxPickBlock (12 KiB) bytes.

#include "Fuzz.hpp"
#include "Picks.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

using affresco::json;

namespace {

/// The most bytes of the block: its header, then 4 picks and a drawing of at most 12 KiB each and two line breaks.
constexpr std::size_t mostBlock = 64 + (affresco::intelligence::maxPicks + affresco::intelligence::maxSketches) *
                                           (affresco::intelligence::maxPickBlock + 2);

/// What the seeds' ink holds: a block may show it only if a record's other texts do.
constexpr const char* inkMark = "M 7 7 L 9 9";

/// A small document with a program, built nodes and a state that a pick must never bring.
/// @return It.
json document() {
	return json::parse(R"json({
		"root": { "id": "page", "children": [
			{ "id": "cards", "repeat": { "for": "card", "in": "state.cards" },
			  "children": [{ "id": "cardTitle", "type": "label", "text": "{{card.title}}" }] }] },
		"components": { "badge": { "node": { "id": "badgeText", "type": "label" } } },
		"program": { "columns.lisp": {
			"card-title": "(defview card-title [card]\n  `(label#cardTitle :text ~card.title))",
			"page": "(defscreen page (column#page ~(card-title)))" } },
		"state": { "secret": "never in a block" }
	})json");
}

/// Reads the input as a request's picks and checks the picks kept: at most 4, each with a node text.
/// @param input The input, as JSON.
/// @return The picks kept (picksOf()).
json keptPicks(const json& input) {
	json picks = affresco::intelligence::picksOf(input);
	if(!picks.is_array() || picks.size() > affresco::intelligence::maxPicks)
		affresco::fuzz::broken("at most 4 picks are kept");
	for(const json& pick : picks)
		if(!pick.is_object() || !pick.contains("node") || !pick["node"].is_string())
			affresco::fuzz::broken("every pick kept has a node text");
	return picks;
}

/// Reads the input as a request's picks and checks what is kept: the picks (keptPicks()), then 1 drawing at most, of
/// 1 to 8 marks and without its ink.
/// @param input The input, as JSON.
/// @return The picks and drawings kept (pointedAt()).
json kept(const json& input) {
	const json picks = keptPicks(input);
	const json sketches = affresco::intelligence::sketchesOf(input);
	if(!sketches.is_array() || sketches.size() > affresco::intelligence::maxSketches)
		affresco::fuzz::broken("at most 1 drawing is kept");
	for(const json& sketch : sketches)
		if(!sketch.is_object() || sketch.contains("ink") || !sketch["marks"].is_array() || sketch["marks"].empty() ||
		   sketch["marks"].size() > 8)
			affresco::fuzz::broken("every drawing kept has 1 to 8 marks and no ink");
	json pointed = affresco::intelligence::pointedAt(input);
	if(pointed.size() != picks.size() + sketches.size()) affresco::fuzz::broken("pointedAt is the picks and drawings");
	return pointed;
}

/// What a block may show of given records: their text without the ink of those that are drawings (a record of another
/// kind is shown as it is written, whatever its keys).
/// @param given The records passed to pickBlock().
/// @return Their JSON text, without the drawings' ink.
std::string withoutInk(const json& given) {
	json records = given;
	if(records.is_array())
		for(json& record : records)
			if(record.is_object() && record.value("kind", json()) == "sketch") record.erase("ink");
	return records.dump(-1, ' ', false, json::error_handler_t::replace);
}

/// Checks a block: within its size, never the state, and never a drawing's ink.
/// @param block The block (pickBlock()).
/// @param given The records it was made from (what pointedAt() kept, or the input itself).
/// @param input The input, as JSON.
void checkBlock(const std::string& block, const json& given, const json& input) {
	const auto said = [](const json& value) { return value.dump(-1, ' ', false, json::error_handler_t::replace); };
	if(block.size() > mostBlock) affresco::fuzz::broken("the block stays within 4 picks and 1 drawing of 12 KiB");
	if(block.contains("never in a block") && !said(input).contains("never in a block"))
		affresco::fuzz::broken("a pick never brings the state");
	if(block.contains(inkMark) && !withoutInk(given).contains(inkMark))
		affresco::fuzz::broken("a drawing's ink never gets in the block");
}

} // namespace

/// Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// libFuzzer's entry point: reads the input's JSON as a request's picks, and makes their block.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const json input = affresco::fuzz::untrusted(affresco::fuzz::text(data, size));
	if(input.is_discarded()) return 0;
	static const json screen = document();

	const json pointed = kept(input);
	for(const json* given : {&pointed, &input})
		checkBlock(affresco::intelligence::pickBlock(*given, screen), *given, input);
	(void)affresco::intelligence::screenSummary(screen, 1, input.is_array());
	return 0;
}
