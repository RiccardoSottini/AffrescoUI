/// @file
/// The portal step: an app's own button opens a portal of one of its parts (a "pop out"), or closes it, asking the
/// host (Runtime::onPortalRequested, Runtime::onPortalCloseRequested). A view of the person's, never a change of the
/// document or of the state, and only from the person's own press or key, since it opens a window over the desktop.
/// The host decides: with none listening, the step does nothing and says so in the log.

#include "Engine.hpp"
#include "StepRegistry.hpp"

#include <affresco/core/Log.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace affresco::format {

namespace {

constexpr std::size_t maxAddress = 256u; ///< The longest address a portal step takes, in bytes.
constexpr std::size_t maxItem = 128u;    ///< The longest item identity a portal step takes, in bytes.

/// Reads the part's address: an "#id" (or a path of ids), or a definition's program address ("/program/...").
/// @param value The evaluated value.
/// @param at Its place, for errors.
/// @return The address.
/// @throws DocumentError If it is neither, or longer than 256 bytes.
std::string readAddress(const json& value, const std::string& at) {
	if(!value.is_string()) fail(at, R"(expected the part's address: "#id" or "/program/<file>/<name>")");
	std::string address = value.get<std::string>();
	const bool part = address.size() > 1u && address.starts_with('#');
	if(!part && !address.starts_with("/program/"))
		fail(at, R"(expected the part's address: "#id" or "/program/<file>/<name>")");
	if(address.size() > maxAddress) fail(at, "the address is longer than 256 bytes");
	return address;
}

/// Reads the item of the part's row: its identity, a text or a number, or null for a part outside a repeat.
/// @param value The evaluated value.
/// @param at Its place, for errors.
/// @return The identity, or null.
/// @throws DocumentError If it is another kind of value, or a text longer than 128 bytes.
json readItem(const json& value, const std::string& at) {
	if(value.is_null() || value.is_number()) return value;
	if(!value.is_string()) fail(at, R"(expected the item's identity: its "id" or "ref", a text or a number)");
	if(value.get_ref<const std::string&>().size() > maxItem) fail(at, "the item's identity is longer than 128 bytes");
	return value;
}

/// The part's size as it is shown now: the sender's own ancestor with that id, so a button inside a row finds its
/// row's part, else the first panel the address names in the window.
/// @param s The step.
/// @param address The part's address.
/// @return Its size; zero when it isn't shown or is a program address.
Vec2 frameOf(const Running& s, const std::string& address) {
	const std::string_view id = std::string_view(address).substr(1);
	if(!address.starts_with('#') || id.contains(' ')) return {};
	for(const Panel* panel = &s.sender; panel; panel = panel->parent())
		if(panel->id() == id) return {panel->bounds().width(), panel->bounds().height()};
	const Engine& engine = s.steps.engine();
	const Panel* found = engine.window ? Events::findByPath(engine.window->root(), address) : nullptr;
	return found ? Vec2{found->bounds().width(), found->bounds().height()} : Vec2{};
}

/// Reads what a portal step names: `"portal": "#id"` (with `"item"` beside it), `"portal": {"of", "item"}` or
/// `"portal": "close", "of": "#id"`.
/// @param s The step.
/// @param closing Set to whether it closes the portal.
/// @return The part, its frame not yet measured.
/// @throws DocumentError If the step is none of the three forms, or a value is out of bounds.
PortalSpec readSpec(const Running& s, bool& closing) {
	const std::string at = s.where + ".portal";
	const json value = s.value("portal");
	closing = value == "close";
	PortalSpec spec;
	if(value.is_object()) {
		if(!value.contains("of")) fail(at, R"(expected {"of": "#id", "item": ...})");
		spec.address = readAddress(value["of"], at + ".of");
		if(value.contains("item")) spec.item = readItem(value["item"], at + ".item");
		return spec;
	}
	if(closing) {
		if(!s.step.contains("of")) fail(at, R"(expected the part to close: "of": "#id")");
		spec.address = readAddress(s.value("of"), s.where + ".of");
	} else spec.address = readAddress(value, at);
	if(s.step.contains("item")) spec.item = readItem(s.value("item"), s.where + ".item");
	return spec;
}

/// Runs a "portal" step: asks the host to open a portal of a part, or to close it.
/// @param s The step running.
/// @return Nothing for a step other than "portal", which another group runs; else true.
/// @throws DocumentError If it runs from a revision, a preview or anything but the person's own press, or names its
/// part wrongly.
std::optional<bool> runPortalStep(const Running& s) {
	if(!s.step.contains("portal")) return std::nullopt;
	s.steps.checkControl(s.where); // a revision or a preview can't open windows over the person's desktop
	Engine& engine = s.steps.engine();
	if(!engine.personPressing()) fail(s.where + ".portal", "a portal opens only from the person's own click or key");
	bool closing = false;
	PortalSpec spec = readSpec(s, closing);
	Signal<const PortalSpec&>& ask = closing ? engine.owner.onPortalCloseRequested : engine.owner.onPortalRequested;
	if(ask.empty()) {
		log(LogLevel::Warning,
		    "AffrescoUI screen: " + s.where + ": this host opens no portals"); // not the screen's fault
		return true;
	}
	if(!closing) spec.frame = frameOf(s, spec.address);
	ask.emit(spec);
	return true;
}

} // namespace

void registerPortalSteps(StepRegistry& registry) {
	registry.add({"portal", {{"portal", {"of", "item"}, true}}, runPortalStep});
}

} // namespace affresco::format
