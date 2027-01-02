/// @file
/// An app's folder is somebody else's word: what its files name stays in it, or where the person who serves it allowed.

#include "Infrastructures.hpp"
#include "Served.hpp"

#include <affresco/core/Folders.hpp>
#include <affresco/infrastructure/Plan.hpp>
#include <affresco/infrastructure/Provided.hpp>
#include <affresco/server/Program.hpp>

#include <doctest/doctest.h>

#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace affresco;
using namespace affresco::infrastructure;
using namespace affresco::infrastructure::test;
namespace fs = std::filesystem;

namespace {

/// A folder for an app, with another beside it that isn't the app's.
struct Place {
	Place() {
		fs::create_directories(app);
		fs::create_directories(other);
	}
	serving::test::Folder folder;            ///< Holds both.
	fs::path app = folder.path / "app";      ///< The app's.
	fs::path other = folder.path / "others"; ///< Another.
};

/// Writes a file that only its owner reads. @param file Its path. @param text What it holds.
void write(const fs::path& file, const std::string& text) {
	fs::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
	fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
}
/// Runs something that may be refused. @param body It. @return Why it was; "" if it wasn't.
template <typename Body> std::string why(const Body& body) {
	try {
		body();
	} catch(const std::exception& error) {
		return error.what();
	}
	return "";
}
/// The example's laptop with definitions of one's own, given. @param app The app's folder.
/// @param changes The definitions. @param outside What the person allowed. @return What it gives.
Provided given(const fs::path& app, const std::vector<std::pair<std::string, std::string>>& changes,
               const std::vector<fs::path>& outside = {}) {
	const server::Program& program = *server::test::osteria();
	return provide(Infrastructure(changed(changes), program), program,
	               {.app = app, .file = {}, .data = {}, .process = {}, .outside = outside});
}
/// The laptop, with its secrets elsewhere. @param where Its `:secrets`. @return The definition.
std::pair<std::string, std::string> secretsIn(const std::string& where) {
	return {"laptop", "(definfrastructure laptop \"L.\" :secrets " + where +
	                      " :connections {:payments {:url \"https://a.example\"} :printer {:private true}})"};
}
/// The main store, somewhere. @param path Its file. @return The definition.
std::pair<std::string, std::string> storeAt(const std::string& path) {
	return {"main", R"((defresource main "M." :is (sqlite ")" + path + "\"))"};
}

} // namespace

TEST_CASE("an app's folder: a path is in it when that is where it leads") {
	const Place place;
	write(place.app / "a/file", "1");
	CHECK(isWithin(place.app, place.app));
	CHECK(isWithin(place.app / "a/file", place.app));
	CHECK(isWithin(place.app / "not/there/yet", place.app));
	CHECK(isWithin(place.app / "a/../b", place.app));
	CHECK_FALSE(isWithin(place.app / "..", place.app));
	CHECK_FALSE(isWithin(place.app / "../others/file", place.app));
	CHECK_FALSE(isWithin(place.other, place.app));
	CHECK_FALSE(isWithin(place.folder.path / "app2", place.app)); // not by how its name begins
	CHECK(isWithin("anything", ""));                              // from the current folder
#ifndef _WIN32
	fs::create_directory_symlink(place.other, place.app / "out");
	fs::create_directory_symlink(place.app / "a", place.app / "in");
	fs::create_symlink(place.other / "nothing", place.app / "dangling");
	CHECK_FALSE(isWithin(place.app / "out/file", place.app));
	CHECK(isWithin(place.app / "in/file", place.app));
	CHECK_FALSE(isWithin(place.app / "dangling", place.app)); // writing it would make the other
	CHECK(isWithin(place.app / "out/file", place.other));
#endif
}

TEST_CASE("an app's folder: its infrastructure's secrets, records, files and answers stay in it") {
	const Place place;
	const std::string elsewhere = place.other.generic_string();
	const auto refused = [&](const std::pair<std::string, std::string>& change) {
		return why([&] { (void)given(place.app, {change}); });
	};
	CHECK(refused(storeAt("data/osteria.sqlite")).empty());
	const std::string key = refused(secretsIn("(files \"" + elsewhere + "\")"));
	CHECK(key.contains("laptop leads outside the app's folder: its secrets are read from " + elsewhere));
	CHECK(key.ends_with("Only the person who runs it allows that, a folder at a time: --outside " + elsewhere));
	CHECK(refused(secretsIn("(files \"../others\")")).contains("--outside"));
	CHECK(refused(secretsIn("(file \"../others/.secrets.lisp\")")).contains("--outside " + elsewhere));
	CHECK(refused(storeAt("../others/o.sqlite")).contains("main is " + elsewhere + "/o.sqlite"));
	CHECK(refused(storeAt(elsewhere + "/o.sqlite")).contains("--outside " + elsewhere));
	CHECK(refused({"photos", "(defresource photos \"P.\" :is (folder \"../..\"))"}).contains("photos is"));
	const std::string answers = R"(:secrets (file "s") :connections {:payments (answers ")" + elsewhere + "/a.lisp\")}";
	CHECK(refused({"laptop", "(definfrastructure laptop \"L.\" " + answers + ")"}).contains("payments is answered by"));
}

