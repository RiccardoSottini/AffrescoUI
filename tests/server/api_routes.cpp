/// @file
/// A program's own routes: what they are given, how their caller is checked and what they answer (RFC 0009
/// section 3.6).

#include "ApiHarness.hpp"
#include "Changed.hpp"
#include "Lent.hpp"

#include <affresco/api/Routes.hpp>
#include <affresco/core/Sha256.hpp>
#include <affresco/lisp/Program.hpp>

#include <chrono>
#include <stdexcept>

using namespace affresco;
using namespace affresco::server;
using namespace affresco::server::test;

namespace {

/// A server with routes of each kind.
constexpr const char* desk = R"lisp(
(defserver desk "A front desk." :serve {:http "/v1"} :signIn {:code {:gives guest} :token {:gives owner}} :limits {})
(defresource main "The records." :is store)
(defsecret doorKey "A key.")
(defmodel notes "Notes." :one note :fields {:text (string :maxLength 100)})
(defrole guest "A guest." :from code)
(defrole owner "The owner." :from code)
(defroute page "What it was asked with."
  :get "/notes/{note}"
  :public true
  :as owner
  :cache 60
  :path {:note (integer :minimum 1 :required true)}
  :query {:limit (integer :default 10 :maximum 50) :tags (list :of (string :maxLength 9) :maxItems 3)}
  :headers {:language {:name "Accept-Language" :type (string :maxLength 20)}}
  :cookies {:seen (string :maxLength 5)}
  [request]
  {:body request :headers {"Content-Language" "it"} :cookies {:seen {:value "1" :keep "30d"}}})
(defroute mine "Something for whoever is signed in." :get "/mine" :for guest [request] {:body viewer.id})
(defroute form "A form." :post "/form" :public true :as owner :maxKb 1
  :body {:name (string :required true :maxLength 9) :count (integer :minimum 1)}
  [request]
  {:status 201 :body request.body})
(defroute wrong "It answers nonsense." :get "/wrong" :public true :as owner [request] {:color "red"})
(defroute thief "It takes the session." :get "/thief" :public true :as owner [request] {:cookies {:sid "mine"}})
(defroute quiet "It answers nothing." :delete "/quiet" :public true :as owner [request] nil)
)lisp";

/// Builds a program from one file. @param text The file. @return It.
std::shared_ptr<const Program> programOf(const std::string& text) {
	json document = {{"format", serverFormat}, {"version", 1}};
	json& file = document["program"]["index.server.lisp"];
	for(const lisp::Entry& entry : lisp::splitEntries(text, "index.server.lisp")) file[entry.name] = entry.text;
	return std::make_shared<const Program>(document, "c1");
}

/// The provider's call, signed. @param api The server. @param body What it says. @param event The event's id.
/// @param key The key it signs with. @return The answer.
http::Answer paid(const ApiRoom& api, const json& body, const std::string& event, const std::string& key) {
	const std::string text = body.dump();
	return api.send("POST", "/hooks/payments",
	                {{.name = "x-signature", .value = "sha256=" + sha256::keyedHex(key, text)},
	                 {.name = "x-event-id", .value = event}},
	                text);
}

} // namespace

TEST_CASE("api: the example's payment hook marks an order paid, once, and only when it is signed") {
	ApiRoom api;
	const json order = bodyOf(api.post("table-7", "/api/placeOrder", carbonara(), "k1"))["value"];
	const json body = {{"order", order["id"]}, {"amount", 2800}, {"currency", "EUR"}}; // it sends more than it declares
	CHECK(paid(api, body, "evt_1", "another key").status == 401);
	CHECK(api.send("POST", "/hooks/payments", {{.name = "x-event-id", .value = "evt_1"}}, body.dump()).status == 401);
	const http::Answer done = paid(api, body, "evt_1", the(api.secret));
	CHECK(done.status == 204);
	CHECK(paid(api, body, "evt_1", the(api.secret)).status == 204);
	CHECK(bodyOf(api.get("owner", "/api/nodes/" + order["id"].get<std::string>()))["value"]["state"] == "paid");
	CHECK(paid(api, {{"order", order["id"]}}, "evt_2", the(api.secret)).status == 422);
	CHECK(bodyOf(paid(api, {{"amount", -1}, {"order", order["id"]}}, "evt_2", the(api.secret)))["at"] == "body.amount");
	CHECK(bodyOf(paid(api, body, "", the(api.secret)))["kind"] != "failed");
	api.secret.reset(); // a secret that isn't set lets nobody in
	CHECK(paid(api, body, "evt_3", "").status == 500);
}

