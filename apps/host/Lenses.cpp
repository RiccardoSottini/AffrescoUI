/// @file
/// The host's lens chooser (Lenses.hpp): which lenses fit a collection, the chooser's options and chips, the lenses
/// file, and the keys and the mark that open it.

#include "Lenses.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string_view>
#include <system_error>
#include <utility>

namespace host {

namespace {

using affresco::json;
using affresco::format::Collection;
using affresco::format::LensChoice;
using affresco::format::Shape;
using affresco::format::ShapeField;
using affresco::format::ShapeFieldType;

/// A lens the chooser knows.
struct LensKind {
	std::string_view name{};  ///< Its component's name.
	std::string_view label{}; ///< What the chooser calls it.
	std::string_view icon{};  ///< Its glyph's name.
};

/// The lenses, in the order offered, after the app as written.
constexpr std::array<LensKind, 4> lensKinds{{{"lens.table", "Table", "table"},
                                             {"lens.board", "Board", "kanban"},
                                             {"lens.calendar", "Calendar", "calendar"},
                                             {"lens.gallery", "Gallery", "layout-grid"}}};

/// The longest address, lens name, role or field a lenses file may hold, in bytes.
constexpr std::size_t maxLensText = 1024;

/// The fewest values of an enum field that makes a board's columns when no role or group says which.
constexpr std::size_t fewestColumns = 2;

/// The most values of an enum field that makes a board's columns when no role or group says which.
constexpr std::size_t mostColumns = 12;

/// Whether the shape gives a role a field or an expression.
/// @param shape The shape.
/// @param role The role.
/// @return true if it does.
bool has(const Shape& shape, std::string_view role) { return shape.roles.contains(role); }

/// The first of some roles the shape gives.
/// @param shape The shape.
/// @param roles The roles, in order.
/// @return It, or empty.
std::string firstOf(const Shape& shape, std::initializer_list<std::string_view> roles) {
	for(const std::string_view role : roles)
		if(has(shape, role)) return std::string(role);
	return {};
}

/// Whether a field can make a board's columns when no role or group says which: an enum of a few values.
/// @param field The field.
/// @return true if it can.
bool makesColumns(const ShapeField& field) {
	return field.type == ShapeFieldType::Enum && field.values.size() >= fewestColumns &&
	       field.values.size() <= mostColumns;
}

/// The roles a lens uses on a shape, or nullopt if the lens doesn't fit it. A board fits a group, a status, priority
/// or tags role, or else an enum field that makes columns (its status chip then offers those fields).
/// @param lens The lens's name.
/// @param shape The shape.
/// @return Its roles (its chips), in order.
std::optional<std::vector<std::string>> rolesOf(std::string_view lens, const Shape& shape) {
	using affresco::format::ShapeKind;
	if(lens == "lens.table") {
		if(shape.kind != ShapeKind::Records) return std::nullopt;
		return std::vector<std::string>{};
	}
	std::string role;
	if(lens == "lens.board") {
		role = firstOf(shape, {"status", "priority", "tags"});
		if(role.empty() && !shape.group) {
			if(std::ranges::none_of(shape.fields, makesColumns)) return std::nullopt;
			role = "status"; // the enum fields that make columns, the first by default
		}
	} else {
		role = lens == "lens.calendar" ? firstOf(shape, {"date", "start"}) : firstOf(shape, {"image"});
		if(role.empty()) return std::nullopt;
	}
	std::vector<std::string> roles;
	if(!role.empty()) roles.push_back(std::move(role));
	roles.emplace_back("title");
	return roles;
}

/// Whether a field's type can play a role.
/// @param role The role.
/// @param type The field's type.
/// @return true if it can.
bool canPlay(std::string_view role, ShapeFieldType type) {
	using T = ShapeFieldType;
	const auto any = [type](std::initializer_list<T> types) { return std::ranges::find(types, type) != types.end(); };
	if(role == "date" || role == "start" || role == "end") return any({T::Date, T::DateTime});
	if(role == "image") return type == T::Image;
	if(role == "person") return any({T::Text, T::Enum, T::Reference});
	if(role == "status") return any({T::Enum, T::Text});
	if(role == "priority") return any({T::Enum, T::Integer, T::Text});
	if(role == "tags") return any({T::List, T::Enum});
	if(role == "amount" || role == "progress") return any({T::Number, T::Integer});
	return type == T::Text; // title, description, place
}

/// A role's name as a chip shows it: its first letter capitalised.
/// @param role The role.
/// @return The label.
std::string roleLabel(std::string role) {
	if(!role.empty()) role.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(role.front())));
	return role;
}

