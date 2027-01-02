/// @file
/// format::Handover: telling what the person is at, and going on with it.

#include "Handover.hpp"

#include "DeviceMarks.hpp"
#include "ViewEngine.hpp"
#include "Record.hpp"

#include "affresco/render/TextArea.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

namespace affresco::format {

namespace {

constexpr std::size_t secretsKept = 256; ///< Secret places, and fields' texts, remembered.

/// The state place a "bind" names, as far as it can be read without evaluating it.
struct BindPlace {
	std::string place; ///< The place around it, or it; "" when nothing can be told.
	std::string name;  ///< The last name written in it.
	bool whole = true; ///< Whether `place` is all it says.
};

/// Whether a character may be in a name of a path.
/// @param character It.
/// @return Whether it may.
bool inName(char character) noexcept {
	return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
	       (character >= '0' && character <= '9') || character == '_' || character == '-';
}

/// Reads a "bind".
/// @param bind It, as written: "state.form.password", "row.password", "state.rows[i].password".
/// @return What it says.
BindPlace placeOf(std::string_view bind) {
	BindPlace result;
	std::vector<std::string> names(1);
	std::size_t plain = 0; // the names before anything that is evaluated
	for(const char character : bind) {
		if(inName(character)) {
			names.back() += character;
			continue;
		}
		if(character != '.' && result.whole) {
			result.whole = false;
			plain = names.size() - (names.back().empty() ? 1U : 0U);
		}
		if(!names.back().empty()) names.emplace_back();
	}
	if(names.back().empty()) names.pop_back();
	if(names.empty()) return {{}, {}, false};
	if(result.whole) plain = names.size();
	result.name = names.back();
	if(names.front() != "state" || plain < 2) return {{}, std::move(result.name), false};
	for(std::size_t i = 1; i < plain; ++i) result.place += "/" + names[i];
	return result;
}

/// A finite number, for a scroll position.
/// @param value The value, from the other end.
/// @return It, or std::nullopt.
std::optional<float> finite(const json& value) {
	if(!value.is_number()) return std::nullopt;
	const auto number = value.get<float>();
	return std::isfinite(number) ? std::optional(number) : std::nullopt;
}

/// What an address and an item name.
/// @param id The address: anything.
/// @param item The item's identity: anything.
/// @return The part.
PortalSpec specOf(const json& id, const json& item) {
	return {id.is_string() ? id.get<std::string>() : std::string(), item, {}};
}

/// Whether an input would let a text be typed in it.
/// @param input The input.
/// @param text The text.
/// @return It.
bool takes(const TextArea& input, const std::string& text) {
	if(input.secret()) return false;
	std::size_t count = 0;
	for(std::size_t i = 0; i < text.size(); ++count) {
		const auto first = static_cast<unsigned char>(text[i++]);
		char32_t character = first; // parsed as JSON, so the text is UTF-8 without a mistake
		if(first >= 0xC0U) character = first & (first >= 0xF0U ? 0x07U : first >= 0xE0U ? 0x0FU : 0x1FU);
		for(; i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0U) == 0x80U; ++i)
			character = (character << 6U) | (static_cast<unsigned char>(text[i]) & 0x3FU);
		const bool control = character < U' ' && character != U'\n' && character != U'\t';
		if(control || !input.accepts(character)) return false;
	}
	return input.maxLength() == 0 || count <= input.maxLength();
}

} // namespace

/* Telling */

json Handover::focus() const {
	const Panel* panel = engine_.window ? engine_.window->focusedPanel() : nullptr;
	const std::optional<PortalSpec> spec = panel ? engine_.portals.specOf(*panel) : std::nullopt;
	if(!spec) return nullptr;
	json focus = {{"id", spec->address}};
	if(!spec->item.is_null()) focus["item"] = spec->item;
	std::optional<std::string> text;
	if(const auto* input = dynamic_cast<const TextArea*>(panel)) {
		if(!input->secret()) text = input->text();
	} else if(const auto* editor = dynamic_cast<const TextEditor*>(panel)) {
		text = editor->text();
		focus["caret"] = {editor->caret().line, editor->caret().column};
	}
	if(text && text->size() <= maxTextBytes && !holds(*text, {})) focus["text"] = std::move(*text);
	return focus;
}

json Handover::scrolls() const {
	json scrolls = json::array();
	if(!engine_.window) return scrolls;
	std::vector<const Panel*> pending{&engine_.window->root()};
	while(!pending.empty() && scrolls.size() < maxScrolls) {
		const Panel* panel = pending.back();
		pending.pop_back();
		if(!panel->isShown()) continue;
		if(panel->isScrollable() && !panel->id().empty()) {
			const std::optional<json> item = engine_.portals.itemOf(*panel);
			if(item) {
				json scroll = {"#" + panel->id(), panel->scrollOffset().x, panel->scrollOffset().y};
				if(!item->is_null()) scroll.push_back(*item);
				scrolls.push_back(std::move(scroll));
			}
		}
		for(const auto& child : panel->children()) pending.push_back(child.get());
	}
	return scrolls;
}

Handover::Secrets Handover::written() const {
	Secrets secrets;
	std::vector<const json*> pending{&engine_.versions.document()};
	while(!pending.empty()) {
		const json& value = *pending.back();
		pending.pop_back();
		if(value.is_object()) {
			const auto secret = value.find("secret");
			const auto bind = value.find("bind");
			if(secret != value.end() && *secret != json(false) && bind != value.end() && bind->is_string()) {
				BindPlace bound = placeOf(bind->get_ref<const std::string&>());
				if(!bound.whole && !bound.name.empty()) secrets.names.insert(std::move(bound.name));
				if(bound.whole) secrets.places.push_back(std::move(bound.place));
			}
		}
		if(value.is_structured())
			for(const json& inside : value)
				if(inside.is_structured()) pending.push_back(&inside);
	}
	return secrets;
}

