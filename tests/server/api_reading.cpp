/// @file
/// A request over HTTP as a call, and what a server says as answers, without a socket or a server (RFC 0009 sections 5
/// and 6.1).

#include "Osteria.hpp"

#include <affresco/api/Reading.hpp>
#include <affresco/api/Writing.hpp>
#include <affresco/core/Sha256.hpp>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// What a pull is read as. @param text It. @return It, or the refusal's message.
json pull(const std::string& text) {
	const auto read = api::readPull(text);
	const auto* refusal = std::get_if<Refusal>(&read);
	return refusal ? json(refusal->message) : std::get<json>(read);
}

/// Whether a pull is refused. @param text It. @return true if so.
bool refusedPull(const std::string& text) { return std::holds_alternative<Refusal>(api::readPull(text)); }

/// What a query of the menu is read as. @param query The address's query. @return The call or the refusal.
api::Read<Request> asked(const std::string& query) {
	http::Call call;
	call.query = query;
	return api::readQuery(call, "menu", osteria()->queries().at("menu").arguments);
}

} // namespace

TEST_CASE("api: what to take of an answer is names, lists of names, and names in names") {
	CHECK(pull("state") == json{"state"});
	CHECK(pull("state,total,lines(count,state,dish(name,price))") ==
	      json::parse(R"(["state","total",{"lines":["count","state",{"dish":["name","price"]}]}])"));
	CHECK(pull("lines(count),total") == json::parse(R"([{"lines":["count"]},"total"])"));
	CHECK(pull("") == json::array());
}

TEST_CASE("api: what to take is refused when it is anything else") {
	for(const char* text : {",", "a,", "a,,b", "a(", "a()", "a(b", "a)", "(a)", "a(b))", "a(b)c", "a b", "a(b,)", "a.b",
	                        "\"a\"", "a(b)(c)", "\xff"})
		CHECK_MESSAGE(refusedPull(text), text);
	CHECK(refusedPull(std::string(65, 'a')));
	CHECK(refusedPull(std::string(5000, 'a')));
	std::string deep;
	for(int i = 0; i < 2000; ++i) deep += "a(";
	CHECK(refusedPull(deep));
}

TEST_CASE("api: a query's texts become its arguments' types") {
	const auto read = asked("course=main&pull=name");
	const auto& request = std::get<Request>(read);
	CHECK(request.verb == Verb::Read);
	CHECK(request.name == "menu");
	CHECK(request.with == json{{"course", "main"}});
	CHECK(request.pull == json{"name"});

	const auto value = [](data::FieldType type, const std::string& text) {
		data::Field field;
		field.type = type;
		const auto made = api::readValue(field, text, "with.x");
		const auto* refusal = std::get_if<Refusal>(&made);
		return refusal ? json(refusal->message) : std::get<json>(made);
	};
	CHECK(value(data::FieldType::Integer, "12") == 12);
	CHECK(value(data::FieldType::Number, "1.5") == 1.5);
	CHECK(value(data::FieldType::Boolean, "true") == true);
	CHECK(value(data::FieldType::String, "12") == "12");
	CHECK(value(data::FieldType::List, "[1,2]") == json{1, 2});
	CHECK(value(data::FieldType::Object, "{\"a\":1}") == json{{"a", 1}});
	CHECK(value(data::FieldType::Integer, "many") == "This is a whole number.");
	CHECK(value(data::FieldType::Boolean, "1") == "This is true or false.");
	CHECK(value(data::FieldType::Object, std::string(100000, '[')) == "This is an object, as JSON.");
}

TEST_CASE("api: a query says what it can't read, and where") {
	const auto why = [](const std::string& query) {
		const auto read = asked(query);
		const auto& refusal = std::get<Refusal>(read);
		return refusal.message + " " + refusal.at;
	};
	CHECK(why("curse=main") == "There is no \"curse\" to give here. with.curse");
	CHECK(why("course=main&course=dessert") == "\"course\" is given twice. with.course");
	CHECK(why("course=%zz") == "These fields can't be read. with");
	CHECK(why("pull=a(") == "A parenthesis isn't closed. pull");
}

