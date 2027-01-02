/// @file
/// The sign-in steps: signIn and signOut, for the connections whose "auth" declares a provider, and for those to a
/// server (RFC 0009). The first run the host's Identity (net::SignIn); its tokens, and a server's session, never reach
/// the document, the state or a step.

#include "Engine.hpp"

namespace affresco::format {

namespace {

/// Whether a connection is to a server, which signs in by code or token. @param engine The runtime.
/// @param name The connection. @return Whether it is.
bool isServer(const Engine& engine, const std::string& name) {
	const ConnectionSpec* spec = engine.connections.specOf(name);
	return spec && spec->contract;
}

/// "signIn" for a server: with the code or the token the person gave. Its answer runs "onDone", or "onError" with the
/// refusal: {code, message}.
/// @param s The step.
/// @param name The connection.
void signInToServer(const Running& s, const std::string& name) {
	const char* way = s.step.contains("code") ? "code" : "token";
	if(!s.step.contains(way) || (s.step.contains("code") && s.step.contains("token")))
		fail(s.where, R"(signing in to a server takes a "code" or a "token")");
	const json secret = s.value(way);
	if(!secret.is_string() || secret.get_ref<const std::string&>().empty())
		fail(s.where + "." + way, "expected a text");
	auto succeeded =
	    s.steps.later(s.step.value("onDone", json::array()), s.sender, s.event, s.kept(), s.where + ".onDone");
	const SharedScope locals = s.kept();
	const auto failure = std::make_shared<const Scope>(Scope{locals.get(), locals, json::object(), {}, {}});
	auto failed =
	    s.steps.later(s.step.value("onError", json::array()), s.sender, s.event, failure, s.where + ".onError");
	Engine& engine = s.steps.engine();
	const bool started = engine.connections.servers().signIn(
	    name, way, secret.get<std::string>(),
	    [alive = std::weak_ptr<bool>(engine.alive), succeeded = std::move(succeeded), failed = std::move(failed),
		 failure](const std::optional<remote::Refusal>& refusal) {
		    if(!alive.lock()) return;
		    if(!refusal) return succeeded();
		    failure->vars = json{{"error", {{"code", refusal->kind}, {"message", refusal->message}}}};
		    failed();
	    });
	if(!started) fail(s.where, "the host doesn't let this app reach '" + name + "'");
}

/// "signIn": signs in to a connection's provider, then runs "onDone", or "onError" with the error.
/// @param s The step.
void signIn(const Running& s) {
	const std::string name = string(s.deciding("signIn"), s.where + ".signIn");
	s.steps.checkControl(s.where);
	Engine& engine = s.steps.engine();
	if(isServer(engine, name)) return signInToServer(s, name);
	if(!engine.identity) fail(s.where, "this host has no sign-in");
	const json onDone = s.step.value("onDone", json()), onError = s.step.value("onError", json());
	auto succeeded = s.steps.later(onDone, s.sender, s.event, s.kept(), s.where + ".onDone");
	// Both tasks are made now, while the sender is alive: a task finds it again by its record, or runs from the root.
	// The error goes into a scope of its own that the failure task reads once it is filled.
	const SharedScope locals = s.kept();
	const auto failure = std::make_shared<const Scope>(Scope{locals.get(), locals, json::object(), {}, {}});
	auto failed = s.steps.later(onError, s.sender, s.event, failure, s.where + ".onError");
	// `name = name` captures a std::string, not a const one, so moving the callback never copies (or throws).
	engine.identity->signIn(name, [&engine, alive = std::weak_ptr<bool>(engine.alive), succeeded = std::move(succeeded),
	                               failed = std::move(failed), done = !onDone.is_null(), failing = !onError.is_null(),
	                               failure, name = name](std::optional<std::string> error) {
		if(!alive.lock()) return; // the screen went away while signing in
		if(!error) {
			if(done) succeeded();
			return;
		}
		engine.report("AffrescoUI screen: sign-in to '" + name + "': " + *error);
		if(!failing) return;
		failure->vars = json{{"error", {{"code", "signIn"}, {"message", *error}}}};
		failed();
	});
}

/// Runs a sign-in step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else true.
std::optional<bool> runAuthStep(const Running& s) {
	if(s.step.contains("signIn")) {
		signIn(s);
		return true;
	}
	if(!s.step.contains("signOut")) return std::nullopt;
	const std::string name = string(s.deciding("signOut"), s.where + ".signOut");
	s.steps.checkControl(s.where);
	Engine& engine = s.steps.engine();
	if(engine.connections.servers().signOut(name)) return true;
	if(engine.identity) engine.identity->signOut(name);
	return true;
}

} // namespace

void registerAuthSteps(StepRegistry& registry) {
	registry.add({.name = "auth",
	              .steps = {{.name = "signIn",
	                         .keys = {"code", "token", "onDone", "onError"},
	                         .about = "Signs the person in to a connection's provider or server.",
	                         .control = true,
	                         .homeOnly = true,
	                         .hostOnly = true,
	                         .codedErrors = true},
	                        {.name = "signOut",
	                         .about = "Forgets a connection's sign-in and its kept token.",
	                         .control = true,
	                         .homeOnly = true}},
	              .run = runAuthStep});
}

} // namespace affresco::format
