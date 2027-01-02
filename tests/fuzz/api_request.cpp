/// @file
/// Fuzzes what the HTTP binding reads of a request (modules/server/api): the address, the headers and the body of a
/// query, of a command and of a program's own route.
///
/// The input is a method's letter, then the query, the cookies and headers, and the body, each on a line. Nothing
/// throws; what to take has the names it was written with and is bounded; what a route's body is given has only what
/// the route declares.

#include "Fuzz.hpp"

#include <affresco/api/Reading.hpp>
#include <affresco/api/Routes.hpp>
#include <affresco/api/Writing.hpp>
#include <affresco/core/Json.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace affresco;

/// An argument of a kind. @param name Its name. @param type Its kind. @return It.
server::Argument argument(const char* name, data::FieldType type) {
	server::Argument made;
	made.name = name;
	made.type.type = type;
	return made;
}

/// One argument of each kind. @return They.
const std::vector<server::Argument>& arguments() {
	static const std::vector<server::Argument> all = [] {
		using data::FieldType;
		std::vector<server::Argument> made = {
		    argument("text", FieldType::String),  argument("count", FieldType::Integer),
		    argument("price", FieldType::Number), argument("open", FieldType::Boolean),
		    argument("day", FieldType::Date),     argument("lines", FieldType::List)};
		data::Field line;
		line.type = FieldType::Object;
		line.fields.emplace("count", made[1].type);
		made.back().type.maxItems = 4;
		made.back().type.of = std::make_shared<data::Field>(std::move(line));
		return made;
	}();
	return all;
}

/// A route that declares one of each. @return It.
const api::RouteShape& route() {
	static const api::RouteShape made = [] {
		api::RouteShape shape;
		shape.method = "POST";
		shape.path = "/hooks/{text}";
		shape.isPublic = true;
		shape.inPath = {arguments()[0]};
		shape.inQuery = arguments();
		shape.headers = {{.wire = "x-count", .argument = arguments()[1]}};
		shape.cookies = {{.wire = "seen", .argument = arguments()[0]}};
		shape.hasBody = true;
		shape.body = arguments();
		return shape;
	}();
	return made;
}

/// Takes a line off a text. @param rest The text. @return The line.
std::string lineOf(std::string_view& rest) {
	const std::size_t end = std::min(rest.find('\n'), rest.size());
	std::string line(rest.substr(0, end));
	rest.remove_prefix(std::min(end + 1, rest.size()));
	return line;
}

/// Writes what a call takes as a query's address has it. @param pull It. @return The text.
std::string written(const json& pull) {
	std::string text;
	for(const json& part : pull) {
		if(!text.empty()) text += ',';
		if(part.is_string()) text += part.get<std::string>();
		else text += part.begin().key() + '(' + written(part.begin().value()) + ')';
	}
	return text;
}

/// Checks a refusal. @param refusal It.
void check(const server::Refusal& refusal) {
	if(refusal.message.empty()) fuzz::broken("a refusal has a sentence");
	if(http::answerFault(api::refusedAnswer(refusal, "/api"))) fuzz::broken("every refusal can be sent");
}

} // namespace

/// Reads one input as a request. @param data The bytes. @param size How many. @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	std::string_view rest(reinterpret_cast<const char*>(data), size);
	http::Call call;
	call.method = "POST";
	call.query = lineOf(rest);
	call.parameters["text"] = lineOf(rest);
	call.headers["x-count"] = lineOf(rest);
	call.cookies["seen"] = lineOf(rest);
	call.lastEvent = lineOf(rest);
	call.headers["idempotency-key"] = "k";
	call.form = size % 2 == 1;
	call.body = std::string(rest);

	if(const auto pull = api::readPull(call.query); const auto* read = std::get_if<json>(&pull))
		if(written(*read) != call.query) fuzz::broken("what to take is what was written");
	const auto query = api::readQuery(call, "menu", arguments());
	if(const auto* refusal = std::get_if<server::Refusal>(&query)) check(*refusal);
	const auto run = api::readRun(call, "place");
	if(const auto* refusal = std::get_if<server::Refusal>(&run)) check(*refusal);
	(void)api::sinceOf(call.lastEvent, "c1");
	(void)api::isSigned(call, {.header = "x-count", .secret = "key"}, "secret");

	const auto given = api::requestOf(call, route());
	if(const auto* refusal = std::get_if<server::Refusal>(&given)) {
		check(*refusal);
		return 0;
	}
	const json& request = std::get<json>(given);
	for(const auto& [name, value] : request.at("body").items()) {
		if(!std::ranges::contains(arguments(), name, &server::Argument::name)) fuzz::broken("only what is declared");
		if(name != "lines") continue;
		for(const json& line : value)
			for(const auto& [key, inner] : line.items())
				if(key != "count") fuzz::broken("only what is declared, at every level");
	}
	return 0;
}