/// The field a chosen lens maps a role to.
/// @param current The lens chosen now, or nullptr.
/// @param role The role.
/// @return Its field, or empty if it maps none.
std::string mappedTo(const LensChoice* current, const std::string& role) {
	if(!current || !current->mapping.is_object() || !current->mapping.contains(role)) return {};
	const json& field = current->mapping[role];
	return field.is_string() ? field.get<std::string>() : std::string();
}

/// Adds the chip for a role to an offer, unless no field can play it. A status with no field of its own (a board's
/// columns where the shape names none) offers only the enum fields that make columns.
/// @param offer The offer.
/// @param shape The shape.
/// @param role The role.
/// @param current The lens chosen now, if any.
void addChip(LensOffer& offer, const Shape& shape, const std::string& role, const LensChoice* current) {
	const auto written = shape.roles.find(role);
	std::string own = written == shape.roles.end() ? std::string() : written->second;
	affresco::ChooseChip chip{role, roleLabel(role), {}, 0};
	const bool columnsOnly = role == "status" && own.empty();
	std::vector<std::string> fields;
	if(!own.empty()) { // the shape's own first; an expression is the app's own way to fill it
		const bool expression = own.contains("{{");
		chip.choices.push_back(expression ? "as the app says" : own);
		fields.push_back(expression ? std::string() : own);
		if(expression) own.clear();
	}
	for(const ShapeField& field : shape.fields)
		if(field.name != own && canPlay(role, field.type) && (!columnsOnly || makesColumns(field))) {
			chip.choices.push_back(field.name);
			fields.push_back(field.name);
		}
	if(fields.empty()) return;
	const std::string mapped = mappedTo(current, role);
	const auto at = mapped.empty() ? fields.end() : std::ranges::find(fields, mapped);
	if(at != fields.end()) chip.selected = static_cast<std::size_t>(std::distance(fields.begin(), at));
	offer.options.chips.push_back(std::move(chip));
	offer.roles.push_back(role);
	offer.fields.push_back(std::move(fields));
	offer.own.push_back(own);
}

/// Reads a lenses file, if it is a regular file (not a link) of at most maxLensFileBytes.
/// @param file The file.
/// @return Its text, or std::nullopt if it is refused or can't be read.
std::optional<std::string> readCapped(const std::filesystem::path& file) {
	namespace fs = std::filesystem;
	std::error_code error;
	const fs::file_status status = fs::symlink_status(file, error);
	if(error || status.type() != fs::file_type::regular || fs::file_size(file, error) > maxLensFileBytes || error)
		return std::nullopt;
	std::ifstream in(file, std::ios::binary);
	std::string text(maxLensFileBytes + 1U, '\0');
	in.read(text.data(), static_cast<std::streamsize>(text.size()));
	text.resize(static_cast<std::size_t>(in.gcount()));
	if(text.size() > maxLensFileBytes) return std::nullopt;
	return text;
}

/// Whether a lenses file's entry is well formed: a short address, a lens's name and a mapping of roles to fields.
/// @param entry The entry.
/// @return true if it is.
bool wellFormed(const json& entry) {
	const auto text = [](const json& value) {
		return value.is_string() && !value.get_ref<const std::string&>().empty() &&
		       value.get_ref<const std::string&>().size() <= maxLensText;
	};
	if(!entry.is_object() || !text(entry.value("address", json())) || !text(entry.value("lens", json()))) return false;
	if(!entry["lens"].get_ref<const std::string&>().starts_with("lens.")) return false;
	const json mapping = entry.value("mapping", json::object());
	if(!mapping.is_object() || mapping.size() > affresco::format::shapeRoles.size()) return false;
	return std::ranges::all_of(
	    mapping.items(), [&](const auto& item) { return item.key().size() <= maxLensText && text(item.value()); });
}

/// Gives a folder made for the person's data their permissions alone.
/// @param folder The folder, which may exist.
/// @return false if it couldn't be made.
bool makePrivateFolder(const std::filesystem::path& folder) {
	namespace fs = std::filesystem;
	std::error_code error;
	if(folder.empty() || fs::is_directory(folder, error)) return true; // empty: the working folder
	if(folder == folder.parent_path()) return false;                   // a root that isn't there
	if(!makePrivateFolder(folder.parent_path())) return false;
	if(!fs::create_directory(folder, error) && !fs::is_directory(folder, error)) return false;
	fs::permissions(folder, fs::perms::owner_all, fs::perm_options::replace, error);
	return true;
}