TEST_CASE("api: a route is given what it declares, and nothing else") {
	const ApiRoom api(programOf(desk));
	const http::Answer answer = api.send("GET", "/notes/3?limit=5&other=1",
	                                     {{.name = "accept-language", .value = "it"},
	                                      {.name = "x-other", .value = "1"},
	                                      {.name = "authorization", .value = "Bearer owner"},
	                                      {.name = "cookie", .value = "seen=yes; sid=owner"}});
	CHECK(answer.status == 200);
	CHECK(bodyOf(answer) == json{{"method", "GET"},
	                             {"path", {{"note", 3}}},
	                             {"query", {{"limit", 5}}},
	                             {"headers", {{"language", "it"}}},
	                             {"cookies", {{"seen", "yes"}}}});
	CHECK(answer.cache == "public, max-age=60");
	const std::string head = http::answerHead(answer, {.secure = true});
	CHECK(head.contains("Content-Language: it"));
	CHECK(head.contains("Set-Cookie: seen=1; Path=/; HttpOnly; SameSite=Lax; Secure; Max-Age=2592000"));
	CHECK(bodyOf(api.send("GET", "/notes/3"))["query"]["limit"] == 10);
	CHECK(bodyOf(api.send("GET", "/notes/3?tags=%5B%22a%22%5D"))["query"]["tags"] == json{"a"});
	CHECK(api.send("GET", "/notes/0").status == 422);
	CHECK(api.send("GET", "/notes/three").status == 422);
	CHECK(api.send("GET", "/notes/3?limit=51").status == 422);
}

TEST_CASE("api: a route that isn't public is for its roles") {
	const ApiRoom api(programOf(desk));
	CHECK(api.send("GET", "/mine").status == 401);
	CHECK(*api.get("table-7", "/mine").body == "table-7");
	CHECK(api.get("table-7", "/mine").type == "text/plain; charset=utf-8");
	CHECK(api.get("owner", "/mine").status == 404);
}

TEST_CASE("api: a route that acts as a role isn't reached with a part of somebody's rights") {
	Edited edited;
	edited.put("menu", "controller.lisp", "cheaper",
	           "(defroute cheaper \"It acts as the owner.\" :post \"/cheaper\" :for guest :as owner [request]\n"
	           "  (run setPrice {:dish \"dish_carbonara\" :price 1} :key \"k\")\n  {:status 204})");
	Lent lent(edited.program());
	const Viewer seat = lent.table(7);
	Viewer who;
	http::Router router;
	api::ApiOptions given;
	given.ask = [&](const std::function<Answer(Server&)>& question) { return question(lent.room.server); };
	given.post = [&](const std::function<void(Server&)>& job) {
		job(lent.room.server);
		return true;
	};
	given.signIn = [&](const http::Call&) { return api::Caller{.viewer = who, .session = "s"}; };
	addApi(router, lent.room.server.running(), std::move(given));
	const http::Gate gate{http::ServerOptions{}, 7420};
	const auto post = [&](const Viewer& viewer) {
		who = viewer;
		http::Request request;
		request.method = "POST";
		request.path = "/cheaper";
		request.host = "127.0.0.1:7420";
		http::Router::Match match = router.match(request.method, request.path);
		REQUIRE(match.route);
		return match.route->handler(gate.callOf(request, match, {.address = "127.0.0.1", .secure = false})).status;
	};
	CHECK(post(lent.handed(seat, {{"to", "agent/reader"}, {"may", {"read"}}})) == 404);
	CHECK(post(lent.handed(seat, {{"to", "agent/cheap"}, {"when", "(<= it.total 3000)"}})) == 404);
	CHECK(post(lent.handed(seat, {{"to", "agent/once"}, {"runs", 1}})) == 404);
	CHECK(post(seat) == 204);
}

