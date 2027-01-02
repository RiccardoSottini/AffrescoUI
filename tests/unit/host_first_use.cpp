/// @file
/// Unit tests of host::FirstUse: what an app in a page of a browser may be asked about, and when.

#include "../../apps/ui/launcher/FirstUse.hpp"

#include <doctest/doctest.h>

#include <string>

using affresco::format::AppCapability;
using affresco::format::AppManifest;
using host::FirstUse;

namespace {

/// An app that declares two servers, and things no page has.
/// @return Its manifest.
AppManifest declaring() {
	AppManifest app;
	app.id = "notes";
	app.name = "Notes";
	app.capabilities = {{.kind = AppCapability::Kind::Program, .name = "shell", .why = "Runs your shell."},
	                    {.kind = AppCapability::Kind::Network, .name = "https://api.example.com", .why = "Syncs."},
	                    {.kind = AppCapability::Kind::Folder, .name = "workspace", .why = "Saves.", .write = true},
	                    {.kind = AppCapability::Kind::Network, .name = "https://*.example.net", .why = "Pictures."},
	                    {.kind = AppCapability::Kind::Microphone, .name = "microphone", .why = "Dictation."}};
	return app;
}

/// The name of the capability asked about for an address.
/// @param first The app's questions.
/// @param url The address.
/// @return It, or "" for none.
std::string askedFor(FirstUse& first, const std::string& url) {
	const auto capability = first.wanted(url);
	return capability ? capability->name : std::string();
}

} // namespace

TEST_CASE("first use: a page gives the network alone, so nothing else is asked about") {
	for(const AppCapability& capability : declaring().capabilities)
		CHECK(host::pageGives(capability) == (capability.kind == AppCapability::Kind::Network));
	AppManifest app = declaring();
	std::erase_if(app.capabilities, [](const AppCapability& capability) { return host::pageGives(capability); });
	CHECK(FirstUse(app, {}).empty());
}

TEST_CASE("first use: only a server the app declares is asked about, whatever address it tries") {
	FirstUse first(declaring(), {});
	CHECK(askedFor(first, "https://evil.example.org/").empty());
	CHECK(askedFor(first, "https://api.example.com.example.org/").empty());
	CHECK(askedFor(first, "http://api.example.com/").empty()); // not encrypted
	CHECK(askedFor(first, "https://api.example.com:8443/").empty());
	CHECK(askedFor(first, "javascript:alert(1)").empty());
	CHECK(askedFor(first, "").empty());
	CHECK(askedFor(first, "https://api.example.com/items?page=2") == "https://api.example.com");
}

TEST_CASE("first use: one question at a time, and an answered one is not asked again") {
	FirstUse first(declaring(), {});
	CHECK(askedFor(first, "https://api.example.com/") == "https://api.example.com");
	CHECK(askedFor(first, "https://api.example.com/").empty()); // it is being asked
	CHECK(askedFor(first, "https://cdn.example.net/").empty());
	first.postponed(); // another question was in the way
	CHECK(askedFor(first, "https://api.example.com/") == "https://api.example.com");
	first.answered(); // a no: the app's next tries ask nothing
	CHECK(askedFor(first, "https://api.example.com/").empty());
	CHECK(askedFor(first, "wss://cdn.example.net/live") == "https://*.example.net");
	first.answered();
	CHECK(first.empty());
}

TEST_CASE("first use: what the person decided before is not asked about") {
	FirstUse first(declaring(), {{"network:https://api.example.com", true}, {"network:https://*.example.net", false}});
	CHECK(first.empty());
	CHECK(askedFor(first, "https://cdn.example.net/").empty());
}
