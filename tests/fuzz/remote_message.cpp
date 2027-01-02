/// @file
/// Fuzzes what a server sends to a client (modules/shared/remote): the text of one WebSocket message of the live
/// binding, and a contract's file, from a server the client doesn't know; and the list of uses a client sends back.
///
/// Reading a message throws nothing. A patch fits whole or leaves the answer as it was. A contract is refused with
/// DocumentError only, and what is read of it answers every question a screen asks. Two contracts of any kind can be
/// compared, and every contract fits itself. So is a list of uses refused, which reads back as it was written.

#include "Fuzz.hpp"

#include <affresco/remote/Contract.hpp>
#include <affresco/remote/Fit.hpp>
#include <affresco/remote/Messages.hpp>
#include <affresco/remote/Uses.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {

using namespace affresco::remote;
using affresco::json;
using affresco::fuzz::broken;

/// The answer patches are tried on: an order with its lines. @return It.
json order() {
	return {{"id", "order_1"},
	        {"total", 2800},
	        {"lines", json::array({{{"id", "line_1"}, {"count", 2}}, {{"id", "line_2"}, {"count", 1}}})}};
}

/// Reads a list of uses, as a server is sent it. @param text The input.
void uses(std::string_view text) {
	const json list = affresco::fuzz::untrusted(text);
	if(list.is_discarded()) return;
	try {
		const Uses read = Uses::fromJson(list);
		if(Uses::fromJson(read.toJson()).hash() != read.hash()) broken("a list reads back as it was written");
	} catch(const affresco::DocumentError&) {
		return; // refused
	}
}

/// Tries a change on an answer. @param patch The change.
void change(const json& patch) {
	json value = order();
	if(!applyPatch(value, patch) && value != order()) broken("a patch that doesn't fit leaves the answer as it was");
	if(affresco::nestingDepth(value) > affresco::maxDocumentNesting) broken("an answer never nests without end");
}

/// The contract that the client was written for. @return It.
const Contract& written() {
	static const Contract made(
	    {{"format", "affrescoui-contract"},
		 {"version", 1},
		 {"server", "s"},
		 {"role", "guest"},
		 {"commit", "b"},
		 {"models", {{"dishes", {{"one", "dish"}, {"fields", {{"price", {{"type", "integer"}}}}}}}}},
		 {"queries", {{"menu", {{"returns", {{"type", "list"}, {"of", "dish"}}}}}}},
		 {"commands",
		  {{"place", {{"arguments", {{"count", {{"type", "integer"}, {"maximum", 9}}}}}, {"returns", "dish"}}}}},
		 {"topics", {{"ready", {{"fields", {{"dish", {{"type", "string"}}}}}}}}}},
	    "written");
	return made;
}

/// Asks of two contracts whether what a client uses still fits. @param was The first. @param is The second.
/// @return How many commands and topics don't; a query may need arguments that aren't given here.
std::size_t misfits(const Contract& was, const Contract& is) {
	const Fit fit(was, is);
	std::size_t count = 0;
	for(const std::string& name : was.names("queries")) static_cast<void>(fit.query(name, nullptr, nullptr));
	for(const std::string& name : was.names("commands"))
		count += fit.command(name, std::nullopt, true).has_value() ? 1 : 0;
	for(const std::string& name : was.names("topics")) count += fit.topic(name).has_value() ? 1 : 0;
	return count;
}

/// Reads a contract, asks it what a screen asks, and compares it with others. @param document It, as it came.
void contract(json document) {
	if(document.is_discarded()) return;
	try {
		const Contract made(std::move(document), "contract");
		static_cast<void>(misfits(written(), made));
		static_cast<void>(misfits(made, written()));
		if(misfits(made, made) != 0) broken("what a contract offers fits that contract");
		for(const std::string& name : made.names("queries")) {
			const json* const query = made.query(name);
			if(query == nullptr) broken("a query that is named is there");
			static_cast<void>(Contract::missing(*query, nullptr));
			static_cast<void>(made.shapeOf(*query, nullptr));
			made.checkPull(*query, json::array({"id"}), "pull");
		}
		for(const std::string& name : made.names("commands")) {
			const json* const command = made.command(name);
			if(command == nullptr) broken("a command that is named is there");
			Contract::checkArguments(*command, {{"lines", json::array({{{"dish", "a"}, {"count", 1}}})}}, "with");
		}
	} catch(const affresco::DocumentError&) {
		return; // refused, naming the place
	}
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input. @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	const Incoming read = readMessage(text);
	if(const auto* const changed = std::get_if<Changed>(&read)) change(changed->patch);
	if(const auto* const welcome = std::get_if<Welcome>(&read); welcome != nullptr && !welcome->viewer.is_object())
		broken("a welcome says who is speaking");
	if(const auto* const offer = std::get_if<Offer>(&read)) contract(offer->contract);
	contract(affresco::fuzz::untrusted(text));
	uses(text);
	return 0;
}
