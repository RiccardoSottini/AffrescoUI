/// @file
/// Screens written in the Lisp notation load as the same document as their JSON: a real template converted
/// whole, and an app whose entry and one include are Lisp while its other files stay JSON.

#include "Examples.hpp"

#include <affresco/affresco.hpp>
#include <affresco/notation/Notation.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

using affresco::json;
using affresco::Screen;
using affresco::notation::Notation;

namespace {

/// A copy of two example folders in a folder of its own, removed when the test ends.
class Copy {
public:
	/// Copies `examples/<app>` and `examples/shared`, which its apps include from, side by side.
	/// @param app The app's folder name.
	explicit Copy(const std::string& app) {
		const std::filesystem::path examples = AFFRESCOUI_EXAMPLES_DIRECTORY;
		root_ =
		    std::filesystem::temp_directory_path() / ("affrescoui-notation-" + std::to_string(std::random_device()()));
		std::filesystem::create_directories(root_);
		std::filesystem::copy(examples / app, root_ / app, std::filesystem::copy_options::recursive);
		std::filesystem::copy(examples / "shared", root_ / "shared", std::filesystem::copy_options::recursive);
		app_ = root_ / app / "lisp";
	}
	Copy(const Copy&) = delete;            ///< One owner of the folder.
	Copy& operator=(const Copy&) = delete; ///< One owner of the folder.
	/// Removes the folder.
	~Copy() {
		std::error_code ignored;
		std::filesystem::remove_all(root_, ignored);
	}

	/// The app's folder in the copy. @return It.
	[[nodiscard]] const std::filesystem::path& app() const noexcept { return app_; }
	/// A data folder inside the copy, for the screens loaded from files. @return It.
	[[nodiscard]] std::filesystem::path data() const { return root_ / "data"; }

private:
	std::filesystem::path root_; ///< The folder of the copy.
	std::filesystem::path app_;  ///< The app's folder in it.
};

/// Writes a value to a file, in the Lisp notation.
/// @param file The file.
/// @param value The value.
void writeLisp(const std::filesystem::path& file, const json& value) {
	std::ofstream(file, std::ios::binary) << affresco::notation::write(value, Notation::Lisp);
}

} // namespace

TEST_CASE("notation: a built document written in the Lisp notation loads as the same document") {
	const Copy copy("sign-in");
	const json built = affresco::test::builtExample("sign-in");
	std::ofstream(copy.app() / "plain.screen.json") << built.dump();
	writeLisp(copy.app() / "plain.screen.lisp", built); // not the app's entry: a screen on its own
	const auto loaded = [&copy](const char* file) {
		return Screen::fromFile(copy.app() / file, copy.data(), Screen::History::InMemory).documentJson();
	};
	CHECK(loaded("plain.screen.lisp") == loaded("plain.screen.json"));
}

TEST_CASE("notation: an app's parts written as data load as the document that holds them") {
	const Copy copy("sign-in");
	const json whole = affresco::test::builtExample("sign-in");
	json entry = whole;
	entry.erase("strings");
	entry["include"] = json::array({"strings.lisp"});
	writeLisp(copy.app() / "whole.screen.lisp", whole);
	writeLisp(copy.app() / "strings.lisp", {{"strings", whole["strings"]}});
	writeLisp(copy.app() / "parts.screen.lisp", entry);
	const auto loaded = [&copy](const char* file) {
		return json::parse(Screen::fromFile(copy.app() / file, copy.data(), Screen::History::InMemory).documentJson());
	};
	CHECK(loaded("parts.screen.lisp")["strings"] == loaded("whole.screen.lisp")["strings"]);
	CHECK(loaded("parts.screen.lisp")["root"] == loaded("whole.screen.lisp")["root"]);
}

TEST_CASE("notation: a mistake in a Lisp include names the file, the line and the column") {
	const Copy copy("sign-in");
	const std::filesystem::path broken = copy.app() / "broken.lisp";
	std::ofstream(broken) << "{:styles {:card {:color red}}\n :tokens {:a 1}";
	json screen = affresco::test::builtExample("sign-in");
	screen["include"] = json::array({"broken.lisp"});
	writeLisp(copy.app() / "with-include.screen.lisp", screen);
	try {
		static_cast<void>(
		    Screen::fromFile(copy.app() / "with-include.screen.lisp", copy.data(), Screen::History::InMemory));
		FAIL("it loaded");
	} catch(const affresco::ScreenError& error) {
		CHECK(std::string(error.what())
		          .ends_with(
		              "broken.lisp: line 2, column 16: expected '}' to close the object opened at line 1, column 1"));
	}
}
