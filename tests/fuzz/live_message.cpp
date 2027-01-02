/// @file
/// Fuzzes what a client of the live binding sends (modules/server/live): the text of one WebSocket message, from anyone
/// who reaches the server.
///
/// Reading throws nothing, what is read is within its bounds, and a refusal of it can be sent back: one line of JSON
/// that names the caller's number, if it had one.

#include "Fuzz.hpp"

#include <affresco/live/Messages.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <variant>

namespace {

using namespace affresco::live;
using affresco::fuzz::broken;

/// Checks that a text is bounded. @param text It.
void bounded(const std::string& text) {
	if(text.size() > maxTextBytes) broken("a text is longer than it may be");
}

/// Checks that a message to a client is one line of JSON. @param text It. @return It, read.
affresco::json oneLine(const std::string& text) {
	if(text.contains('\n')) broken("a message is more than a line");
	affresco::json read = affresco::json::parse(text, nullptr, false);
	if(!read.is_object() || !read.contains("type")) broken("a message isn't an object with a type");
	return read;
}

/// What each kind of message promises.
struct Promises {
	/// A hello's texts are bounded. @param hello It.
	void operator()(const Hello& hello) const {
		for(const std::string* const said : {&hello.client, &hello.contract, &hello.uses, &hello.device, &hello.locale,
		                                     &hello.code, &hello.token, &hello.session})
			bounded(*said);
	}
	/// What a call names is bounded. @param call It.
	void operator()(const Call& call) const {
		bounded(call.request.name);
		bounded(call.request.node);
		bounded(call.request.key);
	}
	/// An undo's texts are bounded. @param undo It.
	void operator()(const Undo& undo) const {
		bounded(undo.token);
		bounded(undo.key);
	}
	/// Nothing: it is a number.
	void operator()(const Unwatch& /*unwatch*/) const {}
	/// Nothing: it says nothing more.
	void operator()(const SignOut& /*signOut*/) const {}
	/// What names a list is bounded. @param used It.
	void operator()(const Used& used) const { bounded(used.hash); }
	/// A verb's name is bounded, and its message is an object. @param other It.
	void operator()(const Other& other) const {
		bounded(other.verb);
		if(!other.message.is_object()) broken("a verb's message isn't an object");
	}
	/// A refusal can be sent. @param fault It.
	void operator()(const Fault& fault) const {
		const affresco::json sent = oneLine(refusedText(fault.id, fault.refusal));
		if(sent["type"] != "refused" || sent.contains("id") != fault.id.has_value())
			broken("a refusal says another id");
	}
};

} // namespace

/// libFuzzer's entry point.
/// @param data The input. @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	std::visit(Promises(), readMessage(affresco::fuzz::text(data, size)));
	return 0;
}
