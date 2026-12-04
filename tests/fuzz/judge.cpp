/// @file
/// @brief Fuzzes the rules' judges with their shortcuts: a JSON object `{"document", "patch"}` (the document defaults
/// to the JSON template, given the state `{}` if it has none; the patch is RFC 6902, applied to the whole document,
/// state included), judged by one kept Rules in verify mode (`AFFRESCOUI_VERIFY_UPDATES=1`): the revision, then a
/// state-only revision of what it made, then the way back.
///
/// Besides not crashing, the rules must hold:
/// - every shortcut reaches the full judge's verdict and message (verify mode throws "rules verify: ..." otherwise);
/// - the kept Rules, its memos warm, judges each change as a fresh Rules does.

#include "Fuzz.hpp"

#include <affresco/format/Rules.hpp>

#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <string>

using affresco::json;

namespace {

/// @brief Runs a judge and says what happened, stopping the run if verify mode found a shortcut that differs.
/// @param judge The judge.
/// @return "passes", or what it threw.
template <typename Judge> std::string outcomeOf(const Judge& judge) {
	try {
		judge();
		return "passes";
	} catch(const std::logic_error& error) {
		if(std::string_view(error.what()).starts_with("rules verify:")) affresco::fuzz::broken(error.what());
		return error.what();
	} catch(const std::exception& error) {
		return error.what();
	}
}

/// @brief Judges a change by the kept Rules and by a fresh one: each judge must say the same.
/// @param kept The kept Rules.
/// @param from The document before.
/// @param to The document after.
void judgeBoth(const affresco::format::Rules& kept, const json& from, const json& to) {
	const affresco::format::Rules fresh;
	if(outcomeOf([&] { kept.validate(to); }) != outcomeOf([&] { fresh.validate(to); }))
		affresco::fuzz::broken("a kept Rules validates as a fresh one does");
	if(outcomeOf([&] { kept.checkChange(from, to); }) != outcomeOf([&] { fresh.checkChange(from, to); }))
		affresco::fuzz::broken("a kept Rules judges a change as a fresh one does");
	if(outcomeOf([&] { kept.checkOwnChange(from, to); }) != outcomeOf([&] { fresh.checkOwnChange(from, to); }))
		affresco::fuzz::broken("a kept Rules judges an own change as a fresh one does");
}

/// @brief The kept Rules, made in verify mode.
/// @return It.
const affresco::format::Rules& keptRules() {
	static const affresco::format::Rules rules = [] {
#ifdef _WIN32
		_putenv_s("AFFRESCOUI_VERIFY_UPDATES", "1");
#else
		::setenv("AFFRESCOUI_VERIFY_UPDATES", "1", 1);
#endif
		return affresco::format::Rules();
	}();
	return rules;
}

} // namespace

/// @brief Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// @brief libFuzzer's entry point: judges the input's revision, a state-only one of what it made, and the way back.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const json input = affresco::fuzz::untrusted(affresco::fuzz::text(data, size));
	if(!input.is_object()) return 0;
	json before = input.contains("document") ? input["document"] : affresco::fuzz::jsonTemplate();
	if(!before.is_object()) return 0;
	if(!before.contains("state")) before["state"] = json::object();
	json after;
	try {
		after = before.patch(input.value("patch", json::array()));
	} catch(const std::exception&) {
		return 0; // not a patch of this document: version control refuses it before any rule
	}
	if(!after.is_object()) return 0;
	const affresco::format::Rules& kept = keptRules();
	judgeBoth(kept, before, after);
	json next = after;
	if(!next["state"].is_object()) next["state"] = json::object();
	next["state"]["fuzzStep"] = next["state"].contains("fuzzStep") && next["state"]["fuzzStep"] == 1 ? 2 : 1;
	judgeBoth(kept, after, next);
	judgeBoth(kept, next, before);
	return 0;
}