TEST_CASE("api: a command needs a key and an object") {
	http::Call call;
	CHECK(std::get<Refusal>(api::readRun(call, "placeOrder")).at == "Idempotency-Key");
	call.headers["idempotency-key"] = "k1";
	CHECK(std::get<Request>(api::readRun(call, "placeOrder")).with == json::object());
	call.body = R"({"lines":[]})";
	call.headers["traceparent"] = "00-4bf92f3577b34da6a3ce929d0e0e4736-00f067aa0ba902b7-01";
	const auto read = api::readRun(call, "placeOrder");
	const auto& request = std::get<Request>(read);
	CHECK(request.key == "k1");
	CHECK(request.with == json{{"lines", json::array()}});
	CHECK(request.trace == "4bf92f3577b34da6a3ce929d0e0e4736");
	call.headers["traceparent"] = "00-zz";
	CHECK(api::traceOf(call).empty());
	for(const std::string& body : {std::string("{"), std::string(100000, '['), std::string("{\"a\":1e999}")}) {
		call.body = body;
		CHECK(std::get<Refusal>(api::readRun(call, "placeOrder")).kind == RefusalKind::Shape);
	}
}

TEST_CASE("api: a stream comes back with the version it saw, of the program that answers") {
	CHECK(api::sinceOf("4812-9f2c41d0", "9f2c41d0ffff") == 4812U);
	CHECK(api::sinceOf("4812", "9f2c41d0") == 4812U);
	CHECK_FALSE(api::sinceOf("4812-9f2c41d0", "77aa0c31").has_value()); // another program answers now
	for(const char* text : {"", "x", "-1", "4812 ", "99999999999999999999999"})
		CHECK_FALSE(api::sinceOf(text, "9f2c41d0").has_value());
	CHECK(api::eventId(4812, "9f2c41d0ffff") == "4812-9f2c41d0");
	CHECK(api::eventId(4812, "") == "4812");
}

TEST_CASE("api: every kind of refusal has its status, and its problem says what the others do") {
	const auto status = [](RefusalKind kind, bool mustHold = false, bool later = false) {
		Refusal refusal{.kind = kind, .message = "No."};
		refusal.mustHold = mustHold;
		refusal.later = later;
		return api::statusOf(refusal);
	};
	CHECK(status(RefusalKind::Shape) == 422);
	CHECK(status(RefusalKind::SignIn) == 401);
	CHECK(status(RefusalKind::Rule) == 403);
	CHECK(status(RefusalKind::Rule, true) == 409);
	CHECK(status(RefusalKind::Missing) == 404);
	CHECK(status(RefusalKind::Limit) == 413);
	CHECK(status(RefusalKind::Limit, false, true) == 429);
	CHECK(status(RefusalKind::Behind) == 409);
	CHECK(status(RefusalKind::Failed) == 500);

	Refusal refusal{.kind = RefusalKind::Rule,
	                .message = "A dish is never ordered when none is left.",
	                .at = "with.lines[0].dish",
	                .rule = "neverOversell",
	                .mustHold = true,
	                .instead = {{"query", "menu"}, {"note", "The menu, to choose something else."}}};
	CHECK(api::problemOf(refusal, "/api").dump() ==
	      R"({"type":"/api/rules/neverOversell","title":"A dish is never ordered when none is left.","kind":"rule",)"
	      R"("rule":"neverOversell","at":"lines[0].dish",)"
	      R"("instead":{"query":"menu","note":"The menu, to choose something else."}})");
	CHECK(api::refusedAnswer(refusal, "/api").type == "application/problem+json");
	refusal = {.kind = RefusalKind::SignIn, .message = "Sign in first."};
	const http::Answer answer = api::refusedAnswer(refusal, "/api");
	CHECK(http::answerFault(answer) == std::nullopt);
	CHECK(http::answerHead(answer, {}).contains("WWW-Authenticate: Bearer"));
}

TEST_CASE("api: an answer's tag differs whenever the answer does") {
	const http::Answer one = api::readAnswer({.value = {1, 2}, .version = 4812});
	CHECK(*one.body == R"({"value":[1,2],"version":4812})");
	CHECK(one.tag.starts_with("\"4812-"));
	CHECK(one.tag == api::readAnswer({.value = {1, 2}, .version = 4812}).tag);
	CHECK(one.tag != api::readAnswer({.value = {1, 3}, .version = 4812}).tag); // for another viewer, say
	CHECK(*api::runAnswer({.value = nullptr, .version = 1, .undo = "u"}).body ==
	      R"({"value":null,"version":1,"undo":"u"})");
}

TEST_CASE("sha256: signing with a key, as RFC 4231 says") {
	CHECK(sha256::keyedHex("Jefe", "what do ya want for nothing?") ==
	      "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
	CHECK(sha256::keyedHex(std::string(131, '\xaa'), "Test Using Larger Than Block-Size Key - Hash Key First") ==
	      "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
	CHECK(sha256::sameSecret("abc", "abc"));
	CHECK_FALSE(sha256::sameSecret("abc", "abd"));
	CHECK_FALSE(sha256::sameSecret("abc", "ab"));
	CHECK_FALSE(sha256::sameSecret("", "a"));
}