TEST_CASE("an app's folder: the person who serves it allows a folder outside it, and no other") {
	const Place place;
	write(place.other / "secrets/paymentsKey", "key-1\n");
	const std::string elsewhere = place.other.generic_string();
	const auto secrets = secretsIn("(files \"" + elsewhere + "/secrets\")");
	const auto store = storeAt(elsewhere + "/data/o.sqlite");
	const Provided allowed = given(place.app, {secrets, store}, {place.other});
	CHECK(allowed.secret("paymentsKey") == "key-1");
	CHECK(allowed.secretsFrom == (place.other / "secrets").string());
	CHECK(allowed.stores.at("main").file == fs::path(elsewhere) / "data/o.sqlite");
	const std::string half = why([&] { (void)given(place.app, {secrets, store}, {place.other / "secrets"}); });
	CHECK(half.contains("main is"));
	CHECK_FALSE(half.contains("its secrets"));
}

#ifndef _WIN32
TEST_CASE("an app's folder: a link in it leads nowhere else") {
	const Place place;
	write(place.other / "token", "theirs");
	write(place.app / "secrets/mine", "mine");
	fs::create_symlink(place.other / "token", place.app / "secrets/paymentsKey");
	const Provided one = given(place.app, {secretsIn("(files \"secrets\")")});
	CHECK_FALSE(one.secret("paymentsKey"));
	REQUIRE(one.missing.size() == 1);

	fs::create_symlink(place.other / "token", place.app / ".secrets.lisp");
	CHECK(why([&] { (void)given(place.app, {}); }).contains("its secrets are read from"));
	fs::remove(place.app / ".secrets.lisp");
	CHECK(why([&] { (void)given(place.app, {}); }).empty());
	// What is kept beside the records is written by its name
	fs::create_directory_symlink(place.other, place.app / "osteria.sqlite.changes");
	CHECK(why([&] { (void)given(place.app, {}); }).contains("beside it is a link"));
	fs::remove(place.app / "osteria.sqlite.changes");
	fs::create_symlink(place.other / "new.sqlite", place.app / "osteria.sqlite");
	CHECK(why([&] { (void)given(place.app, {}); }).contains("main is"));
}
#endif

TEST_CASE("an app's folder: a file is required by a plain name, in the folder of the one that requires it") {
	const Place place;
	write(place.other / "taken.lisp", "(ns shop.server.taken)\n(defn taken \"T.\" [] 1)\n");
	const auto requiring = [&](const std::string& name) {
		write(place.app / "server/index.server.lisp",
		      "(ns shop.server.index (:require " + name + "))\n(defserver shop \"S.\" :version 1)\n");
		return why([&] { (void)server::readServer(place.app / "server/index.server.lisp"); });
	};
	std::string dotted = (place.other / "taken").generic_string();
	for(char& c : dotted)
		if(c == '/') c = '.';
	const std::string plain = "letters, digits, - and _, with one dot between two";
	CHECK(requiring("shop.server." + dotted).contains(plain));
	CHECK(requiring("shop.server..taken").contains(plain));
	CHECK(requiring("shop.server.a..b").contains(plain));
	CHECK(requiring("shop.server.a.").contains(plain));
	CHECK(requiring("shop.server.a/b").contains(plain));
	write(place.app / "server/own.lisp", "(ns shop.server.own)\n(defn own \"O.\" [] 1)\n");
	CHECK(requiring("shop.server.own").empty());
#ifndef _WIN32
	fs::create_symlink(place.other / "taken.lisp", place.app / "server/linked.lisp");
	fs::create_directory_symlink(place.other, place.app / "server/area");
	CHECK(requiring("shop.server.linked").contains("a link that leads out of the server's folder"));
	CHECK(requiring("shop.server.area").contains("a link that leads out of the server's folder"));
#endif
	write(place.app / "app.lisp", "{:format affrescoui-app :version 1 :id shop :server \"../others/taken.lisp\"}");
	CHECK(why([&] { (void)serving::readApp(place.app); }).contains(":server is outside the app's folder"));
	CHECK(why([&] { (void)server::entryOf(place.app); }).contains(":server is outside the app's folder"));

	write(place.app / "infrastructure/laptop.infrastructure.lisp",
	      "(ns shop.infrastructure.laptop (:require shop.infrastructure." + dotted + "))\n");
	CHECK(why([&] {
		      (void)readInfrastructure(place.app / "infrastructure/laptop.infrastructure.lisp");
	      }).contains(plain));
}

TEST_CASE("an app's folder: an entry's health is a plain path, as it is written in a container's command") {
	const auto health = [](const std::string& path) {
		return refusal(changed({{"local", R"((defentry local "E." :listen "127.0.0.1:1" :health ")" + path + "\")"}}));
	};
	CHECK(health("/status/ready_1.txt").empty());
	for(const std::string bad : {"readyz", "/a b", "/a'b", "/a;b", "/a$b", "/a`b", "/a%27", "/a\\nb"})
		CHECK(health(bad).contains(":health is a path of letters, digits"));
}

TEST_CASE("an app's folder: the files for a container hold what a person has to allow") {
	const auto& program = *server::test::osteria();
	const Infrastructure container = example("container");
	CHECK(filesOf(nullptr, {container, program})
	          .at("compose.yaml")
	          .contains(R"("--outside","/data","--outside","/run/secrets","--allow-remote")"));
	const Infrastructure aws = example("aws");
	const json made = json::parse(filesOf(nullptr, {aws, program}).at("main.tf.json"))["resource"];
	const std::string web = made["aws_ecs_task_definition"]["web"]["container_definitions"];
	const std::string jobs = made["aws_ecs_task_definition"]["jobs"]["container_definitions"];
	CHECK(web.contains("--allow-remote"));
	CHECK_FALSE(web.contains("--outside")); // nothing of its own is on a disk
	CHECK_FALSE(jobs.contains("--allow-remote"));
}
