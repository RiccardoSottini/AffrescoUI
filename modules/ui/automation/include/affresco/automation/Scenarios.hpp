#pragma once

/// @file
/// Scenarios: scripted checks of a screen (click, type, wait, revision, expect), read from a scenarios file and
/// played on the screen, headless unless a step needs a picture.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Screen;
class Window;
} // namespace affresco

namespace affresco::automation {

/// One scenario: a screen, and the steps played on it from the moment it is loaded.
struct Scenario {
	std::string name;              ///< Unique in its file; the prefix of its pictures' names.
	std::filesystem::path screen;  ///< The screen file it plays on.
	float scale = 1.0f;            ///< Pixels per window unit in its pictures: 1 to 4 in quarters (1.25 looks like a
	                               ///< display at 125%, 2 like a Retina display).
	std::vector<json> steps;       ///< The steps, each checked when the file was read (SCREEN_FORMAT.md, "Scenarios").
	bool needsPictures = false;    ///< Whether a step draws (capture, expect image): it then plays on a hidden
	                               ///< window with OpenGL, else headless.
	bool morph = false;            ///< Whether its window morphs (`"morph": true`), and its pictures show the frame
	                               ///< in flight; otherwise Morph is off, as in every hidden window.
};

/// A scenarios file, read and checked: every step known, every key in its place. It is written in Lisp
/// (`<name>.scenario.lisp`) or in JSON (`<name>.scenarios.json`), with the same words: in Lisp it is data, never run,
/// and needs neither `format` nor `version`.
struct ScenarioFile {
	std::filesystem::path path;      ///< Where it was read from.
	std::vector<Scenario> scenarios; ///< In the file's order.

	/// Reads and checks a scenarios file.
	/// @param path The file.
	/// @return It.
	/// @throws DocumentError If it can't be read, isn't a value in its notation, or a scenario or step is malformed;
	/// the message names the place: "AffrescoUI scenarios: index.scenario.lisp: scenarios[1].steps[3]: unknown step
	/// 'clik'".
	[[nodiscard]] static ScenarioFile load(const std::filesystem::path& path);

	/// Checks a scenarios file given as text.
	/// @param text The text, in the notation the path's name says.
	/// @param path Where it is: screens are found relative to its folder, and errors name it.
	/// @return It.
	/// @throws DocumentError As load().
	[[nodiscard]] static ScenarioFile parse(std::string_view text, const std::filesystem::path& path);
};

/// The scenarios a screen ships with: `<name>.scenario.lisp` beside it, else `<name>.scenarios.json`.
/// @param screen The screen file, `<name>.screen.lisp` or `<name>.screen.json`.
/// @return The file, or std::nullopt if neither is there.
[[nodiscard]] std::optional<std::filesystem::path> scenariosBeside(const std::filesystem::path& screen);

/// The scenarios files of a folder (not of the folders in it), by name; of one written in both notations, the
/// Lisp one.
/// @param folder The folder.
/// @return The files; none if it can't be read.
[[nodiscard]] std::vector<std::filesystem::path> scenariosIn(const std::filesystem::path& folder);

/// What happens to an image expectation without a golden image, or with one.
enum class Goldens {
	Compare,       ///< Compare; a missing golden image fails.
	RecordMissing, ///< Compare; a missing golden image is recorded from this frame (how the rendering check starts).
	Update         ///< Record every golden image from this run's frames (only for an intended change in pictures).
};

/// How scenarios are played.
struct Options {
	std::filesystem::path goldens;       ///< The golden images' folder (`<scenario>-<name>.png`); empty: none.
	Goldens policy = Goldens::Compare;   ///< See Goldens.
	std::filesystem::path output;        ///< Where captures, and frames that differ with their diffs, are written;
	                                     ///< empty: a capture fails, and a frame that differs is only counted.
	std::optional<std::string> document; ///< Play on this document (JSON text) instead of each scenario's screen file,
	                                     ///< for example the running screen's, to check its revisions; files are still
	                                     ///< found relative to the screen file. A program's is its source, as a file's
	                                     ///< is (screenDocument()): what it builds is built from it, never read back.
	std::vector<std::string> only;       ///< Play only these scenarios; empty: all.
	bool pictures = true;                ///< Whether scenarios that draw may open a hidden OpenGL window; if not, they
	                                     ///< fail at their first picture.
	/// Called on each screen before it is built: registers the application's types and native functions.
	std::function<void(Screen&)> prepare;
	/// Called on each screen once it is built on its window: attaches what a host adds to an app's window (its lens
	/// chooser, say); what it returns is kept until the scenario ends, and let go before the screen and the window.
	std::function<std::shared_ptr<void>(Screen&, Window&)> attach;
};

/// What became of one picture a scenario expected.
struct Picture {
	/// Its outcome.
	enum class Outcome {
		Same,     ///< Pixel for pixel the golden image.
		Recorded, ///< No golden image was there (or Goldens::Update): this frame is now the golden image.
		Differs,  ///< Another size, or pixels that differ.
		Saved     ///< A capture: saved, nothing compared.
	};
	std::string name;               ///< `<scenario>-<name>`, the golden image's name without `.png`.
	Outcome outcome = Outcome::Same; ///< See Outcome.
	std::size_t changedPixels = 0;   ///< For Differs: how many pixels differ (0 when the sizes differ).
	std::string problem;             ///< For Differs: what differs, and where the frame and its diff were written.
};

/// A step that failed: an expectation that didn't hold, or a step that couldn't be played.
struct Failure {
	std::size_t step = 0; ///< Its position in the scenario, from 1.
	std::string problem;  ///< What went wrong, in a line: "state cards.length is 6, expected 7".
};

/// How one scenario went.
struct ScenarioResult {
	std::string name;               ///< The scenario's name.
	std::vector<Failure> failures;  ///< Expectations that failed, then the step that couldn't be played, if any (it
	                                ///< ends the scenario; a failed expectation doesn't).
	std::vector<Picture> pictures;  ///< Its pictures, in order.
	std::size_t stepsPlayed = 0;    ///< Steps played to their end.
	std::vector<double> stepMilliseconds{}; ///< How long each step played took, the one that failed included, in
	                                        ///< the computer's milliseconds (a `wait` moves only the scenario's clock).

