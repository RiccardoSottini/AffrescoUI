/// @file
/// host::Forms: the form chooser, its options, and the forms file that keeps the person's pin.

#include "Forms.hpp"

#include "PersonFiles.hpp"

#include <algorithm>
#include <array>
#include <charconv>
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

/// A text without the spaces around it.
/// @param text The text.
/// @return It, trimmed.
constexpr std::string_view trimmed(std::string_view text) noexcept {
	while(!text.empty() && text.front() == ' ') text.remove_prefix(1);
	while(!text.empty() && text.back() == ' ') text.remove_suffix(1);
	return text;
}

/// A text, trimmed, without the parentheses that enclose all of it, as the Lisp notation writes a comparison
/// (`(window.width <= 640)`).
/// @param text The text.
/// @return It, trimmed and unwrapped; `(a) && (b)` keeps its own.
constexpr std::string_view unwrapped(std::string_view text) noexcept {
	text = trimmed(text);
	while(text.size() >= 2U && text.front() == '(' && text.back() == ')') {
		int depth = 0;
		for(std::size_t at = 0; at + 1U < text.size(); ++at) {
			depth += text[at] == '(' ? 1 : (text[at] == ')' ? -1 : 0);
			if(depth == 0) return text; // the first one closes before the end: `(a) && (b)`
		}
		text = trimmed(text.substr(1, text.size() - 2U));
	}
	return text;
}

/// A whole number of at most 6 digits, alone in a text.
/// @param text The text.
/// @return It, or nullopt.
std::optional<long> wholeNumber(std::string_view text) noexcept {
	long value = 0;
	if(text.empty() || text.size() > 6U) return std::nullopt;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
	if(error != std::errc() || end != text.data() + text.size() || value < 0) return std::nullopt;
	return value;
}

/// Narrows a range by one comparison of the window's width or height with a whole number, either way round
/// (`window.width <= 380`, `640 < window.width`).
/// @param term The comparison.
/// @param range The range so far.
/// @return false if the term is anything else.
bool narrow(std::string_view term, SizeRange& range) {
	static constexpr std::array<std::string_view, 4> operators{"<=", ">=", "<", ">"};
	for(const std::string_view op : operators) {
		const std::size_t at = term.find(op);
		if(at == std::string_view::npos) continue;
		std::string_view left = trimmed(term.substr(0, at)), right = trimmed(term.substr(at + op.size()));
		bool less = op.front() == '<';
		if(wholeNumber(left)) { // the number first: the comparison turned round
			std::swap(left, right);
			less = !less;
		}
		const std::optional<long> number = wholeNumber(right);
		const bool width = left == "window.width";
		if(!number || (!width && left != "window.height")) return false;
		const bool strict = op.size() == 1U;
		std::optional<long>& bound = less ? (width ? range.maxWidth : range.maxHeight)
		                                  : (width ? range.minWidth : range.minHeight);
		const long value = less ? *number - (strict ? 1 : 0) : *number + (strict ? 1 : 0);
		bound = bound ? (less ? std::min(*bound, value) : std::max(*bound, value)) : value;
		return true;
	}
	return false;
}

/// Takes from a form's range the sizes an earlier one is shown at, when that one bounds a single side of one axis:
/// a window narrower than its most width shows it instead.
/// @param earlier The earlier form's range.
/// @param range The form's range, narrowed.
void takeEarlier(const SizeRange& earlier, SizeRange& range) {
	const int bounds = (earlier.minWidth ? 1 : 0) + (earlier.maxWidth ? 1 : 0) + (earlier.minHeight ? 1 : 0) +
	                   (earlier.maxHeight ? 1 : 0);
	if(bounds != 1) return;
	const auto raise = [](std::optional<long>& least, long value) { least = least ? std::max(*least, value) : value; };
	const auto lower = [](std::optional<long>& most, long value) { most = most ? std::min(*most, value) : value; };
	if(earlier.maxWidth) raise(range.minWidth, *earlier.maxWidth + 1);
	if(earlier.minWidth) lower(range.maxWidth, *earlier.minWidth - 1);
	if(earlier.maxHeight) raise(range.minHeight, *earlier.maxHeight + 1);
	if(earlier.minHeight) lower(range.maxHeight, *earlier.minHeight - 1);
}

/// How the chooser names one axis of a range.
/// @param least The least size, if any.
/// @param most The most size, if any.
/// @param axis "wide" or "tall".
/// @return "≤ 380 wide", "381–700 wide" or "≥ 701 wide"; empty if neither, or no size fits.
std::string axisText(std::optional<long> least, std::optional<long> most, std::string_view axis) {
	const std::string unit = " " + std::string(axis);
	if(least && most)
		return *least > *most ? std::string() : std::to_string(*least) + "\u2013" + std::to_string(*most) + unit;
	if(most) return "\u2264 " + std::to_string(*most) + unit;
	if(least) return "\u2265 " + std::to_string(*least) + unit;
	return {};
}

} // namespace