std::vector<std::string> Handover::keptPlaces() const {
	std::vector<std::string> places = written().places;
	places.insert(places.end(), secret_.begin(), secret_.end());
	const json& document = engine_.versions.document();
	if(const auto sounds = document.find("audio"); sounds != document.end() && sounds->is_object())
		for(const json& sound : *sounds)
			if(sound.is_object() && sound.contains("into") && sound["into"].is_string())
				if(const BindPlace into = placeOf(sound["into"].get_ref<const std::string&>()); !into.place.empty())
					places.push_back(into.place);
	return places;
}

std::function<bool(const json& value)> Handover::secretTest() const {
	return [this, names = written().names](const json& value) { return holds(value, names); };
}

bool Handover::holds(const json& value, const std::set<std::string, std::less<>>& names) const {
	if(all_) return true;
	std::vector<const json*> pending{&value};
	while(!pending.empty()) {
		const json& one = *pending.back();
		pending.pop_back();
		if(one.is_string() && !secretTexts_.empty()) {
			const std::size_t hash = std::hash<std::string>{}(one.get_ref<const std::string&>());
			if(std::ranges::any_of(secretTexts_, [hash](const auto& known) { return known.second == hash; }))
				return true;
		}
		if(one.is_object() && std::ranges::any_of(names, [&one](const auto& name) { return one.contains(name); }))
			return true;
		if(one.is_structured())
			for(const json& inside : one) pending.push_back(&inside);
	}
	return false;
}

void Handover::typedSecret(const Record& record, const json& text, std::string_view place) {
	if(secret_.size() >= secretsKept || secretTexts_.size() >= secretsKept) all_ = true;
	if(all_) return;
	if(!place.empty()) secret_.emplace(place);
	if(!text.is_string() || text == json("")) secretTexts_.erase(record.path);
	else secretTexts_.insert_or_assign(record.path, std::hash<std::string>{}(text.get_ref<const std::string&>()));
}

/* Going on */

void Handover::goOn(json focus, json scrolls, bool device) {
	if(!engine_.window) return;
	// The update of what the state changed is deferred already; the layout after it bounds how far a list scrolls
	engine_.scheduler.defer([this, focus = std::move(focus), scrolls = std::move(scrolls), device] {
		focusOn(focus, device);
		if(!scrolls.is_array() || scrolls.empty()) return;
		engine_.scheduler.once(0.0, [this, scrolls] {
			for(std::size_t i = 0; i < std::min(scrolls.size(), maxScrolls); ++i) scrollTo(scrolls[i]);
		});
	});
}

namespace {

/// Puts an editor's caret where it was.
/// @param editor The editor.
/// @param caret `[line, column]`; anything else leaves it.
void placeCaret(TextEditor& editor, const json& caret) {
	if(!caret.is_array() || caret.size() != 2 || !caret[0].is_number_unsigned() || !caret[1].is_number_unsigned())
		return;
	const TextEditor::Position at{caret[0].get<std::size_t>(), caret[1].get<std::size_t>()};
	editor.selectRange(at, at);
}

} // namespace

bool Handover::isInSight(const Panel& panel) const {
	const Panel* const alone = engine_.window->alone();
	const Panel* above = &panel;
	while(alone && above && above != alone) above = above->parent();
	return above != nullptr;
}

void Handover::focusOn(const json& focus, bool device) {
	if(!focus.is_object()) return;
	Panel* const panel = engine_.portals.panelOf(specOf(focus.value("id", json()), focus.value("item", json())));
	Record* const record = panel ? engine_.reconciler.recordOf(panel) : nullptr;
	if(!record || record->disabled) return;
	auto* const editor = dynamic_cast<TextEditor*>(panel);
	if(!record->focusable && !editor && !dynamic_cast<TextArea*>(panel)) return;
	if(!isInSight(*panel)) return; // it would be typed in unseen
	if(const auto text = focus.find("text"); text != focus.end() && text->is_string() && !record->bind)
		give(*panel, *record, text->get_ref<const std::string&>(), device);
	engine_.window->setFocus(panel);
	if(editor) placeCaret(*editor, focus.value("caret", json()));
}

void Handover::give(Panel& panel, Record& record, const std::string& text, bool device) {
	if(text.size() > maxTextBytes) return;
	auto* const input = dynamic_cast<TextArea*>(&panel);
	auto* const editor = dynamic_cast<TextEditor*>(&panel);
	if(input ? !takes(*input, text) : !editor || editor->readOnly()) return;
	if((input ? input->text() : editor->text()) == text) return;
	if(input) input->setText(text);
	else editor->setText(text);
	record.handed = device && !text.empty();
	if(record.handed) engine_.deviceWrites.marks().activate();
}

void Handover::scrollTo(const json& scroll) const {
	if(!scroll.is_array() || scroll.size() < 3 || scroll.size() > 4) return;
	const std::optional<float> x = finite(scroll[1]), y = finite(scroll[2]);
	if(!x || !y) return;
	Panel* const panel = engine_.portals.panelOf(specOf(scroll[0], scroll.size() == 4 ? scroll[3] : json()));
	if(!panel || !panel->isScrollable()) return;
	static_cast<void>(panel->scrollBy({*x - panel->scrollOffset().x, *y - panel->scrollOffset().y}));
}

std::optional<std::string> Handover::idOf(const PortalSpec& spec) const {
	const Panel* const panel = engine_.window ? engine_.portals.panelOf(spec) : nullptr;
	return panel ? std::optional(panel->id()) : std::nullopt;
}

} // namespace affresco::format
