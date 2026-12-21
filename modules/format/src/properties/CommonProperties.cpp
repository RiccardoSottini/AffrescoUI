/// @file
/// The properties every panel has (format::Properties::commonProperty(), shapeProperty(), applyMaterial(), overlay(),
/// snapshot()), and those of the core widget types: labels, text areas, rows, columns and grids (widgetProperty()).

#include "Engine.hpp"
#include "LayoutProperties.hpp"
#include "Properties.hpp"
#include "PropertyValues.hpp"
#include "NodeKeys.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// The longest a part's own morph may take, in milliseconds.
constexpr float longestMorphMs = 2000.0f;

/// Reads which changes animate a part: `true`, `false` or `"all"`.
/// @param value The value.
/// @param at Its place, for errors.
/// @return The policy.
/// @throws DocumentError If it is something else.
MorphPolicy morphPolicy(const json& value, const std::string& at) {
	if(value.is_boolean()) return value.get<bool>() ? MorphPolicy::Changes : MorphPolicy::Off;
	if(value.is_string() && value.get_ref<const std::string&>() == "all") return MorphPolicy::All;
	fail(at, R"(expected true, false, "all" or { "on", "ms", "easing" })");
}

/// Reads a morph's curve: "settle", "out", "inOut" or "linear".
/// @param value The value.
/// @param at Its place, for errors.
/// @return The curve.
/// @throws DocumentError If it is something else.
MorphEasing morphEasing(const json& value, const std::string& at) {
	static constexpr std::array<std::pair<std::string_view, MorphEasing>, 4> easings{{{"settle", MorphEasing::Settle},
	                                                                                  {"out", MorphEasing::Out},
	                                                                                  {"inOut", MorphEasing::InOut},
	                                                                                  {"linear", MorphEasing::Linear}}};
	const std::string name = string(value, at);
	for(const auto& [easing, curve] : easings)
		if(easing == name) return curve;
	fail(at, R"(expected "settle", "out", "inOut" or "linear")");
}

/// Applies "morph": `true`, `false`, `"all"`, or `{ "on", "ms", "easing" }`, to a panel's policy and timing.
/// @param panel The panel.
/// @param value The value.
/// @param at Its place, for errors.
/// @throws DocumentError If it is malformed: another value, another key, `ms` outside 0 to 2,000, another curve.
void applyMorph(Panel& panel, const json& value, const std::string& at) {
	if(!value.is_object()) {
		panel.setMorphPolicy(morphPolicy(value, at));
		return;
	}
	for(const auto& item : value.items())
		if(const std::string& key = item.key(); key != "on" && key != "ms" && key != "easing")
			fail(std::format("{}.{}", at, key), R"(expected "on", "ms" or "easing")");
	MorphTimingOverride timing;
	if(const auto ms = value.find("ms"); ms != value.end()) {
		const float milliseconds = number(*ms, at + ".ms");
		if(milliseconds < 0.0f || milliseconds > longestMorphMs) fail(at + ".ms", "expected 0 to 2000 milliseconds");
		timing.ms = static_cast<std::uint16_t>(std::lround(milliseconds));
	}
	if(const auto easing = value.find("easing"); easing != value.end())
		timing.easing = morphEasing(*easing, at + ".easing");
	const auto on = value.find("on");
	panel.setMorphPolicy(on == value.end() ? MorphPolicy::Inherit : morphPolicy(*on, at + ".on")); // timing only
	panel.setMorphTiming(timing);
}

/// Checks "shape": `false`, or roles to a field name or an expression. It describes a collection for lenses and sets
/// nothing on the panel.
/// @param value The value as written.
/// @param at Its place, for errors.
/// @throws DocumentError If it is malformed.
void checkShape(const json& value, const std::string& at) {
	if(const auto problem = shapeProblem(value)) fail(at + problem->first, problem->second);
}

} // namespace

bool Properties::commonProperty(Panel& panel, Record& record, const KeyValue& property, Look& look) const {
	return panelOnlyProperty(panel, property, look) || recordProperty(panel, record, property, look);
}