/// A name no other write of the lenses file uses, this process's or another's, for the file written before it is
/// renamed over the lenses.
/// @param file The lenses file.
/// @return `<file>.new-<random>-<count>`.
std::filesystem::path writingName(const std::filesystem::path& file) {
	static std::atomic<std::uint64_t> count{0};
	static const std::uint64_t process = [] {
		std::random_device device;
		return (std::uint64_t{device()} << 32U) ^ device();
	}();
	std::filesystem::path name = file;
	name += std::format(".new-{:016x}-{}", process, count.fetch_add(1));
	return name;
}

/// Writes lens choices over a file, atomically, readable by the person alone.
/// @param file The file.
/// @param lenses The choices.
/// @return false if it couldn't be written; the old file is then left as it was.
bool writeLenses(const std::filesystem::path& file, const std::vector<LensChoice>& lenses) {
	namespace fs = std::filesystem;
	json entries = json::array();
	for(const LensChoice& lens : lenses)
		entries.push_back({{"address", lens.address}, {"lens", lens.lens}, {"mapping", lens.mapping}});
	if(!makePrivateFolder(file.parent_path())) return false;
	const fs::path written = writingName(file);
	std::error_code error;
	{
		std::ofstream out(written, std::ios::binary | std::ios::trunc);
		if(!out) return false;
		fs::permissions(written, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, error);
		out << json{{"lenses", std::move(entries)}}.dump(1, '\t') << '\n';
		if(!out.flush()) {
			out.close();
			fs::remove(written, error);
			return false;
		}
	}
	fs::rename(written, file, error);
	if(error) fs::remove(written, error);
	return !error;
}

/// Whether two choices are the same: lens and mapping (their address is compared by the caller).
/// @param one A choice.
/// @param other Another.
/// @return true if they are.
bool sameChoice(const LensChoice& one, const LensChoice& other) {
	return one.lens == other.lens && one.mapping == other.mapping;
}

} // namespace

LensOffer offerFor(const affresco::format::Collection& collection,
                   const std::vector<affresco::format::LensChoice>& chosen) {
	const Shape& shape = collection.shape;
	const auto current = std::ranges::find(chosen, collection.address, &LensChoice::address);
	const LensChoice* choice = current == chosen.end() ? nullptr : &*current;
	LensOffer offer;
	offer.address = collection.address;
	offer.options.options.push_back({"", "Original", "list"});
	offer.lenses.emplace_back();
	offer.uses.emplace_back();
	std::vector<std::string> chips;
	for(const LensKind& kind : lensKinds) {
		std::optional<std::vector<std::string>> roles = rolesOf(kind.name, shape);
		if(!roles) continue;
		if(choice && choice->lens == kind.name) offer.options.selected = offer.lenses.size();
		offer.options.options.push_back({std::string(kind.name), std::string(kind.label), std::string(kind.icon)});
		offer.lenses.emplace_back(kind.name);
		for(const std::string& role : *roles)
			if(std::ranges::find(chips, role) == chips.end()) chips.push_back(role);
		offer.uses.push_back(std::move(*roles));
	}
	for(const std::string& role : chips) addChip(offer, shape, role, choice);
	offer.options.caption = "Show it another way, for you alone: the app stays as written.";
	return offer;
}

LensChoice choiceOf(const LensOffer& offer, const affresco::ChooseResult& result) {
	LensChoice choice{offer.address, {}, json::object()};
	if(result.option >= offer.lenses.size()) return choice;
	choice.lens = offer.lenses[result.option];
	for(std::size_t chip = 0; chip < offer.roles.size() && chip < result.chips.size(); ++chip) {
		const std::vector<std::string>& uses = offer.uses[result.option];
		if(std::ranges::find(uses, offer.roles[chip]) == uses.end() || result.chips[chip] >= offer.fields[chip].size())
			continue;
		const std::string& field = offer.fields[chip][result.chips[chip]];
		if(!field.empty() && field != offer.own[chip]) choice.mapping[offer.roles[chip]] = field;
	}
	return choice;
}

std::filesystem::path lensesFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                 const std::filesystem::path& location) {
	if(dataDirectory.empty()) return {};
	try {
		return affresco::Screen::appDataDirectory(dataDirectory, id, location) / "lenses.json";
	} catch(const affresco::ScreenError&) {
		return {}; // no folder can be this place's: nothing is kept, rather than another place's file
	}
}