TEST_CASE("api: a route takes a form or JSON, and its answer is checked") {
	const ApiRoom api(programOf(desk));
	const http::Answer form =
	    api.send("POST", "/form", {{.name = "content-type", .value = "application/x-www-form-urlencoded"}},
		         "name=Ada&count=2&more=1");
	CHECK(form.status == 201);
	CHECK(bodyOf(form) == json{{"name", "Ada"}, {"count", 2}});
	CHECK(bodyOf(api.send("POST", "/form", {}, R"({"name":"Ada"})")) == json{{"name", "Ada"}});
	CHECK(api.send("POST", "/form", {}, "[]").status == 422);
	CHECK(api.send("POST", "/form", {}, "{").status == 422);
	CHECK(api.send("POST", "/form").status == 422);
	CHECK(api.send("DELETE", "/quiet").status == 204);
	for(const char* path : {"/wrong", "/thief"}) {
		const http::Answer answer = api.send("GET", path);
		CHECK(answer.status == 500);
		CHECK_FALSE(answer.body->contains("red"));
		CHECK(answer.cookies.empty());
	}
}

TEST_CASE("api: the program says where its queries and commands are served") {
	const ApiRoom api(programOf(desk));
	CHECK(api.send("GET", "/v1/notes").status == 401);
	CHECK(api.send("GET", "/api/notes").status == 404);
}

TEST_CASE("api: a route that can't be served is refused with a sentence") {
	const auto why = [](const std::string& more, const std::string& path = "") -> std::string {
		const std::string base = R"((defserver desk "A desk." :signIn {:code {:gives guest}} :limits {})
(defresource main "The records." :is store) (defsecret doorKey "A key.") (defrole guest "A guest." :from code)
(defmodel notes "Notes." :one note :fields {:text (string :maxLength 100)}) )";
		try {
			const ApiRoom api(programOf(base + more), path);
		} catch(const std::invalid_argument& error) {
			return error.what();
		}
		return "";
	};
	const auto route = [](const std::string& keys) {
		return "(defroute door \"A door.\" :public true :as guest " + keys + " [request] nil)";
	};
	CHECK(why(route(":get \"/door\"")).empty());
	CHECK(why(route(":get \"/api/door\"")).contains("is under /api"));
	CHECK(why(route(":get \"/door/{id}\"")).contains("name different things"));
	CHECK(why(route(":get \"/door\" :headers {:who {:name \"Authorization\" :type (string :maxLength 9)}}"))
	          .contains("\"authorization\", which is the engine's"));
	CHECK(
	    why(route(":get \"/door\" :cookies {:sid (string :maxLength 9)}")).contains("\"sid\", which is the engine's"));
	CHECK(why(route(":post \"/door\" :verify (password :header \"X\")")).contains("\"password\", which isn't known"));
	CHECK(
	    why(route(":post \"/door\" :verify (signature :header \"X-S\" :secret none)")).contains("no defsecret names"));
	CHECK(why(route(":get \"/door\" :verify (signature :header \"X-S\" :secret doorKey)")).contains("has none"));
	CHECK(why("(defquery contract \"One.\" :from notes)").contains("rename it"));
	CHECK(why("(defquery contract \"One.\" :from notes)", "/api").contains("rename it"));
}

TEST_CASE("api: how long a cookie is kept") {
	using namespace std::chrono_literals;
	CHECK(api::keepOf("30d") == 720h);
	CHECK(api::keepOf("15m") == 15min);
	CHECK(api::keepOf("0s") == 0s);
	CHECK(api::keepOf("9999d") == 9600h);
	for(const char* text : {"", "d", "3", "-1d", "3w", "3dd", "99999999999999999999d"})
		CHECK_FALSE(api::keepOf(text).has_value());
}
