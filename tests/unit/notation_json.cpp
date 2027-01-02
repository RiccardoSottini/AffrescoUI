/// @file
/// A screen or an app written in JSON, which nobody writes any more, is refused with one sentence that names the
/// command that writes it in Lisp; a built document, and files of data, are read as they were; and an app written over
/// in Lisp goes on with the data and the history it had.

#include "HistoryFiles.hpp"

#include <affresco/affresco.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/format/Rules.hpp>
#include <affresco/notation/Notation.hpp>
#include <affresco/vcs/Repository.hpp>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

using affresco::json;
using affresco::Screen;

namespace {

/// Reads no document written in JSON while it lives, as a program does (the tests' main reads them).
class AsPrograms {
public:
	AsPrograms() { affresco::notation::readJsonDocuments(false); }
	AsPrograms(const AsPrograms&) = delete;            ///< One at a time.
	AsPrograms& operator=(const AsPrograms&) = delete; ///< One at a time.
	/// Reads them again, for the other tests.
	~AsPrograms() { affresco::notation::readJsonDocuments(true); }
};

/// A screen that keeps a draft, as JSON writes it.
constexpr std::string_view draftInJson = R"({ "format": "affrescoui-screen", "version": 2, "state": { "draft": "" },
	"persist": ["state.draft"], "root": { "type": "label", "id": "draft", "text": "{{state.draft}}" } })";

/// The same, in Lisp.
constexpr std::string_view draftInLisp = R"({:format affrescoui-screen :version 2 :state {:draft ""}
 :persist [state.draft] :root (label#draft :text "{{state.draft}}")})";

/// Writes a file, making its folder.
/// @param path The file.
/// @param text What it holds.
void write(const std::filesystem::path& path, std::string_view text) {
	std::filesystem::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << text;
}

/// The message something is refused with.
/// @param open Opens it.
/// @return It, or "" if it opened.
template <typename Open> std::string refusal(const Open& open) {
	try {
		open();
	} catch(const affresco::DocumentError& error) {
		return error.what();
	}
	return {};
}

/// Whether a refusal is the one sentence, about a file.
/// @param said The refusal.
/// @param file The file's name.
/// @return Whether it names the file, the command and the page about it.
bool namesTheConverter(const std::string& said, std::string_view file) {
	return said.contains(file) &&
	       said.contains("is written in JSON, which AffrescoUI no longer opens: write it in Lisp with "
	                     "`affrescoui_convert <app folder>` (deprecated/README.md)");
}

/// The draft a screen opens with.
/// @param screen The screen.
/// @return It.
std::string draftOf(const Screen& screen) { return json::parse(screen.stateJson())["draft"].get<std::string>(); }

} // namespace

TEST_CASE("notation json: a screen, an app or a part written in JSON is refused with the command that converts it") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path before = folder.path() / "before", mixed = folder.path() / "mixed";
	write(folder.path() / "draft.screen.json", draftInJson);
	write(before / "app.json", R"({ "format": "affrescoui-app", "version": 1, "id": "notes", "name": "Notes",
		"entry": "index.screen.json" })");
	write(before / "index.screen.json", draftInJson);
	write(mixed / "index.screen.lisp",
	      R"({:format affrescoui-screen :version 2 :include [part.json] :root (panel#a)})");
	write(mixed / "part.json", R"({ "state": { "a": 1 } })");
	const AsPrograms closed;
	const auto inMemory = Screen::History::InMemory;
	CHECK(namesTheConverter(refusal([&] { (void)Screen::fromFile(folder.path() / "draft.screen.json", {}, inMemory); }),
	                        "draft.screen.json"));
	CHECK(namesTheConverter(refusal([&] { (void)Screen::fromApp(before, {}, inMemory); }), "app.json"));
	CHECK(namesTheConverter(refusal([&] { (void)Screen::fromFile(mixed / "index.screen.lisp", {}, inMemory); }),
	                        "part.json"));
	CHECK(namesTheConverter(refusal([&] { (void)affresco::notation::jsonText(draftInJson, "a.screen.json"); }),
	                        "a.screen.json"));
}