bool saveLenses(const std::filesystem::path& file, const std::vector<affresco::format::LensChoice>& was,
                const std::vector<affresco::format::LensChoice>& lenses) {
	if(file.empty()) return false;
	std::vector<LensChoice> merged = loadLenses(file).value_or(std::vector<LensChoice>{});
	const auto drop = [&](const std::string& address) {
		std::erase_if(merged, [&](const LensChoice& kept) { return kept.address == address; });
	};
	for(const LensChoice& before : was) // cleared here
		if(std::ranges::find(lenses, before.address, &LensChoice::address) == lenses.end()) drop(before.address);
	for(const LensChoice& lens : lenses) { // chosen or changed here; the rest stays as the file has it
		const auto before = std::ranges::find(was, lens.address, &LensChoice::address);
		if(before != was.end() && sameChoice(*before, lens)) continue;
		drop(lens.address);
		merged.push_back(lens);
	}
	if(merged.size() > maxLensEntries) // the oldest go: a longer file would be refused whole
		merged.erase(merged.begin(), merged.begin() + static_cast<std::ptrdiff_t>(merged.size() - maxLensEntries));
	return writeLenses(file, merged);
}

std::optional<std::vector<LensChoice>> loadLenses(const std::filesystem::path& file) {
	namespace fs = std::filesystem;
	std::error_code error;
	if(fs::symlink_status(file, error).type() == fs::file_type::not_found) return std::vector<LensChoice>{};
	const std::optional<std::string> text = readCapped(file);
	if(!text) return std::nullopt;
	const json parsed = json::parse(*text, nullptr, false);
	if(!parsed.is_object() || !parsed.contains("lenses") || !parsed["lenses"].is_array() ||
	   parsed["lenses"].size() > maxLensEntries || !std::ranges::all_of(parsed["lenses"], wellFormed))
		return std::nullopt;
	std::vector<LensChoice> lenses;
	for(const json& entry : parsed["lenses"])
		lenses.push_back({entry["address"].get<std::string>(), entry["lens"].get<std::string>(),
		                  entry.value("mapping", json::object())});
	return lenses;
}

/// What a Lenses holds; the screen's listener and the window's callbacks hold it weakly.
struct Lenses::State {
	affresco::Screen& screen;                ///< The app's screen.
	affresco::Window& window;                ///< The app's window.
	CollectionAt collectionAt;               ///< Finds a panel's collection.
	std::filesystem::path file;              ///< The lenses file; empty for none.
	bool hoverMark = false;                  ///< Whether the mark shows.
	affresco::Connection keys = 0;           ///< The window's keys.
	affresco::Connection moves = 0;          ///< The window's pointer moves.
	affresco::Connection scrolls = 0;        ///< The window's scrolls, which move what the mark is over.
	affresco::Connection resizes = 0;        ///< The window's sizes, which move it too.
	std::uint64_t choice = 0;                ///< The chooser open, or 0.
	std::uint64_t timer = 0;                 ///< The mark's wait, or 0.
	std::uint64_t mark = 0;                  ///< The mark shown, or 0.
	affresco::Rect markArea{};               ///< Where the mark's collection is, while it shows.
	std::vector<LensChoice> saved{};         ///< The choices as this window last read or wrote them.
	const affresco::Panel* rested = nullptr; ///< The panel the pointer rests over; compared, never followed.
	std::weak_ptr<State> self{};             ///< Itself, for the callbacks it gives.

	/// Opens the chooser over the collection a panel shows.
	/// @param over The panel, or nullptr.
	/// @return Whether it opened.
	bool open(const affresco::Panel* over);
	/// Opens the chooser on a key: L or the shortcut.
	/// @param event The key.
	void key(const affresco::KeyEvent& event);
	/// Follows the pointer for the mark.
	/// @param position Where it is.
	void moved(affresco::Vec2 position);
	/// Shows the mark over the collection under the pointer, if there is one.
	void showMark();
	/// Hides the mark and stops waiting for it.
	void hideMark();
	/// Hides the mark when what it was over may have moved (a scroll, a resize, a key): it shows again, at the
	/// collection's new place, once the pointer rests again.
	void markMoved();
};

bool Lenses::State::open(const affresco::Panel* over) {
	if(!over || window.choosing() || !collectionAt) return false;
	const std::optional<Collection> collection = collectionAt(*over);
	if(!collection || !collection->panel) return false;
	LensOffer offer = offerFor(*collection, screen.lenses());
	offer.options.area = collection->panel->screenBounds();
	hideMark();
	rested = nullptr; // once it closes, the mark waits for the pointer again
	affresco::ChooseOptions options = offer.options;
	choice = window.choose(std::move(options), [weak = self, offer = std::move(offer)](affresco::ChooseResult result) {
		const std::shared_ptr<State> state = weak.lock();
		if(!state) return;
		state->choice = 0;
		if(result.closed) return;
		const LensChoice chosen = choiceOf(offer, result);
		state->screen.setLens(chosen.address, chosen.lens, chosen.mapping);
	});
	return choice != 0;
}

