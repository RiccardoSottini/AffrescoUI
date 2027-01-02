/// @file
/// Fuzzes the messages that change a running app (modules/server/change): proposals, decisions and reviews, as anybody
/// who is connected could send them.
///
/// Each line of the input is a message; its first letter says whose: a guest's, the owner's or their assistant's. No
/// key here signs, so whatever is sent, nothing lands. Nothing is thrown, every answer is written for the person who
/// waits for it, and an assistant is never asked to land anything.

#include "Fuzz.hpp"

#include <affresco/change/App.hpp>
#include <affresco/change/Changes.hpp>
#include <affresco/core/Json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace affresco;

/// The small app's definitions, by their names.
const char* const desk = R"lisp((defserver desk "A front desk." :signIn {:code {:gives guest} :token {:gives owner}}
  :permissions {:allow [owner] :ask ["agent(/queries)" "agent(/models)"] :deny ["agent(/rules)"] :reviewers [owner]}))lisp";
/// Its model.
const char* const rooms =
    R"lisp((defmodel rooms "The rooms." :one room :version 1 :fields {:name (string) :price (integer)}))lisp";
/// What a guest reads.
const char* const seen =
    R"lisp((defrule seen "A guest reads names." :who guest :may [read] :on rooms :fields [name]))lisp";
/// What the owner reads.
const char* const kept = R"lisp((defrule kept "The owner reads all." :who owner :may [read] :on rooms))lisp";
/// Its query.
const char* const freeRooms = R"lisp((defquery free "The rooms." :from rooms :sort [name]))lisp";
/// Where its records are.
const char* const store = R"lisp((defresource main "The records." :is store))lisp";
/// Who comes with a code.
const char* const guest = R"lisp((defrole guest "Somebody with a key." :from code))lisp";
/// Who runs it.
const char* const owner = R"lisp((defrole owner "Who runs the desk." :from rooms :where {:name ~viewer.id}))lisp";

/// A small app. @return It, as versioned.
const json& app() {
	static const json made = [] {
		json program = json::object();
		program["index.server.lisp"]["desk"] = desk;
		program["resources.lisp"]["main"] = store;
		program["rooms.lisp"] = {{"guest", guest}, {"owner", owner}, {"rooms", rooms},
		                         {"seen", seen},   {"kept", kept},   {"free", freeRooms}};
		json clients = json::object();
		clients["guest"]["program"]["rooms.lisp"]["title"] = "(defn title [] \"Rooms\")";
		return change::appOf({{"format", server::serverFormat}, {"version", 1}, {"program", program}}, clients);
	}();
	return made;
}

/// Who a line is from. @param letter Its first letter. @return Them.
server::Viewer viewerOf(char letter) {
	server::Viewer viewer{.id = "leo", .roles = {"owner"}, .way = "token", .agent = "", .names = json::object()};
	if(letter == 'g')
		viewer = {.id = "table-7", .roles = {"guest"}, .way = "code", .agent = "", .names = json::object()};
	if(letter == 'a') viewer.agent = "assistant";
	return viewer;
}

} // namespace

/// Sends one input's messages. @param data The bytes. @param size How many. @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	constexpr int mostMessages = 8;
	std::string_view rest(reinterpret_cast<const char*>(data), size);
	change::Changes changes(app(), {});
	(void)changes.addKey("leo", "ed25519:d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
	const std::string first = changes.program()->commit();
	for(int i = 0; i < mostMessages && !rest.empty(); ++i) {
		const std::size_t end = std::min(rest.find('\n'), rest.size());
		const std::string_view line = rest.substr(0, end);
		rest.remove_prefix(std::min(end + 1, rest.size()));
		if(line.empty()) continue;
		const json message = fuzz::untrusted(line.substr(1));
		if(message.is_discarded()) continue;
		const server::Viewer viewer = viewerOf(line.front());
		const json answer = changes.take(viewer, message);
		const std::string type = answer.value("type", "");
		if(!std::ranges::contains(std::array{"proposed", "checked", "refused"}, type))
			fuzz::broken("nothing is signed");
		if(type == "refused" && answer.value("message", "").empty()) fuzz::broken("a refusal has a sentence");
		if(type == "checked" && !viewer.agent.empty()) fuzz::broken("an assistant lands nothing");
		if(type != "refused" && viewer.id != "leo") fuzz::broken("a guest changes nothing");
		if(answer.dump().empty()) fuzz::broken("every answer can be sent");
	}
	if(changes.program()->commit() != first || !changes.decisions().empty()) fuzz::broken("nothing landed");
	return 0;
}
