/// @file
/// Tests an app whose clients talk to its server (SCREEN_FORMAT.md, "Servers: a client of one"): which client opens,
/// the contract it reads, and what is said of a client that asks for what its contract doesn't have.

#include "Helpers.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Json.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>

namespace {

using affresco::json;
using affresco::Screen;

/// An app in a folder of its own, removed at the end: a server's contract, and the client "guest" in `clients/guest`.
struct App {
	std::filesystem::path folder = affresco::test::uniqueTemporaryPath("affrescoui-remote-app"); ///< The app's folder.

	/// Writes it. @param query The client's query. @param contract The contract's path, as the client writes it.
	explicit App(const std::string& query, const std::string& contract = "../../contract/guest.contract.lisp") {
		write("app.lisp",
		      R"({:format affrescoui-app :version 1 :id place :name "Place" :server "server/index.server.lisp"
 :clients {:console {:from contract :for [owner]}
           :guest {:entry "clients/guest/index.screen.lisp" :for [guest]}
           :pass {:entry "clients/pass/index.screen.lisp" :for [kitchen]}}})");
		write("contract/guest.contract.lisp",
		      R"({:format affrescoui-contract :version 1 :server place :role guest :commit abc
 :models {:dishes {:one dish :fields {:name (string :required true) :price (integer)}}}
 :queries {:menu {:arguments {:course (string)} :returns (list :of dish)}}
 :commands {:order {:arguments {:dish (reference :to dishes :required true)}}}})");
		for(const char* const client : {"guest", "pass"}) {
			const std::string at = std::format("clients/{}", client);
			write(at + "/app.lisp", std::format("{{:format affrescoui-app :version 1 :id {} :name \"Client\" "
			                                    ":entry index.screen.lisp :data {{:queries data.lisp}}}}",
			                                    client));
			write(at + "/data.lisp",
			      std::format(R"({{:connections {{:place {{:server "https://place.example" :contract "{}"}}}}
 :queries {{:menu {}}}}})",
			                  contract, query));
			write(at + "/index.screen.lisp",
			      "{:format affrescoui-screen :version 2 :root (label#shown :text \"{{length(data.menu)}}\")}");
		}
	}
	~App() {
		std::error_code ignored;
		std::filesystem::remove_all(folder, ignored);
	}
	App(const App&) = delete;
	App& operator=(const App&) = delete;
	App(App&&) = delete;
	App& operator=(App&&) = delete;

	/// Writes a file of it. @param path Its path in the folder. @param text What it holds.
	void write(const std::string& path, std::string_view text) const {
		std::filesystem::create_directories((folder / path).parent_path());
		std::ofstream(folder / path, std::ios::binary) << text;
	}
	/// Opens a client. @param name Which, or "" for the first.
	/// @return What went wrong, or "".
	[[nodiscard]] std::string open(const std::string& name) const {
		try {
			const Screen screen = Screen::fromApp(Screen::clientOf(folder, name), {}, Screen::History::InMemory);
			return "";
		} catch(const affresco::DocumentError& error) {
			return error.what();
		}
	}
};

} // namespace

TEST_CASE("remote app: a client opens by its name, the first written one without, each on its contract") {
	const App app("{:from place/menu :with {:course main} :pull [name]}");
	CHECK(Screen::clientOf(app.folder, "guest").filename() == "guest");
	CHECK(Screen::clientOf(app.folder, "pass").filename() == "pass");
	CHECK(Screen::clientOf(app.folder, "").filename() == "guest"); // the console is made from the contract
	CHECK_THROWS_WITH_AS(static_cast<void>(Screen::clientOf(app.folder, "nobody")), doctest::Contains("guest, pass"),
	                     affresco::DocumentError);
	CHECK(app.open("guest").empty());
	const Screen screen =
	    Screen::fromApp(app.folder, {}, Screen::History::InMemory); // the app itself: its first client
	const json connection = json::parse(screen.documentJson())["connections"]["place"];
	CHECK(connection["contract"]["commit"] == "abc"); // the document holds the contract, not its path
}

TEST_CASE("remote app: a query, a field or an argument the contract doesn't have is named, with what it has") {
	CHECK(App("{:from place/wines}").open("guest").contains("no query \"wines\" (it has menu)"));
	CHECK(App("{:from place/menu :pull [name left]}").open("guest").contains("left"));
	CHECK(App("{:from place/menu :with {:page 2}}").open("guest").contains("page"));
	CHECK(App("{:from place/menu :with {:course 2}}").open("guest").contains("course"));
	CHECK(App("{:from cellar/menu}").open("guest").contains("cellar"));
}

TEST_CASE("remote app: a contract is a file of the app or of the app it is a client of, and nothing else") {
	const std::string query = "{:from place/menu}";
	CHECK(App(query, "../../contract/kitchen.contract.lisp").open("guest").contains("it isn't there"));
	CHECK(App(query, "../../app.lisp").open("guest").contains("contract.lisp"));
	const App app(query, "../../../affrescoui-outside.contract.lisp");
	const std::filesystem::path outside = app.folder.parent_path() / "affrescoui-outside.contract.lisp";
	std::filesystem::copy_file(app.folder / "contract/guest.contract.lisp", outside,
	                           std::filesystem::copy_options::overwrite_existing);
	CHECK(app.open("guest").contains("outside the app's folder"));
	std::filesystem::remove(outside);
}

TEST_CASE("remote app: the restaurant's clients fit the contracts beside them") {
	const std::filesystem::path osteria = std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / "osteria";
	for(const char* const client : {"guest", "kitchen"}) {
		CAPTURE(client);
		CHECK_NOTHROW(
		    static_cast<void>(Screen::fromApp(Screen::clientOf(osteria, client), {}, Screen::History::InMemory)));
	}
}
