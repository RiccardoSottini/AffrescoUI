#pragma once

/// @file
/// The host's form chooser: the Toolbox's Forms tool (F) opens it, and the person picks which form of the app the
/// window shows: Auto (the first whose `when` holds, by the window's size), one of the app's forms, or Full (its
/// `root`). The pin is the person's: it is kept beside the app's lenses, in their data, never in the document, and
/// no peer, agent or document can read or make it. Pictures drawn for peers and agents show the form the window's
/// size picks.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// The largest forms file read, in bytes; a larger one is refused.
inline constexpr std::size_t maxFormsFileBytes = 1024;
/// The most bytes of a form's name (the format's own limit).
inline constexpr std::size_t maxFormNameBytes = 64;
/// The most bytes of a form's note the chooser shows; a longer one is cut at a character's start.
inline constexpr std::size_t maxFormNoteBytes = 200;
/// What the chooser calls the forms chosen by size: the pin removed.
inline constexpr std::string_view automaticFormName = "auto";
/// The form `root` is.
inline constexpr std::string_view fullFormName = "full";

/// One of an app's forms, as the chooser offers it.
struct FormEntry {
	std::string name{}; ///< Its name in "forms".
	std::string note{}; ///< Its note, the line under it in the chooser; empty for none.
	/// The window sizes it is shown at, read from its "when" and those of the forms before it ("381–700 wide"); empty
	/// when its "when" says more than the window's width and height, or a form before it does.
	std::string size{};
};

/// The window sizes a form's "when" asks for, when it asks only that: comparisons of `window.width` or
/// `window.height` with a whole number, joined by `&&` (`{{window.width <= 380}}`).
struct SizeRange {
	std::optional<long> minWidth{};  ///< The least width, in window units; none for no least.
	std::optional<long> maxWidth{};  ///< The most width; none for no most.
	std::optional<long> minHeight{}; ///< The least height; none for no least.
	std::optional<long> maxHeight{}; ///< The most height; none for no most.
};

/// Reads the window sizes a form's "when" asks for: comparisons of the window's width or height with whole numbers,
/// joined by `&&`, with or without the parentheses the Lisp notation writes around them.
/// @param when Its "when" as written.
/// @return The sizes; nullopt if it asks anything else, or nothing.
[[nodiscard]] std::optional<SizeRange> sizeRangeOf(std::string_view when);

/// How the chooser names a range of sizes: "≤ 380 wide", "381–700 wide", "≥ 700 tall", each axis it bounds.
/// @param range The sizes.
/// @return The text; empty if it bounds neither axis, or no size fits it.
[[nodiscard]] std::string sizeText(const SizeRange& range);

/// What the corner mark says while a form is pinned (Window::setToolNote()).
/// @param pinned The form pinned, or automaticFormName.
/// @return "Pinned form: <name>" ("Full" for fullFormName); empty for automaticFormName.
[[nodiscard]] std::string pinnedFormNote(std::string_view pinned);

/// Whether a text names a form the person can pin: a form name (a letter or '_', then letters, digits, '_' and '-')
/// of at most maxFormNameBytes bytes, or fullFormName; never automaticFormName.
/// @param name The text.
/// @return true if it does.
[[nodiscard]] bool pinnableFormName(std::string_view name) noexcept;

/// An app's forms as the chooser offers them (Screen::forms()), each with its note cut to maxFormNoteBytes and the
/// sizes it is shown at: those its "when" asks for that no form before it takes (the first whose "when" holds is
/// shown). Entries whose name isn't pinnable (pinnableFormName()) or is fullFormName are left out.
/// @param forms The app's forms, in the order written.
/// @return Them; empty if it has none.
[[nodiscard]] std::vector<FormEntry> formsOf(const std::vector<affresco::format::FormInfo>& forms);

/// The chooser's options: Auto, each form named with its sizes ("mini · ≤ 380 wide"), Full, the pinned one selected
/// (Auto with none).
/// @param forms The app's forms (formsOf()).
/// @param pinned The form pinned now, or automaticFormName for none.
/// @param shown The form shown now, which Auto's note names; empty to name none.
/// @return The options; their area is left for the caller.
[[nodiscard]] affresco::ChooseOptions formsChoice(const std::vector<FormEntry>& forms, std::string_view pinned,
                                                  std::string_view shown);

