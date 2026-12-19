/// @file
/// host::Forms: the form chooser, its options, and the forms file that keeps the person's pin.

#include "Forms.hpp"

#include "PersonFiles.hpp"

#include <algorithm>
#include <cstdint>
#include <system_error>
#include <utility>

namespace host {

namespace {

using affresco::json;

/// Whether a character may start an identifier.
/// @param character The character.
/// @return true for an ASCII letter or '_'.
constexpr bool startsName(char character) noexcept {
	return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
}

/// A text cut to at most a number of bytes, at the start of a UTF-8 character.
/// @param text The text.
/// @param bytes The most bytes.
/// @return It, whole if it fits.
std::string cutText(std::string text, std::size_t bytes) {
	if(text.size() <= bytes) return text;
	std::size_t end = bytes;
	while(end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) --end; // never inside a character
	text.resize(end);
	return text;
}

} // namespace

bool pinnableFormName(std::string_view name) noexcept {
	if(name == fullFormName) return true;
	if(name.empty() || name.size() > maxFormNameBytes || name == automaticFormName || !startsName(name.front()))
		return false;
	return std::ranges::all_of(name, [](char character) {
		return startsName(character) || (character >= '0' && character <= '9') || character == '-';
	});
}

std::vector<FormEntry> formsOf(const std::vector<affresco::format::FormInfo>& forms) {
	std::vector<FormEntry> entries;
	for(const affresco::format::FormInfo& form : forms)
		if(form.name != fullFormName && pinnableFormName(form.name))
			entries.push_back({form.name, cutText(form.note, maxFormNoteBytes)});
	return entries;
}

affresco::ChooseOptions formsChoice(const std::vector<FormEntry>& forms, std::string_view pinned,
                                    std::string_view shown) {
	affresco::ChooseOptions options;
	std::string automatic = "The window's size chooses";
	if(!shown.empty()) automatic += ": " + std::string(shown) + " now";
	options.options.push_back({std::string(automaticFormName), "Auto", "scaling", std::move(automatic)});
	for(const FormEntry& form : forms) {
		if(form.name == pinned) options.selected = options.options.size();
		options.options.push_back({form.name, form.name, "app-window", form.note});
	}
	if(pinned == fullFormName) options.selected = options.options.size();
	options.options.push_back({std::string(fullFormName), "Full", "maximize", "The app as its root draws it"});
	options.caption = "Show the app in another form, for you alone: the app stays as written.";
	return options;
}

std::string formOfOption(const std::vector<FormEntry>& forms, std::size_t option) {
	if(option == 0) return std::string(automaticFormName);
	if(option <= forms.size()) return forms[option - 1U].name;
	return std::string(fullFormName);
}

std::filesystem::path formsFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                const std::filesystem::path& location) {
	if(dataDirectory.empty()) return {};
	try {
		return affresco::Screen::appDataDirectory(dataDirectory, id, location) / "forms.json";
	} catch(const affresco::ScreenError&) {
		return {}; // no folder can be this place's: nothing is kept, rather than another place's pin
	}
}

bool savePinnedForm(const std::filesystem::path& file, std::string_view pinned) {
	if(pinned == automaticFormName) {
		std::error_code error;
		std::filesystem::remove(file, error);
		return !error;
	}
	if(!pinnableFormName(pinned)) return false;
	return writePersonFile(file, json{{"pinned", pinned}}.dump(1, '\t') + "\n");
}

std::optional<std::string> loadPinnedForm(const std::filesystem::path& file) {
	namespace fs = std::filesystem;
	std::error_code error;
	if(fs::symlink_status(file, error).type() == fs::file_type::not_found) return std::string(automaticFormName);
	const std::optional<std::string> text = readPersonFile(file, maxFormsFileBytes);
	if(!text) return std::nullopt;
	const json parsed = json::parse(*text, nullptr, false);
	if(!parsed.is_object()) return std::nullopt;
	const auto pinned = parsed.find("pinned");
	if(pinned == parsed.end() || !pinned->is_string() || !pinnableFormName(pinned->get_ref<const std::string&>()))
		return std::nullopt;
	return pinned->get<std::string>();
}