bool Properties::panelOnlyProperty(Panel& panel, const KeyValue& property, Look& look) const {
	const auto& [slot, value, at] = property;
	switch(slot) {
	case Slot::Id:
		panel.setId(string(value, at));
		break;
	case Slot::Color:
		look.background = color(value, at);
		break;
	case Slot::Visible:
		panel.setVisible(boolean(value, at));
		break;
	case Slot::Cursor:
		panel.setCursor(cursor(value, at));
		break;
	case Slot::Tooltip:
		panel.setTooltip(text(value));
		break;
	case Slot::Role:
		panel.setAccessibleRole(text(value));
		break;
	case Slot::Label:
		panel.setAccessibleLabel(text(value));
		break;
	case Slot::Description:
		panel.setAccessibleDescription(text(value));
		break;
	case Slot::Scroll:
		look.scroll = scroll(value, at);
		break;
	case Slot::Morph:
		applyMorph(panel, value, at);
		break;
	case Slot::Shape:
		checkShape(value, at);
		break;
	case Slot::Lens: // the lens layer reads them (LensLayer.hpp)
		break;
	case Slot::Tucked: // the parent's layout leaves it out, and its drawer offers it (giveDrawer())
		panel.setTucked(boolean(value, at));
		break;
	case Slot::Filter: // checked as written: a text, or an expression giving one; the builder applies it
		string(value, at);
		break;
	default:
		return false;
	}
	return true;
}

bool Properties::recordProperty(Panel& panel, Record& record, const KeyValue& property, Look& look) const {
	const auto& [slot, value, at] = property;
	switch(slot) {
	case Slot::Disabled:
		record.disabled = boolean(value, at);
		panel.setAccessibleState(withDisabled(panel.accessibleState(), record.disabled));
		break;
	case Slot::Transition:
		transition(value, at);
		record.transition = value;
		break;
	case Slot::Overlay:
		overlay(panel, record, value, at, look);
		break;
	case Slot::Snapshot:
		snapshot(value, at, look);
		break;
	case Slot::Focusable:
		record.focusable = boolean(value, at);
		break;
	case Slot::TabIndex:
		// Clamped before the cast: a number past int's range (1e30) would be undefined behaviour
		record.tabIndex = static_cast<int>(std::clamp(number(value, at), -1.0f, 1.0e9f));
		break;
	case Slot::Arrows:
		record.arrows = string(value, at);
		if(record.arrows != "vertical" && record.arrows != "horizontal" && record.arrows != "both")
			fail(at, R"(expected "vertical", "horizontal" or "both")");
		break;
	case Slot::Mnemonic: {
		const std::string letter = text(value);
		record.mnemonic =
		    letter.empty() ? '\0' : static_cast<char>(std::tolower(static_cast<unsigned char>(letter.front())));
		break;
	}
	default:
		return false;
	}
	return true;
}

void Properties::transition(const json& value, const std::string& at) const {
	for(const auto& [property, ms] : object(value, at).items()) {
		if(!engine_.types.transitionable(property))
			fail(std::format("{}.{}", at, property), R"(only "color", "textColor" and "borderColor" can transition)");
		number(ms, concatenate(at, ".", property));
	}
}

std::pair<bool, bool> Properties::scroll(const json& value, const std::string& at) {
	const std::string mode = value.is_boolean() ? (value.get<bool>() ? "vertical" : "none") : string(value, at);
	if(mode != "vertical" && mode != "horizontal" && mode != "both" && mode != "none")
		fail(at, R"(expected "vertical", "horizontal", "both" or "none")");
	return {mode == "horizontal" || mode == "both", mode == "vertical" || mode == "both"};
}

bool Properties::shapeProperty(Panel& panel, Slot slot, const json& value, const std::string& at, Look& look) const {
	switch(slot) {
	case Slot::Radius:
		panel.setCornerRadii(radii(value, at));
		break;
	case Slot::BorderWidth:
		panel.setBorder(pixels(value, at), panel.borderColor());
		break;
	case Slot::BorderColor:
		look.border = color(value, at);
		break; // set last, as it may transition
	case Slot::Shadow:
		panel.setShadow(engine_.document.shadow(value, at));
		look.ownShadow = true;
		break;
	case Slot::Material:
		look.material = resolveMaterial(engine_.document, value, at);
		break;
	case Slot::Gradient:
		panel.setGradient(gradient(value, at));
		break;
	case Slot::Cache:
		panel.setCached(boolean(value, at));
		break;
	case Slot::Overflow:
		panel.setOverflowVisible(overflowVisible(value, at));
		break;
	default:
		return false;
	}
	return true;
}

