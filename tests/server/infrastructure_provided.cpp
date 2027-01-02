/// @file
/// What an infrastructure gives a server on this machine: its files, its secrets, its clock, and the server run on it.

#include "Infrastructures.hpp"

#include <GitIndex.hpp>

#include <affresco/infrastructure/Provided.hpp>
#include <affresco/server/Cases.hpp>

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

using namespace affresco;
using namespace affresco::infrastructure;
using namespace affresco::infrastructure::test;
namespace fs = std::filesystem;

namespace {

/// The example's folder. @return It.
fs::path osteriaFolder() { return fs::path(AFFRESCOUI_EXAMPLES) / "osteria"; }

/// A folder of a test's own, removed after it.
class Folder {
public:
	/// Makes it. @param name A part of its name.
	explicit Folder(const std::string& name)
	    : path_(fs::temp_directory_path() /
		        ("affrescoui-" + name + "-" +
		         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
		fs::create_directories(path_);
	}
	~Folder() {
		std::error_code error;
		fs::remove_all(path_, error);
	}
	Folder(const Folder&) = delete;
	Folder& operator=(const Folder&) = delete;
	Folder(Folder&&) = delete;
	Folder& operator=(Folder&&) = delete;
	/// Writes a file that only its owner reads. @param name Its name. @param text What it holds. @return It.
	fs::path write(const std::string& name, std::string_view text) const {
		const fs::path file = path_ / name;
		fs::create_directories(file.parent_path());
		std::ofstream(file, std::ios::binary) << text;
		fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
		return file;
	}
	/// Where it is. @return It.
	[[nodiscard]] const fs::path& path() const noexcept { return path_; }

private:
	fs::path path_; ///< See path().
};

/// What the example's laptop gives with an app's folder elsewhere. @param app The folder. @return It.
Provided laptopIn(const fs::path& app) {
	return provide(example("laptop"), *server::test::osteria(), {.app = app, .file = {}, .data = {}, .process = {}});
}
/// Why the laptop's secrets are refused. @param app The app's folder. @return The error; "" if they aren't.
std::string refusedIn(const fs::path& app) {
	try {
		(void)laptopIn(app);
	} catch(const DocumentError& error) {
		return error.what();
	}
	return "";
}
/// An index of version 2 with one file. @param path Its path. @return Its bytes.
std::string indexWith(const std::string& path) {
	std::string index("DIRC\0\0\0\2\0\0\0\1", 12);
	index += std::string(60, 'x');
	index += '\0';
	index += static_cast<char>(path.size());
	index += path;
	index += std::string(8 - (62 + path.size()) % 8, '\0');
	return index;
}

} // namespace

TEST_CASE("infrastructure: the laptop gives a file, an address and a day of telemetry") {
	const Folder app("laptop");
	const Provided laptop = laptopIn(app.path());
	CHECK(laptop.stores.at("main").file == app.path() / "osteria.sqlite");
	CHECK(laptop.files.at("photos") == app.path() / "photos");
	CHECK(laptop.entry.listen == "127.0.0.1:7420");
	CHECK_FALSE(laptop.allowRemote);
	CHECK(laptop.telemetry.to == Telemetered::To::Table);
	CHECK(laptop.telemetry.file == laptop.stores.at("main").file);
	CHECK(laptop.telemetry.keepMs == 86'400'000);
	CHECK(laptop.connections.at("payments").url == "https://sandbox.payments.example.com");
	CHECK(laptop.connections.at("printer").isPrivate);
	CHECK(laptop.isLive);
	CHECK(laptop.openGraphql);
	CHECK(laptop.deleteAfterMs == 86'400'000);
	CHECK(laptop.clock == nullptr);
	CHECK(laptop.process.jobs.size() == 1);
	REQUIRE(laptop.missing.size() == 1);
	CHECK(laptop.missing.front() ==
	      "the secret paymentsKey has no value (The payment provider's key: it signs its webhook and our calls.) in "
	      ".secrets.lisp: {:paymentsKey \"...\"}");
}

TEST_CASE("infrastructure: the memory one gives a fixed clock, faults and answers written down") {
	const Opened memory = openInfrastructure(osteriaFolder(), "memory", *server::test::osteria());
	const Provided& given = memory.provided;
	CHECK(given.stores.at("main").file.empty());
	CHECK(given.entry.loopback);
	REQUIRE(given.clock);
	CHECK(*given.clock == server::test::evening);
	CHECK(given.seed == 7);
	CHECK(given.faults.deliverTwice);
	CHECK(given.faults.stopBetweenSteps);
	CHECK(given.telemetry.to == Telemetered::To::Memory);
	CHECK(given.missing.empty());
	CHECK(given.connections.at("payments").isRecorded);
	CHECK(fs::is_regular_file(given.connections.at("payments").answers));
	CHECK(fs::is_regular_file(given.models.at("assistant").answers));
	const server::Environment environment = given.environment();
	CHECK(environment.clock() == server::test::evening);
	CHECK(environment.ids() == given.environment().ids()); // the seed's, on every machine
}

TEST_CASE("infrastructure: on a laptop, a system outside this machine is called only if the document says so") {
	const server::Program& program = *server::test::osteria();
	const auto laptopWith = [&](const std::string& connections) {
		const std::string says =
		    R"((definfrastructure laptop "One process." :secrets (file ".secrets.lisp") :connections )" + connections +
		    ")";
		return provide(Infrastructure(changed({{"laptop", says}}), program), program,
		               {.app = "app", .file = "app/laptop.infrastructure.lisp", .data = {}, .process = ""})
		    .refused;
	};
	const auto none = laptopWith("{}");
	REQUIRE(none.size() == 2);
	CHECK(none.at("payments") ==
	      "payments (payments.example.com) is outside this machine, and laptop doesn't say to call it. Add to "
	      "laptop.infrastructure.lisp: :connections {:payments {:url \"https://...\"}}, with its sandbox's address, or "
	      "its "
	      "real one to call it on purpose.");
	CHECK(none.at("printer").contains(":connections {:printer {:private true}}"));

	const std::string printer = ":printer {:private true}}";
	CHECK(laptopWith("{:payments {:url \"https://sandbox.payments.example.com\"} " + printer).empty());
	CHECK(laptopWith("{:payments {:url \"https://payments.example.com\"} " + printer).empty()); // on purpose
	CHECK(laptopWith("{:payments (answers \"cases/payments.answers.lisp\") " + printer).empty());
	CHECK(laptopWith("{:payments {:private true} " + printer).contains("payments")); // a public host isn't private

	const Infrastructure usual(usualInfrastructure("laptop", program), program);
	const auto refused = provide(usual, program, {.app = "app", .file = {}, .data = {}, .process = ""}).refused;
	CHECK(refused.at("payments").contains("named in app.lisp under :infrastructure"));
	CHECK(provide(Infrastructure(usualInfrastructure("memory", program), program), program,
	              {.app = "app", .file = {}, .data = {}, .process = ""})
	          .refused.size() == 2);
	CHECK(openInfrastructure(osteriaFolder(), "memory", program).provided.refused.empty());
	CHECK(openInfrastructure(osteriaFolder(), "container", program, {}, "all", {"/data", "/run/secrets"})
	          .provided.refused.empty()); // it is served
}

TEST_CASE("infrastructure: the example's server runs on the memory one, and on the laptop's file after a restart") {
	const auto order = [](const Provided& given, bool place) {
		OpenStores stores(given);
		server::Environment environment = given.environment();
		if(!given.clock) environment.clock = [] { return server::test::evening; }; // the kitchen's hours
		stores.addTo(environment);
		server::Server server(server::test::osteria(), environment);
		if(place) {
			stores.at("main").insert(
			    "dishes", {{"id", "dish_carbonara"}, {"name", "Carbonara"}, {"course", "main"}, {"price", 1400}},
			    "test");
			server::Request run;
			run.verb = server::Verb::Run;
			run.name = "placeOrder";
			run.with = server::test::carbonara();
			run.key = "one";
			(void)server::test::done(server.call(server::test::Room::guest(7), run));
		}
		server::Request read;
		read.name = "tableOrder";
		return server::test::done(server.call(server::test::Room::guest(7), read)).value;
	};
	const Opened memory = openInfrastructure(osteriaFolder(), "memory", *server::test::osteria());
	CHECK(order(memory.provided, true)["total"] == 2800);
	const Folder app("restart");
	const Provided laptop = laptopIn(app.path());
	CHECK(order(laptop, true)["total"] == 2800);
	CHECK(order(laptop, false)["total"] == 2800);
}

TEST_CASE("infrastructure: a secrets' file is read, unless others can read it or git keeps it") {
	const Folder app("secrets");
	const fs::path file = app.write(".secrets.lisp", R"({:paymentsKey "key-1" :unused "x"})");
	const Provided laptop = laptopIn(app.path());
	CHECK(laptop.missing.empty());
	CHECK(laptop.secret("paymentsKey") == "key-1");
	CHECK_FALSE(laptop.secret("unused")); // no definition of the server reaches it
#ifndef _WIN32
	fs::permissions(file, fs::perms::others_read, fs::perm_options::add);
	CHECK(refusedIn(app.path()).find("can be read by others on this machine: run chmod 600") != std::string::npos);
	fs::permissions(file, fs::perms::others_read, fs::perm_options::remove);
#endif
	(void)app.write(".git/index", indexWith("other.lisp"));
	CHECK(refusedIn(app.path()).empty());
	(void)app.write(".git/index", indexWith(".secrets.lisp"));
	CHECK(refusedIn(app.path()).find("is tracked by git") != std::string::npos);
	(void)app.write(".git/index", "nonsense");
	CHECK(refusedIn(app.path()).find("index can't be read") != std::string::npos);
	fs::remove_all(app.path() / ".git");
	(void)app.write(".git", "gitdir: /nowhere/of/a/worktree\n");
	CHECK(refusedIn(app.path()).find("index can't be read") != std::string::npos);
	fs::remove(app.path() / ".git");
	(void)app.write(".secrets.lisp", R"({:paymentsKey "key-1")");
	const std::string broken = refusedIn(app.path());
	CHECK(broken.find("is a map") != std::string::npos);
	CHECK(broken.find("key-1") == std::string::npos); // an error never holds a value
}

TEST_CASE("infrastructure: a repository's index is read in each of its versions, and never past its end") {
	const std::string index = indexWith("a/.secrets.lisp");
	const auto paths = pathsOfIndex(index, 20);
	REQUIRE(paths);
	CHECK(paths.value() == std::vector<std::string>{"a/.secrets.lisp"});
	for(std::size_t size = 0; size < index.size(); ++size) CHECK_FALSE(pathsOfIndex(index.substr(0, size), 20));
	// Version 4 leaves out what a path shares with the one before: "a/b", then "a/c"
	std::string four("DIRC\0\0\0\4\0\0\0\2", 12);
	const std::string stat(60, 'x');
	four += stat + std::string("\0\3", 2) + std::string("\0a/b\0", 5);
	four += stat + std::string("\0\3", 2) + std::string("\1c\0", 3);
	const auto shared = pathsOfIndex(four, 20);
	REQUIRE(shared);
	CHECK(shared.value() == std::vector<std::string>{"a/b", "a/c"});
	const std::optional<bool> own = isTracked(fs::path(AFFRESCOUI_EXAMPLES) / "osteria/app.lisp");
	if(own) CHECK(*own); // the checkout's own index, where there is one
}

TEST_CASE("infrastructure: the container's secrets are files, and its telemetry goes to a collector") {
	const Folder app("container");
	(void)app.write("run/paymentsKey", "key-2\n");
	json source = readInfrastructure(fileOf("container"));
	std::string& top = source["program"]["container.infrastructure.lisp"]["container"].get_ref<std::string&>();
	top.replace(top.find("/run/secrets"), 12, "run");
	const Infrastructure container(source, *server::test::osteria());
	const Provided given = provide(container, *server::test::osteria(),
	                               {.app = app.path(), .file = {}, .data = {}, .process = {}, .outside = {"/data"}});
	CHECK(given.secret("paymentsKey") == "key-2");
	CHECK(given.allowRemote);
	CHECK(given.entry.behindProxy);
	CHECK(given.telemetry.to == Telemetered::To::Otlp);
	CHECK(given.telemetry.address == "http://collector:4318");
	CHECK(given.models.at("assistant").url == "http://models:11434");
	CHECK(given.stores.at("main").file.generic_string() == "/data/osteria.sqlite");
	CHECK_FALSE(given.openGraphql);
}

TEST_CASE("infrastructure: what this build can't run on, and what isn't there, is refused by name") {
	const auto refusal = [](const std::string& name) -> std::string {
		try {
			(void)openInfrastructure(osteriaFolder(), name, *server::test::osteria(), {}, "web");
		} catch(const DocumentError& error) {
			return error.what();
		}
		return "";
	};
#ifdef AFFRESCOUI_WITH_POSTGRES
	CHECK(refusal("aws").find("main is a PostgreSQL with no address this build can sign in to") != std::string::npos);
#else
	CHECK(refusal("aws").find("main is a PostgreSQL there, which this build of the server can't use yet") !=
	      std::string::npos);
#endif
	CHECK(refusal("gcp").find("no adapter for Google Cloud yet") != std::string::npos);
	CHECK(refusal("moon").find("no infrastructure called moon: it has laptop, memory") != std::string::npos);
	CHECK(refusal("memory").find("has no process called \"web\": it has all") != std::string::npos);
}
