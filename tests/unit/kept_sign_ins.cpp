/// @file
/// The sessions that servers gave are kept for the app as it was opened (net::applicationAt), and for no other that
/// says the same id. In a store in memory: never the person's own.

#include "HistoryFiles.hpp"
#include "NetServer.hpp"

#include <affresco/core/SecretStore.hpp>
#include <affresco/net/Client.hpp>
#include <affresco/net/SignIn.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace fs = std::filesystem;
using affresco::net::applicationAt;

TEST_CASE("kept sign-ins: an app is the one of its id in its place, however the place is written") {
	const affresco::test::TemporaryFolder folder;
	const fs::path one = folder.path() / "one";
	const fs::path other = folder.path() / "other";
	fs::create_directories(one);
	fs::create_directories(other);
	const std::string name = applicationAt("osteria", one);
	CHECK(name.starts_with("osteria~"));
	CHECK(name == applicationAt("osteria", one / ""));
	CHECK(name == applicationAt("osteria", other / ".." / "one"));
	CHECK(name != applicationAt("osteria", other));
	CHECK(name != applicationAt("bistro", one));
#ifndef _WIN32
	fs::create_directory_symlink(one, folder.path() / "link");
	CHECK(name == applicationAt("osteria", folder.path() / "link"));
#endif
}

TEST_CASE("kept sign-ins: another app of the same id and server starts signed out") {
	const affresco::test::TemporaryFolder folder;
	affresco::test::ThreadExecutor executor;
	affresco::net::Client network(executor);
	const auto store = std::make_shared<affresco::MemorySecretStore>();
	const auto at = [&](const char* place) {
		affresco::net::SignInOptions options;
		options.store = store;
		options.application = applicationAt("osteria", folder.path() / place);
		return std::make_unique<affresco::net::SignIn>(executor, network, std::move(options));
	};
	const std::string server = "https://osteria.example.com";
	at("mine")->keep(server, "a session");
	CHECK(at("mine")->kept(server) == "a session");
	CHECK_FALSE(at("shared")->kept(server));
	CHECK_FALSE(at("mine")->kept("https://elsewhere.example.com"));
	at("shared")->keep(server, ""); // nor does it end the first one's
	CHECK(at("mine")->kept(server) == "a session");
}