void Properties::applyMaterial(Panel& panel, const Look& look) const {
	if(!look.material) return;
	const auto& [material, weight] = *look.material;
	panel.setMaterial(material);
	panel.setWeight(weight);
	MorphTimingOverride timing = panel.morphTiming(); // the node's own "morph" timing, with the material's spring
	timing.spring = weight;
	panel.setMorphTiming(timing);
	if(!look.ownShadow) panel.setShadow(elevationShadow(material.elevation, engine_.document.light()));
}

void Properties::overlay(Panel& panel, Record& record, const json& value, const std::string& at, Look& look) const {
	static constexpr std::array<std::string_view, 6> keys = {"anchor", "placement", "flip", "open", "dismiss", "modal"};
	const json& overlay = object(value, at);
	for(const auto& [k, v] : overlay.items())
		if(std::ranges::find(keys, k) == keys.end())
			fail(concatenate(at, ".", k), "unknown property (expected anchor, placement, flip, open, dismiss or modal)");
	std::string anchor = overlay.contains("anchor") ? string(overlay["anchor"], at + ".anchor") : "";
	if(anchor.starts_with('#')) anchor.erase(0, 1);
	record.overlayAnchor = anchor;
	panel.setOverlay(anchor, overlay.contains("placement") ? placement(overlay["placement"], at + ".placement")
	                                                       : Placement::Below,
	                 overlay.contains("flip") && boolean(overlay["flip"], at + ".flip"));
	if(overlay.contains("open")) overlayOpen(record, overlay["open"], at + ".open", look);
	if(overlay.contains("dismiss")) {
		if(string(overlay["dismiss"], at + ".dismiss") != "outside") fail(at + ".dismiss", "expected \"outside\"");
		if(!record.overlayOpen) fail(at + ".dismiss", R"(needs "open" to be a state path, e.g. "state.menuOpen")");
		record.dismissOutside = true;
	}
	record.modal = overlay.contains("modal") && boolean(overlay["modal"], at + ".modal");
	showModal(panel, record, look);
}

void Properties::overlayOpen(Record& record, const json& open, const std::string& at, Look& look) const {
	if(!open.is_string()) {
		look.overlayOpen = truthy(open);
		return;
	}
	record.overlayOpen = open.get<std::string>(); // a state path, so a click outside can close it
	look.overlayOpen =
	    truthy(format::lookup(*record.overlayOpen, engine_.document.context(*record.locals, json::object()), at));
}

void Properties::snapshot(const json& value, const std::string& at, Look& look) {
	if(value.is_string()) {
		look.snapshot = value.get<std::string>(); // empty: drawn in place, so a binding can turn it off
		return;
	}
	static constexpr std::array<std::string_view, 2> keys = {"image", "scale"};
	const json& snapshot = object(value, at);
	for(const auto& [k, v] : snapshot.items())
		if(std::ranges::find(keys, k) == keys.end())
			fail(concatenate(at, ".", k), "unknown property (expected image or scale)");
	if(!snapshot.contains("image")) fail(at, R"(needs "image", the name image nodes show it by)");
	look.snapshot = string(snapshot["image"], at + ".image");
	if(!snapshot.contains("scale")) return;
	look.snapshotScale = number(snapshot["scale"], at + ".scale");
	if(look.snapshotScale <= 0.0f || look.snapshotScale > 4.0f)
		fail(at + ".scale", "expected a number above 0, at most 4");
}

// The window draws a snapshot into its image before each frame in which it changed; image nodes show it by name
void Properties::showSnapshot(Panel& panel, Record& record, const Look& look, bool isRoot) const {
	if(look.snapshot.empty()) {
		if(record.snapshotImage.empty()) return;
		panel.clearSnapshot();
		images().setNamed(std::exchange(record.snapshotImage, {}), nullptr);
		return;
	}
	const std::string at = record.path + ".snapshot";
	if(isRoot) fail(at, "not allowed on the root, which always fills the window");
	if(panel.isOverlay() && !panel.isSnapshot()) fail(at, R"(not allowed with "overlay": give it to a node inside)");
	if(look.snapshot == record.snapshotImage && look.snapshotScale == record.snapshotScale) return;
	if(look.snapshot != record.snapshotImage && !record.snapshotImage.empty())
		images().setNamed(record.snapshotImage, nullptr);
	record.snapshotImage = look.snapshot;
	record.snapshotScale = look.snapshotScale;
	// The window keeps the panel, and so the handler, after the runtime is gone
	panel.setSnapshot(look.snapshotScale, [&engine = engine_, alive = std::weak_ptr<bool>(engine_.alive),
	                                       name = look.snapshot](const std::shared_ptr<const Bitmap>& image) {
		if(!alive.expired()) engine.document.images().setNamed(name, image);
	});
}