TEST_CASE("notation json: a built document, another format's file and a file of data are read as they were") {
	const AsPrograms closed;
	CHECK(draftOf(Screen::fromString(draftInJson, ".")).empty()); // what the wire and a host carry
	const std::string card = R"({"type": "AdaptiveCard", "version": "1.5", "body": []})";
	CHECK(affresco::notation::jsonText(card, "card.screen.json") == card);
	const json records = json::array({{{"id", "a"}}});
	CHECK(affresco::notation::readData(records.dump(), "seed.json") == records);
	CHECK(affresco::notation::readData("[{:id a}]", "seed.lisp") == records);
}

TEST_CASE("notation json: a screen or an app written over in Lisp goes on with the data it had in JSON") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path data = folder.path() / "data", app = folder.path() / "notes";
	write(folder.path() / "draft.screen.json", draftInJson);
	write(app / "json" / "app.json", R"({ "format": "affrescoui-app", "version": 1, "id": "notes", "name": "Notes",
		"entry": "index.screen.json" })");
	write(app / "json" / "index.screen.json", draftInJson);
	{
		const Screen screen = Screen::fromFile(folder.path() / "draft.screen.json", data); // binds their data to them
		const Screen opened = Screen::fromApp(app / "json", data);
	}
	write(data / "draft.state.json", R"({"/draft": "a screen's"})");
	write(data / "apps" / "notes" / "state.json", R"({"/draft": "an app's"})");

	write(folder.path() / "draft.screen.lisp", draftInLisp);
	write(app / "lisp" / "app.lisp",
	      "{:format affrescoui-app :version 1 :id notes :name Notes :entry index.screen.lisp}");
	write(app / "lisp" / "index.screen.lisp", draftInLisp);
	const AsPrograms closed;
	for(int opened = 0; opened < 2; ++opened) { // the second time as its own
		CAPTURE(opened);
		CHECK(draftOf(Screen::fromFile(folder.path() / "draft.screen.lisp", data)) == "a screen's");
		CHECK(draftOf(Screen::fromApp(app / "lisp", data)) == "an app's");
	}
	// Another app of its id, elsewhere, has none of it
	write(folder.path() / "other" / "lisp" / "app.lisp",
	      "{:format affrescoui-app :version 1 :id notes :name Notes :entry index.screen.lisp}");
	write(folder.path() / "other" / "lisp" / "index.screen.lisp", draftInLisp);
	CHECK(draftOf(Screen::fromApp(folder.path() / "other" / "lisp", data)).empty());
}

TEST_CASE("notation json: a screen in JSON opens again after its version in Lisp took its data") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path data = folder.path() / "data", mine = folder.path() / "mine";
	write(folder.path() / "first" / "draft.screen.json", draftInJson);
	write(mine / "draft.screen.json", draftInJson);
	const auto open = [&](const std::filesystem::path& file) { return Screen::fromFile(file, data); };
	static_cast<void>(open(folder.path() / "first" / "draft.screen.json")); // the plain name is another folder's
	static_cast<void>(open(mine / "draft.screen.json"));
	write(mine / "draft.screen.lisp", draftInLisp);
	for(int again = 0; again < 2; ++again) {
		CAPTURE(again);
		CHECK_NOTHROW(static_cast<void>(open(mine / "draft.screen.lisp")));
		CHECK_NOTHROW(static_cast<void>(open(mine / "draft.screen.json")));
	}
}

TEST_CASE("notation json: the document a history on disk began with is read without changing it") {
	const affresco::test::TemporaryFolder folder;
	const std::filesystem::path place = folder.path() / "history";
	const json document = json::parse(draftInJson);
	CHECK_FALSE(affresco::vcs::Repository::beginningOf(place));
	{
		const affresco::format::Rules rules;
		affresco::vcs::Repository repository(rules, document);
		static_cast<void>(repository.openHistory(place));
		const std::optional<std::string> refused =
		    repository.commit({{"author", "user"}, {"set", {{"#draft/text", "Changed"}}}});
		REQUIRE_MESSAGE(!refused, refused.value_or(""));
	}
	const std::optional<json> began = affresco::vcs::Repository::beginningOf(place);
	REQUIRE(began);
	CHECK(began.value_or(json()) == document);
}