std::optional<SizeRange> sizeRangeOf(std::string_view when) {
	when = trimmed(when);
	if(!when.starts_with("{{") || !when.ends_with("}}")) return std::nullopt;
	std::string_view rest = unwrapped(when.substr(2, when.size() - 4U));
	if(trimmed(rest).empty() || rest.find("||") != std::string_view::npos) return std::nullopt;
	SizeRange range;
	for(std::size_t terms = 0; terms < 8U; ++terms) {
		const std::size_t and_ = rest.find("&&");
		if(!narrow(unwrapped(rest.substr(0, and_)), range)) return std::nullopt;
		if(and_ == std::string_view::npos) return range;
		rest.remove_prefix(and_ + 2U);
	}
	return std::nullopt; // more terms than a size asks
}

std::string sizeText(const SizeRange& range) {
	const std::string wide = axisText(range.minWidth, range.maxWidth, "wide");
	const std::string tall = axisText(range.minHeight, range.maxHeight, "tall");
	const bool emptyWidth = range.minWidth && range.maxWidth && *range.minWidth > *range.maxWidth;
	const bool emptyHeight = range.minHeight && range.maxHeight && *range.minHeight > *range.maxHeight;
	if(emptyWidth || emptyHeight) return {};
	return wide.empty() || tall.empty() ? wide + tall : wide + ", " + tall;
}

std::string pinnedFormNote(std::string_view pinned) {
	if(pinned == automaticFormName) return {};
	return "Pinned form: " + (pinned == fullFormName ? std::string("Full") : std::string(pinned));
}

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
	std::vector<SizeRange> earlier; // the ranges of the forms before, while each is only sizes
	bool known = true;
	for(const affresco::format::FormInfo& form : forms) {
		std::string size;
		if(!form.when.empty()) { // a form shown only when chosen takes no size from those after it
			std::optional<SizeRange> range = sizeRangeOf(form.when);
			known = known && range.has_value();
			if(known) {
				SizeRange shown = *range;
				for(const SizeRange& before : earlier) takeEarlier(before, shown);
				size = sizeText(shown);
				earlier.push_back(*range);
			}
		}
		if(form.name != fullFormName && pinnableFormName(form.name))
			entries.push_back({form.name, cutText(form.note, maxFormNoteBytes), std::move(size)});
	}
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
		options.options.push_back(
		    {form.name, form.size.empty() ? form.name : form.name + " \u00b7 " + form.size, "app-window", form.note});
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
	bool previewed = false;                ///< Whether the chooser open showed a form for a look.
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

	/// Names the pinned form in the corner mark, or takes its note away.
	void mark() const { window.setToolNote(pinnedFormNote(pinned)); }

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
		mark();
		if(keep) save();
	}

	/// Follows a pin the app changed itself (its "form" step): the file keeps it. Not while the chooser is open: a
	/// form shown for a look is not a pin.
	void follow() {
		if(choice != 0) return;
		std::string now = current();
		if(now == pinned) return;
		pinned = std::move(now);
		mark();
		save();
	}

	/// Shows a form for a look, the pin left as it is.
	/// @param name The form, or automaticFormName.
	void preview(const std::string& name) {
		if(link.show && link.show(name)) previewed = true;
	}

	/// Ends the chooser: pins what was chosen, else puts back the form pinned before a look.
	/// @param result What the person did.
	/// @param offered The forms offered.
	void finish(const affresco::ChooseResult& result, const std::vector<FormEntry>& offered) {
		choice = 0;
		const bool looked = std::exchange(previewed, false);
		if(!result.closed) pin(formOfOption(offered, result.option), true);
		else if(looked && link.show) link.show(pinned);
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
		options.marked = [weak = self, offered](std::size_t option) {
			if(const std::shared_ptr<State> state = weak.lock()) state->preview(formOfOption(offered, option));
		};
		choice = window.choose(std::move(options),
		                       [weak = self, offered = std::move(offered)](const affresco::ChooseResult& result) {
			                       if(const std::shared_ptr<State> state = weak.lock()) state->finish(result, offered);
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
	state_->window.setToolNote({});
}

bool Forms::any() const { return state_->link.show && !state_->forms().empty(); }

std::string Forms::pinned() const { return state_->choice != 0 ? state_->pinned : state_->current(); }

bool Forms::open() { return state_->open(); }

} // namespace host
