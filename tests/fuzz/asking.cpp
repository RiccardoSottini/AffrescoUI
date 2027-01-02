/// @file
/// Fuzzes a server asked in words (modules/server/ask): a caller's question, what a model says, a model's answer over
/// HTTP, and words that look for definitions. The first byte says which.
///
/// Nothing but a model's own failure is thrown, what is read is within its bounds, and what is shown to a person or
/// marked as data for a model can be read back as one value.

#include "Fuzz.hpp"

#include <affresco/ask/Definitions.hpp>
#include <affresco/ask/Dialogue.hpp>
#include <affresco/ask/Model.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace {

using namespace affresco::ask;
using affresco::json;
using affresco::fuzz::broken;

/// Checks a sentence that is shown. @param text It.
void showable(const std::string& text) {
	if(text.size() > mostMessage) broken("a sentence is longer than it may be");
	if(json(text).dump().empty()) broken("a sentence isn't UTF-8"); // dump() throws for what isn't
}

/// A caller's question. @param text A message.
void question(std::string_view text) {
	const json message = json::parse(text, nullptr, false);
	if(message.is_discarded()) return;
	const auto read = readQuestion(message);
	const auto* asked = std::get_if<Question>(&read);
	if(!asked) return;
	showable(asked->words);
	if(asked->picks.size() > Question::mostPicks) broken("more was pointed at than may be");
}

/// What a model says. @param text It.
void step(std::string_view text) {
	const Step read = readStep(text);
	if(const auto* ending = std::get_if<Ending>(&read)) {
		showable(ending->message);
		if(!ending->with.is_object() || !ending->set.is_object()) broken("an end's values aren't objects");
		for(const json& one : ending->set)
			if(!one.is_string() && !one.is_null()) broken("a proposal holds more than texts");
	}
	const auto* look = std::get_if<Look>(&read);
	if(look && (look->name.empty() || !look->with.is_object())) broken("a look says nothing of what");
}

/// A model's answer over HTTP. @param text Its body.
void chat(std::string_view text) {
	try {
		if(readChat({.status = 200, .body = std::string(text)}).text.size() > Model::mostBytes)
			broken("it is too long");
	} catch(const ModelFailed&) {
		return; // what it may do
	}
}

/// Anything, marked as data. @param text A record's text.
void data(std::string_view text) {
	const std::string marked = asData(json(std::string(text)));
	const json read = json::parse(marked, nullptr, false);
	if(!read.is_object() || read.size() != 2 || read["note"] != dataNote) broken("a record's text ended its mark");
	showable(shown(text));
}

/// Two versions of a program, compared. @param text One of them; the other is empty.
void changes(std::string_view text) {
	const json program = json::parse(text, nullptr, false);
	if(program.is_discarded() || affresco::nestingDepth(program) > affresco::maxDocumentNesting) return;
	if(!changedBetween(program, program).empty()) broken("a program differs from itself");
	if(changedBetween(json::object(), program).size() != changedBetween(program, json::object()).size())
		broken("what was added isn't what would be removed");
}

} // namespace

/// libFuzzer's entry point.
/// @param bytes The input. @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* bytes, std::size_t size) {
	if(size == 0) return 0;
	const std::string_view text(reinterpret_cast<const char*>(bytes) + 1, size - 1);
	switch(bytes[0] % 5) {
	case 0:
		question(text);
		break;
	case 1:
		step(text);
		break;
	case 2:
		chat(text);
		break;
	case 3:
		data(text);
		break;
	default:
		changes(text);
	}
	return 0;
}