	/// Whether it passed: no failure.
	/// @return true if every step played and every expectation held.
	[[nodiscard]] bool passed() const noexcept { return failures.empty(); }
};

/// How a scenarios file went.
struct Report {
	std::filesystem::path file;            ///< The scenarios file.
	std::vector<ScenarioResult> scenarios; ///< The scenarios played, in order.

	/// How many scenarios passed.
	/// @return The count.
	[[nodiscard]] std::size_t passed() const noexcept;
	/// How many scenarios failed.
	/// @return The count.
	[[nodiscard]] std::size_t failed() const noexcept;
	/// A compact report, cheap to read: one line for the file, then one per failure.
	///
	/// `index.scenarios.json: 6 passed, 1 failed` then `FAILED add-card, step 5: state cards.length is 6, expected 7`.
	/// @return The text, ending with a line break.
	[[nodiscard]] std::string text() const;
	/// The same as JSON: `{"file", "passed", "failed", "failures": [{"scenario", "step", "problem"}], "scenarios":
	/// [{"name", "passed", "stepMilliseconds"}]}`, where the times find the slow steps.
	/// @return The object.
	[[nodiscard]] json toJson() const;
};

/// Plays the scenarios of a file, each on a screen loaded fresh: no saved history or state, channels finding
/// no host, a hidden window that only gets the events the steps send, and a clock that moves only when a step waits.
/// So a scenario plays the same way on any machine and whatever ran before.
///
/// Main thread only. A scenario that draws opens an affresco::Application for its time, so none may exist already.
/// @param file The scenarios.
/// @param options How to play them.
/// @return How each went.
[[nodiscard]] Report run(const ScenarioFile& file, const Options& options);

/// The document of a screen file as the host opens it: an app's entry screen (an app.json beside it names it:
/// Screen::appOf()) with its app's themes, models and seed records merged in (Screen::fromApp(), keeping nothing on
/// disk); any other screen as written (a file in the Lisp notation as the JSON of its tree). Scenarios play it, and
/// `affrescoui render` draws it. An app's folder or its manifest is read as its app.
/// @param screen The screen file, or an app's folder or manifest.
/// @return Its document, as JSON text.
/// @throws std::runtime_error If it can't be read; ScreenError if its app's files can't be read or aren't valid.
[[nodiscard]] std::string screenDocument(const std::filesystem::path& screen);

/// Loads a screen connected to nobody: its channels, its includes' too, are pointed at one socket in a folder
/// that is never created. A channel's own path can be absolute, and would then reach a running host's socket (its
/// studio.sock, a reviewer's) and send it whatever the screen's `open` handler says. Scenarios play on such a screen,
/// and `affrescoui render` draws one.
/// @param document The screen's document, as JSON text.
/// @param directory Where its relative paths ("include", fonts) are found.
/// @param nowhere The folder that is never created.
/// @return The screen.
/// @throws std::exception If the document isn't a valid screen.
[[nodiscard]] Screen unconnectedScreen(const std::string& document, const std::filesystem::path& directory,
                                       const std::filesystem::path& nowhere);

/// Builds a loaded screen in a headless window (no display, no OpenGL) at its "window" size, and lays out its
/// first frame, as a host shows it: what only building rejects (a property a node's type doesn't have, a layout
/// property on the root) throws. Other apps' types build as plain panels, a call of a native nobody registered (its
/// host's) does nothing, and no channel is started. `affrescoui check` runs it after loading.
/// @param screen The screen, which is built and then dropped.
/// @throws std::exception What building rejected.
void buildHeadless(Screen screen);

} // namespace affresco::automation