// A modal overlay traps the focus while it is open, and gives it back when it closes
void Properties::showModal(Panel& panel, Record& record, const Look& look) const {
	if((record.modal && look.overlayOpen.value_or(true)) == record.modalShown) return;
	record.modalShown = !record.modalShown;
	engine_.events.modal(panel, record.modalShown);
}

bool Properties::widgetProperty(Look& look, Slot slot, const json& value, const std::string& at) const {
	return (look.label && textProperty(look, slot, value, at)) ||
	       (look.stack && stackProperty(*look.stack, slot, value, at)) ||
	       (look.grid && gridProperty(*look.grid, slot, value, at));
}

namespace {

/// Takes "justify" out of a label's align: a horizontal placement of labels only, lines from the start,
/// stretched to the width. "justify" alone, or "justify center": the vertical placement stays.
/// @param written The align value, rewritten with "start" in place of "justify".
/// @return Whether it justified.
bool takeJustify(json& written) {
	if(written.is_string()) {
		const std::string both = written.get<std::string>();
		const std::size_t first = std::min(both.find_first_not_of(' '), both.size());
		const std::size_t after = first + std::string_view("justify").size();
		const bool justify =
		    both.compare(first, after - first, "justify") == 0 && (after >= both.size() || both[after] == ' ');
		if(justify)
			written = both.find_first_not_of(' ', after) == std::string::npos ? "start" : "start" + both.substr(after);
		return justify;
	}
	if(written.is_object() && written.value("horizontal", json()) == "justify") {
		written["horizontal"] = "start";
		return true;
	}
	return false;
}

} // namespace

// Labels and text areas
bool Properties::textProperty(Look& look, Slot slot, const json& value, const std::string& at) const {
	Label& label = *look.label;
	if(slot == Slot::TextColor) look.foreground = color(value, at);
	else if(slot == Slot::Padding) label.setPadding(number(value, at));
	else if(slot == Slot::Wrap) label.setWrap(boolean(value, at));
	else if(slot == Slot::Font) label.setFont(font(value, at));
	else if(slot == Slot::Align) {
		json written = value;
		const bool justify = takeJustify(written);
		const auto [horizontal, vertical] = alignments(written, at);
		label.setAlignment(horizontal, vertical);
		label.setJustify(justify);
	} else if(slot == Slot::FitText && value.is_boolean()) label.setFitToText(value.get<bool>());
	else if(slot == Slot::FitText)
		label.setFitToText(true, number(object(value, at).value("maxWidth", json()), at + ".maxWidth"));
	else if(look.textArea && slot == Slot::Placeholder) look.textArea->setPlaceholder(text(value));
	else if(look.textArea && slot == Slot::PlaceholderColor) look.textArea->setPlaceholderColor(color(value, at));
	else return false;
	return true;
}

// Rows and columns
bool Properties::stackProperty(Stack& stack, Slot slot, const json& value, const std::string& at) {
	if(slot == Slot::Gap) stack.setGap(number(value, at));
	else if(slot == Slot::Direction) {
		const std::string direction = string(value, at);
		if(direction != "row" && direction != "column") fail(at, R"(expected "row" or "column")");
		stack.setDirection(direction == "row" ? Direction::Row : Direction::Column);
	} else if(slot == Slot::Wrap) stack.setWrap(boolean(value, at));
	else return false;
	return true;
}

bool Properties::gridProperty(Grid& grid, Slot slot, const json& value, const std::string& at) {
	if(slot == Slot::Columns) grid.setColumns(gridTracks(value, at));
	else if(slot == Slot::Gap) grid.setGap(number(value, at));
	else return false;
	return true;
}

} // namespace affresco::format