/// What a Forms holds; the chooser's callback holds it weakly.
struct Forms::State {
	affresco::Window& window;              ///< The app's window.
	Link link{};                           ///< How it reaches the app.
	std::filesystem::path file{};          ///< The forms file; empty for none.
	std::string pinned{automaticFormName}; ///< The form pinned, or automaticFormName.
	std::uint64_t choice = 0;              ///< The chooser open, or 0.
	std::weak_ptr<State> self{};           ///< Itself, for the chooser's callback.

	/// The app's forms now.
	/// @return They; none without a link.
	[[nodiscard]] std::vector<FormEntry> forms() const { return link.forms ? link.forms() : std::vector<FormEntry>{}; }

	/// The form pinned now: the app's, which its own steps change too, else the last one chosen here.
	/// @return It, or automaticFormName.
	[[nodiscard]] std::string current() const {
		if(!link.pinned) return pinned;
		std::string name = link.pinned();
		return name.empty() ? std::string(automaticFormName) : name;
	}

	/// Writes the pin to the file.
	void save() const {
		if(!file.empty() && !savePinnedForm(file, pinned))
			affresco::log(affresco::LogLevel::Warning,
			              "AffrescoUI host: could not keep the form chosen in " + file.string());
	}

	/// Pins a form, or unpins, if the app takes it, and keeps it in the file. Pinning it again is not skipped: the
	/// app may have changed its pin since.
	/// @param name The form, or automaticFormName.
	/// @param keep Whether to write it to the file (not when restoring it).
	void pin(const std::string& name, bool keep) {
		if(!link.show || !link.show(name)) return;
		pinned = name;
		if(keep) save();
	}

	/// Follows a pin the app changed itself (its "form" step): the file keeps it.
	void follow() {
		std::string now = current();
		if(now == pinned) return;
		pinned = std::move(now);
		save();
	}

	/// Opens the chooser.
	/// @return Whether it opened.
	bool open() {
		std::vector<FormEntry> offered = forms();
		if(offered.empty() || !link.show || choice != 0) return false;
		follow();
		affresco::ChooseOptions options = formsChoice(offered, pinned, link.shown ? link.shown() : std::string());
		options.area =
		    affresco::Rect{0.0f, 0.0f, static_cast<float>(window.width()), static_cast<float>(window.height())};
		choice = window.choose(std::move(options),
		                       [weak = self, offered = std::move(offered)](affresco::ChooseResult result) {
			                       const std::shared_ptr<State> state = weak.lock();
			                       if(!state) return;
			                       state->choice = 0;
			                       if(!result.closed) state->pin(formOfOption(offered, result.option), true);
		                       });
		return choice != 0;
	}
};

Forms::Forms(affresco::Window& window, Link link, std::filesystem::path file)
    : state_(std::make_shared<State>(State{.window = window, .link = std::move(link), .file = std::move(file)})) {
	state_->self = state_;
	if(state_->link.watch)
		state_->link.watch([weak = std::weak_ptr<State>(state_)] {
			if(const std::shared_ptr<State> state = weak.lock()) state->follow();
		});
	if(state_->file.empty()) return;
	const std::optional<std::string> saved = loadPinnedForm(state_->file);
	if(!saved || *saved == automaticFormName) return;
	const std::vector<FormEntry> forms = state_->forms();
	if(*saved == fullFormName || std::ranges::any_of(forms, [&](const FormEntry& form) { return form.name == *saved; }))
		state_->pin(*saved, false); // a form the app has lost is kept in the file, for when it comes back
}

Forms::~Forms() {
	if(state_->choice != 0) state_->window.cancelChoose(state_->choice);
}

bool Forms::any() const { return state_->link.show && !state_->forms().empty(); }

std::string Forms::pinned() const { return state_->current(); }

bool Forms::open() { return state_->open(); }

} // namespace host