void Lenses::State::key(const affresco::KeyEvent& event) {
	if(event.action == affresco::Action::Press) markMoved();
	if(event.key != affresco::Key::L || event.action != affresco::Action::Press) return;
#ifdef __APPLE__
	const bool command = event.mods.super();
#else
	const bool command = event.mods.control();
#endif
	if(window.keyTaken()) return; // a binding of the app took it: the app's wins
	if(command && event.mods.shift()) {
		if(!open(window.hoveredPanel())) open(window.focusedPanel());
		return;
	}
	constexpr int others = 0x000F;                                  // Shift, Control, Alt, Super
	if((event.mods.bits & others) != 0 || screen.keyUsed()) return; // typed, heard by "onKey", or moved the focus
	open(window.hoveredPanel());
}

void Lenses::State::moved(affresco::Vec2 position) {
	if(mark != 0 && !markArea.contains(position)) hideMark();
	const affresco::Panel* now = window.hoveredPanel();
	if(now == rested) return;
	rested = now;
	if(mark != 0) return; // still over the collection marked
	window.cancelTimer(timer);
	timer = window.setTimer(markDelayMs, [weak = self] {
		if(const std::shared_ptr<State> state = weak.lock()) {
			state->timer = 0;
			state->showMark();
		}
	});
}

void Lenses::State::showMark() {
	const affresco::Panel* over = window.hoveredPanel();
	if(!over || window.choosing() || !collectionAt) return;
	const std::optional<Collection> collection = collectionAt(*over);
	if(!collection || !collection->panel) return;
	markArea = collection->panel->screenBounds();
	mark = window.showMark(affresco::AreaMark{markArea, "eye", "Show it another way"}, [weak = self] {
		if(const std::shared_ptr<State> state = weak.lock()) state->open(state->window.hoveredPanel());
	});
}

void Lenses::State::hideMark() {
	window.cancelTimer(timer);
	timer = 0;
	window.hideMark(mark);
	mark = 0;
}

void Lenses::State::markMoved() {
	if(mark == 0 && timer == 0) return;
	hideMark();
	rested = nullptr; // the next move waits again
}

Lenses::Lenses(affresco::Screen& screen, affresco::Window& window, CollectionAt collectionAt,
               std::filesystem::path file, bool hoverMark)
    : state_(std::make_shared<State>(screen, window, std::move(collectionAt), std::move(file), hoverMark)) {
	state_->self = state_;
	if(!state_->file.empty())
		if(const std::optional<std::vector<LensChoice>> saved = loadLenses(state_->file))
			for(const LensChoice& lens : *saved) screen.setLens(lens.address, lens.lens, lens.mapping);
	state_->saved = screen.lenses();
	screen.onLensesChanged([weak = std::weak_ptr<State>(state_)] {
		const std::shared_ptr<State> state = weak.lock();
		if(!state || state->file.empty()) return;
		std::vector<LensChoice> now = state->screen.lenses();
		if(saveLenses(state->file, state->saved, now)) state->saved = std::move(now);
	});
	state_->keys = window.onKey.connect([state = state_.get()](const affresco::KeyEvent& event) { state->key(event); });
	if(!hoverMark) return;
	State* state = state_.get();
	state->moves =
	    window.onMouseMove.connect([state](const affresco::MouseMoveEvent& event) { state->moved(event.position); });
	state->scrolls = window.onScroll.connect([state](const affresco::ScrollEvent&) { state->markMoved(); });
	state->resizes = window.onResize.connect([state](const affresco::ResizeEvent&) { state->markMoved(); });
}

Lenses::~Lenses() {
	State& state = *state_;
	state.window.onKey.disconnect(state.keys);
	if(state.moves != 0) state.window.onMouseMove.disconnect(state.moves);
	if(state.scrolls != 0) state.window.onScroll.disconnect(state.scrolls);
	if(state.resizes != 0) state.window.onResize.disconnect(state.resizes);
	state.hideMark();
	if(state.choice != 0) state.window.cancelChoose(state.choice);
}

bool Lenses::open(const affresco::Panel* over) { return state_->open(over); }

} // namespace host
