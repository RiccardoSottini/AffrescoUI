/// @file
/// Fuzzes what people send as the program of their own space (modules/server/spaces/src/Text.hpp): files' texts.
///
/// They are refused with ProgramError only. A program that is taken has no word about anyone else: no route, no role, no
/// topic, no connection and no :may of its own, its models aren't the server's, and its work runs as its people.

#include "Fuzz.hpp"

#include "Text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace {

using affresco::fuzz::broken;
using affresco::server::Program;

/// The server the space stands beside. @return It.
const Program& shared() {
	static const Program program({{"format", affresco::server::serverFormat},
	                              {"version", 1},
	                              {"program",
	                               affresco::server::readTexts({{"index.lisp", R"lisp((ns shop.server.index)
(defserver shop "A shop." :signIn {:token {:gives [clerk owner]}})
(defresource main "Records." :is store)
(defrole clerk "A clerk." :from people :where {:person ~viewer.id})
(defrole owner "The owner." :from people :where {:person ~viewer.id :owner true})
(defmodel people "Who works here." :one person :fields {:person (string) :owner (boolean)})
(defmodel sales "What was sold." :one sale :fields {:what (string) :price (integer)})
(defquery today "Today's sales." :from sales)
(defquery books "The owner's." :for [owner] :from sales)
(defcommand sell "Sells." :arguments {:what {:type (string :maxLength 9) :description "What."}}
  [what] (insert "sales" :fields {:what what :price 1}))
(defrule clerks "Clerks sell." :who clerk :may [read sell] :on sales)
(defrule owns "The owner does all." :who owner :may [read run] :on all)
(deftopic sold "Something was sold." :fields {:what (string)} :who [clerk])
(deftopic closed "The day is over." :fields {:what (string)} :who [owner])
)lisp"}})}});
	return program;
}

/// Checks a program that was taken. @param program It.
void confined(const Program& program) {
	for(const char* word : {"defroute", "deftopic", "defmiddleware", "defconnection", "defsecret", "defworkflow"})
		if(!program.all(word).empty()) broken("a space has a word that isn't its own");
	if(program.roles().size() != 1 || program.all("defresource").size() != 1) broken("a space has more than its people");
	for(const affresco::server::Rule& rule : program.rules())
		if(rule.says == affresco::server::Rule::Kind::May && rule.file != affresco::spaces::ownFile)
			broken("a space says who may");
	for(const auto& [name, model] : program.models())
		if(model.store != "main" || !model.files.empty()) broken("a space keeps something elsewhere");
	for(const char* word : {"defworker", "defjob"})
		for(const affresco::server::Definition* work : program.all(word)) {
			if(work->options.at("as") != "clerk") broken("a space's work runs as somebody else");
			if(work->options.value("from", "sold") != "sold") broken("a space hears what its people may not");
		}
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input: one file's text, or two with a zero byte between. @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view text = affresco::fuzz::text(data, size);
	const std::size_t half = std::min(text.find('\0'), text.size());
	affresco::json files = {{"list.lisp", std::string(text.substr(0, half))}};
	if(half < text.size()) files["more.lisp"] = std::string(text.substr(half + 1));
	const affresco::spaces::Limits limits;
	try {
		const affresco::spaces::Files read = affresco::spaces::filesIn(files, limits);
		const auto program = affresco::spaces::build(
		    read, {.name = "clerk", .role = "clerk", .with = &shared(), .as = {"clerk"}, .commit = "1"}, limits);
		confined(*program);
	} catch(const affresco::server::ProgramError&) {
		return 0; // refused, with what is wrong
	}
	return 0;
}
