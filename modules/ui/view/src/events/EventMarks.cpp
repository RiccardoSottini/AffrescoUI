/// @file
/// Events: which parts of an event came from another device (DeviceMarks). A panel gives back what it shows, so an
/// event is traced through the panel's own values.

#include "DeviceMarks.hpp"
#include "ViewEngine.hpp"
#include "Events.hpp"
#include "Reads.hpp"

#include "affresco/render/TextArea.hpp"

#include <algorithm>
#include <array>
#include <ranges>

namespace affresco::format {

namespace {

/// The fields of an event that say what the person did, never what is shown: a key, a button, the files dropped from
/// another program. Any other field counts as what the panel gave, so a new one is traced until it is named here.
constexpr std::array<std::string_view, 5> gestures = {"type", "key", "shortcut", "button", "files"};

/// The values of a text field that give its text.
constexpr std::array<std::string_view, 2> textKeys = {"text", "value"};

/// A value a panel shows.
struct ShownValue {
	json value;        ///< It.
	MarkedParts parts; ///< The parts of it another device wrote.
};

/// Whether a value holds a text outside the parts another device wrote.
/// @param value The value.
/// @param parts Those parts.
/// @param text The text.
/// @return It.
bool offers(const json& value, const MarkedParts& parts, const std::string& text) {
	if(std::ranges::find(parts, std::string()) != parts.end()) return false;
	if(value.is_string()) return value.get_ref<const std::string&>() == text;
	if(value.is_array()) {
		for(std::size_t i = 0; i < value.size(); ++i)
			if(offers(value[i], parts.empty() ? parts : partsWithin(parts, "/" + std::to_string(i)), text)) return true;
		return false;
	}
	if(!value.is_object()) return false;
	for(const auto& [key, member] : value.items()) {
		std::string place;
		if(!parts.empty()) appendKey(place, key);
		if(offers(member, parts.empty() ? parts : partsWithin(parts, place), text)) return true;
	}
	return false;
}

/// Whether every text of a value is offered by what a panel shows.
/// @param value The value.
/// @param shown What it shows.
/// @return It.
bool offered(const json& value, const std::vector<ShownValue>& shown) {
	if(value.is_structured())
		return std::ranges::all_of(value, [&shown](const json& member) { return offered(member, shown); });
	if(!value.is_string() || value.get_ref<const std::string&>().empty()) return true;
	const std::string& text = value.get_ref<const std::string&>();
	return std::ranges::any_of(shown, [&text](const ShownValue& one) { return offers(one.value, one.parts, text); });
}

/// The fields of an event that hold a text or a structure the panel gave.
/// @param event The event.
/// @return Their names.
std::vector<std::string> saidBy(const json& event) {
	std::vector<std::string> said;
	for(const auto& [key, value] : event.items()) {
		const bool holds = value.is_structured() || (value.is_string() && !value.get_ref<const std::string&>().empty());
		if(holds && std::ranges::find(gestures, key) == gestures.end()) said.push_back(key);
	}
	return said;
}

} // namespace

bool Events::boundMarked(const Record& record) const {
	if(!record.bind) return false;
	try {
		const json::json_pointer pointer =
		    statePointer(*record.bind, engine_.document.context(*record.locals, json::object()), record.path + ".bind");
		const json& state = engine_.versions.state();
		if(state.contains(pointer) && state.at(pointer) == json(""))
			return false; // nothing left of what was written there
		return !engine_.deviceWrites.marks().partsShown(pointer.to_string()).empty();
	} catch(const DocumentError&) {
		return false; // "settings.x", a device's own, or a path that is reported when the value is written
	}
}

MarkedParts Events::partsOf(const Panel& panel, const Record& record, const json& event) const {
	if(!engine_.deviceWrites.marks().active() || !record.node) return {};
	const std::vector<std::string> said = saidBy(event);
	if(said.empty()) return {};
	const DocumentContext::BudgetScope budget(engine_.document);
	const bool typed = dynamic_cast<const TextArea*>(&panel) != nullptr;
	bool marked = record.handed || boundMarked(record);
	std::vector<ShownValue> shown{{record.node->own, {}}};
	for(const CompiledProperty& property : record.node->properties) {
		if(!property.value.dynamic() || (typed && std::ranges::find(textKeys, property.key) == textKeys.end()))
			continue;
		MarkedParts parts;
		json value = engine_.document.evaluate(property.value.written(), *record.locals, emptyObject(),
		                                       record.path + "." + property.key, parts);
		marked = marked || !parts.empty();
		shown.push_back({std::move(value), std::move(parts)});
	}
	MarkedParts result;
	if(!marked) return result;
	for(const std::string& field : said)
		if(!offered(event[field], shown)) addParts(result, {std::string()}, "/" + field);
	return result;
}

} // namespace affresco::format