/// The form an option of formsChoice() names.
/// @param forms The forms the options were made from.
/// @param option The option chosen.
/// @return automaticFormName, a form's name or fullFormName (also for an option out of range).
[[nodiscard]] std::string formOfOption(const std::vector<FormEntry>& forms, std::size_t option);

/// Where an app keeps the form the person pinned: beside its data, its grants and its lenses, in the folder bound to
/// its place (affresco::Screen::appDataDirectory()), for an app and a document opened alone alike, so two documents
/// with the same name never share a pin.
/// @param dataDirectory The data folder; empty to keep nothing.
/// @param id The app's id, or the one the host names a document opened alone by.
/// @param location The app's folder, or the document opened alone.
/// @return `<data folder of the place>/forms.json`; empty to keep nothing (no data folder, or none can be the
/// place's).
[[nodiscard]] std::filesystem::path formsFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                              const std::filesystem::path& location);

/// Keeps the form the person pinned: `{ "pinned": "<name>" }`, written atomically, readable by them alone; Auto
/// removes the file.
/// @param file The file.
/// @param pinned The form, or automaticFormName.
/// @return false if it couldn't be written or removed, or the name isn't pinnable; the old file is then left.
bool savePinnedForm(const std::filesystem::path& file, std::string_view pinned);

/// Reads the pinned form back. The file is untrusted: one that isn't a plain file, is larger than maxFormsFileBytes,
/// isn't JSON, or whose "pinned" isn't a pinnable name (pinnableFormName()) is refused.
/// @param file The file.
/// @return The form's name; automaticFormName if there is no file; nullopt if it is refused.
[[nodiscard]] std::optional<std::string> loadPinnedForm(const std::filesystem::path& file);

/// The form chooser of one app's window. It opens when the Toolbox's Forms tool is chosen (host::Toolbox), over the
/// whole window, and pins what the person chooses. While it is open, each option the person moves to with the keys
/// (Left and Right, Mod+Alt with an arrow) is shown live, for a look; closing it puts back the form pinned before.
/// The pin is written to the forms file as it changes, and restored when it opens if the app still has that form;
/// when the app changes the pin itself (its "form" step), the file follows. The corner mark names a pinned form
/// (pinnedFormNote()).
class Forms {
public:
	/// How it reaches the app: its forms, the one shown, and showing another.
	struct Link {
		std::function<std::vector<FormEntry>()> forms{}; ///< The app's forms now (formsOf()).
		std::function<std::string()> shown{};            ///< The form shown now; empty functions name none.
		/// Pins a form, or with automaticFormName unpins; false if the app refused it (no such form).
		std::function<bool(const std::string& name)> show{};
		/// The form the app has pinned, by show or by its own steps; empty when its forms choose by "when".
		/// Without it, the pin is the last one chosen here.
		std::function<std::string()> pinned{};
		/// Listens to another form being shown, so the file follows a pin the app changed itself.
		std::function<void(std::function<void()> changed)> watch{};
	};

	/// Restores the pinned form, if the app has it.
	/// @param window The app's window; must outlive this.
	/// @param link How it reaches the app.
	/// @param file The forms file (formsFile()); empty to keep nothing.
	Forms(affresco::Window& window, Link link, std::filesystem::path file);
	/// Closes the chooser, and takes the corner mark's note away.
	~Forms();

	Forms(const Forms&) = delete;            ///< The chooser's callback refers to it.
	Forms& operator=(const Forms&) = delete; ///< The chooser's callback refers to it.

	/// Whether the app has forms to choose from now, and a way to show them (Link::show).
	/// @return true if it has.
	[[nodiscard]] bool any() const;
	/// The form pinned now (the app's own steps can change it), or automaticFormName; while the chooser is open, the
	/// one pinned before it opened, whatever is shown for a look.
	/// @return It.
	[[nodiscard]] std::string pinned() const;
	/// Opens the chooser over the window.
	/// @return Whether it opened: false with no forms or no way to show them, or a choice, a pick or a question
	/// already on.
	bool open();

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the chooser's callback holds it weakly.
};

} // namespace host
