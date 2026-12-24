/// @file
/// host::Style (Style.hpp): the pick, the chooser it opens by the part picked, the gesture a choice makes, and what
/// a refused or asked one (or one that changes nothing) tells the person.

#include "Style.hpp"

#include "Sculpt.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <string_view>
#include <utility>

namespace host {

namespace {

/// The app's assistant's action that takes a request in words, as `{"text", "picks"}`.
constexpr const char* assistantAction = "assistant.start";

/// A named choice of a chip: what it shows, and its number.
struct Named {
	std::string_view label; ///< What it shows.
	double value;           ///< Its number.
};

/// The Translucent chip's choices: how much what is behind blurs; Off takes the backdrop off.
constexpr std::array<Named, 4> blurChoices{{{"Off", 0.0}, {"Light", 8.0}, {"Medium", 20.0}, {"Strong", 36.0}}};
/// The Elevation chip's choices: how raised the part stands; None takes it off.
constexpr std::array<Named, 4> elevationChoices{{{"None", 0.0}, {"Low", 2.0}, {"Medium", 8.0}, {"High", 16.0}}};
/// The Momentum chip's choices: Off, then each spring (format's names, the default first).
constexpr std::array<std::string_view, 5> springChoices{"", "smooth", "gentle", "snappy", "bouncy"};

/// A number as a chip shows it and the document keeps it: an integer when it is one.
/// @param value The number.
/// @return It.
affresco::json numberJson(double value) {
	if(std::nearbyint(value) == value && std::abs(value) < 1e9) // NOLINT(*-magic-numbers): exact as an integer
		return static_cast<long long>(value);
	return value;
}

/// What a word is called in the chooser: "gentle" is "Gentle".
/// @param name The word.
/// @return Its label.
std::string labelOf(std::string name) {
	if(!name.empty()) name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
	return name;
}

/// A part's name in words: "the " and its id ("filterMenu" is "the filter menu"), else its type.
/// @param node The part's node.
/// @return The name.
std::string spokenName(const affresco::json& node) {
	const std::string id = node.is_object() ? node.value("id", std::string()) : std::string();
	if(id.empty()) return "the " + (node.is_object() ? node.value("type", std::string("part")) : std::string("part"));
	std::string words = "the ";
	for(std::size_t i = 0; i < id.size(); ++i) {
		const auto c = static_cast<unsigned char>(id[i]);
		if(c == '-' || c == '_') {
			words += ' ';
		} else if(std::isupper(c) != 0 && i > 0 && std::islower(static_cast<unsigned char>(id[i - 1])) != 0) {
			words += ' ';
			words += static_cast<char>(std::tolower(c));
		} else {
			words += static_cast<char>(c);
		}
	}
	return words;
}

/// A chip of named numbers, with the one a value is marked (or the value itself added, when none is it).
/// @param role What it is known by.
/// @param label Its name.
/// @param names The choices; the first is 0, for none.
/// @param now The value now, 0 for none.
/// @param values Gets each choice's number.
/// @return The chip.
template <std::size_t N>
affresco::ChooseChip chipOf(std::string role, std::string label, const std::array<Named, N>& names, double now,
                            std::vector<double>& values) {
	affresco::ChooseChip chip{.role = std::move(role), .label = std::move(label), .choices = {}, .selected = 0};
	for(const Named& named : names) {
		chip.choices.emplace_back(named.label);
		values.push_back(named.value);
	}
	const auto found = std::ranges::find(values, now);
	if(found != values.end()) {
		chip.selected = static_cast<std::size_t>(found - values.begin());
		return chip;
	}
	chip.choices.push_back(numberJson(now).dump()); // the part's own value, kept when the chip isn't turned
	values.push_back(now);
	chip.selected = values.size() - 1U;
	return chip;
}

/// The parts the window shows from one written node: every item of a repeat, else one.
/// @param screen The app's screen.
/// @param panel A panel of the window and its children.
/// @param pointer The node's JSON Pointer.
/// @return How many parts it built.
std::size_t builtFrom(const affresco::Screen& screen, affresco::Panel& panel, const std::string& pointer) {
	std::size_t count = 0;
	if(screen.partOf(&panel) == &panel) {
		const affresco::json record = screen.describePart(panel);
		if(record.is_object() && record.value("pointer", affresco::json()) == pointer) ++count;
	}
	for(const std::unique_ptr<affresco::Panel>& child : panel.children()) count += builtFrom(screen, *child, pointer);
	return count;
}

/// The panel at the top of a part's tree: the window's root.
/// @param part A part.
/// @return Its topmost ancestor, or itself.
affresco::Panel& topOf(const affresco::Panel& part) {
	affresco::Panel* top = part.parent();
	if(top == nullptr) return const_cast<affresco::Panel&>(part); // NOLINT(*-const-cast): only counted, never changed
	while(top->parent() != nullptr) top = top->parent();
	return *top;
}

/// Offers the Translucent chip at the part's backdrop now: its blur, 0 for none or one that only changes saturation.
/// @param offer The offer; gets the chip and its backdrops.
/// @param node The part's node as written.
void offerTranslucent(StyleOffer& offer, const affresco::json& node) {
	const affresco::json backdrop = node.value("backdrop", affresco::json());
	const affresco::json blur = backdrop.is_object() ? backdrop.value("blur", affresco::json()) : affresco::json();
	std::vector<double> blurs;
	offer.options.chips.push_back(
	    chipOf("translucent", "Translucent", blurChoices, blur.is_number() ? blur.get<double>() : 0.0, blurs));
	for(const double value : blurs)
		offer.backdrops.push_back(value > 0.0 ? affresco::json{{"blur", numberJson(value)}} : affresco::json());
	const std::size_t shown = offer.options.chips.back().selected;
	if(shown < offer.backdrops.size() && backdrop.is_object() && shown != 0)
		offer.backdrops[shown] = backdrop; // as written, its saturation included
}

/// Offers the Momentum chip, for a part with a drag: Off or its spring now.
/// @param offer The offer; gets the chip, its place and its springs.
/// @param node The part's node as written.
void offerMomentum(StyleOffer& offer, const affresco::json& node) {
	const affresco::json drag = node.value("drag", affresco::json());
	if(!drag.is_object()) return;
	const bool moving = drag.value("momentum", false);
	const std::string now = moving ? drag.value("spring", std::string(springChoices[1])) : std::string();
	affresco::ChooseChip chip{.role = "momentum", .label = "Momentum", .choices = {}, .selected = 0};
	for(const std::string_view spring : springChoices) {
		chip.choices.push_back(spring.empty() ? std::string("Off") : labelOf(std::string(spring)));
		offer.springs.emplace_back(spring);
		if(spring == now) chip.selected = offer.springs.size() - 1U;
	}
	offer.momentumChip = offer.options.chips.size();
	offer.options.chips.push_back(std::move(chip));
}

/// A choice of a chip that sets a key of style: what it shows, and the value it gives the key (null takes it off).
struct KeyChoice {
	std::string label{};       ///< What it shows.
	affresco::json value = {}; ///< The key's value.
};

/// The choices of a chip of pixels: None, then three sizes, and for corners a pill.
/// @param round Whether to end with Round, a pill's radius (the format clamps it to half the shorter side).
/// @return The choices.
std::vector<KeyChoice> pixelChoices(bool round) {
	std::vector<KeyChoice> choices{{"None", nullptr}, {"Small", 4}, {"Medium", 8}, {"Large", 16}};
	if(round) choices.push_back({"Round", 999}); // NOLINT(*-magic-numbers): a pill, as SCREEN_FORMAT.md has it
	return choices;
}

/// The Text size chip's choices: the screen's own fonts, each by its name and size, after Default.
/// @param document The document as built.
/// @return The choices.
std::vector<KeyChoice> fontChoices(const affresco::json& document) {
	std::vector<KeyChoice> choices{{"Default", nullptr}};
	const affresco::json fonts = document.value("fonts", affresco::json::object());
	if(!fonts.is_object()) return choices;
	for(const auto& [name, font] : fonts.items()) {
		if(name == "default" || !font.is_object() || !font.contains("file")) continue;
		const affresco::json size = font.value("size", affresco::json());
		choices.push_back({labelOf(name) + (size.is_number() ? " " + size.dump() : std::string()), name});
	}
	return choices;
}

/// Whether a token's value is a colour: "#..." itself, or a colour for each theme.
/// @param value The token's value.
/// @return true if so.
bool colorToken(const affresco::json& value) {
	const auto hex = [](const affresco::json& text) {
		return text.is_string() && text.get<std::string>().starts_with('#');
	};
	if(hex(value)) return true;
	return value.is_object() && !value.empty() && std::ranges::all_of(value, hex);
}

/// The Text colour chip's choices: Default, then the screen's colour tokens (its `colors` and `tokens`, a colour or
/// another token), a few: the theme's first (a name in the group "color"), then the rest, each by the last part of its
/// name ("Text" for `color.text`; the whole name where two would read the same).
/// @param document The document as built.
/// @return The choices.
std::vector<KeyChoice> colorChoices(const affresco::json& document) {
	constexpr std::size_t mostTokens = 10; // a chip is turned through: past a few, the assistant is the way
	std::vector<KeyChoice> choices{{"Default", nullptr}};
	std::vector<std::string> labels;
	for(const bool themed : {true, false})
		for(const char* const table : {"colors", "tokens"}) {
			const affresco::json tokens = document.value(table, affresco::json::object());
			if(!tokens.is_object()) continue;
			for(const auto& [name, value] : tokens.items()) {
				const bool alias = value.is_string() && value.get<std::string>().starts_with('@');
				if(choices.size() > mostTokens || name.starts_with("color.") != themed || !(colorToken(value) || alias))
					continue;
				const std::size_t dot = name.rfind('.');
				std::string label = labelOf(dot == std::string::npos ? name : name.substr(dot + 1U));
				if(std::ranges::find(labels, label) != labels.end()) label = name;
				labels.push_back(label);
				choices.push_back({std::move(label), "@" + name});
			}
		}
	return choices;
}

/// Offers a chip that sets a key of style, marked at the part's value now (that value added as a choice of its own
/// when none is it, so that it stays when the chip isn't turned).
/// @param offer The offer; gets the chip and its values.
/// @param label The chip's name.
/// @param key The key, which is also the chip's role.
/// @param choices Its choices.
/// @param node The part's node as written.
void offerKey(StyleOffer& offer, std::string label, std::string key, std::vector<KeyChoice> choices,
              const affresco::json& node) {
	const affresco::json now = node.value(key, affresco::json());
	if(choices.size() < 2 && now.is_null()) return; // the screen has nothing to choose from: no fonts, no tokens
	affresco::ChooseChip chip{.role = key, .label = std::move(label), .choices = {}, .selected = 0};
	StyleKeyChip keyChip{.chip = offer.options.chips.size(), .key = std::move(key), .values = {}};
	for(KeyChoice& choice : choices) {
		chip.choices.push_back(std::move(choice.label));
		keyChip.values.push_back(std::move(choice.value));
	}
	const auto found = std::ranges::find(keyChip.values, now);
	if(found == keyChip.values.end()) {
		chip.choices.push_back(now.is_string() ? now.get<std::string>() : now.dump());
		keyChip.values.push_back(now);
	}
	chip.selected = static_cast<std::size_t>(std::ranges::find(keyChip.values, now) - keyChip.values.begin());
	offer.options.chips.push_back(std::move(chip));
	offer.keyChips.push_back(std::move(keyChip));
}

/// Offers the chips of the other keys of style a part takes: Corners and Opacity on any, Padding on one with text or
/// children, Gap on one with children, Text size and Text colour on one with text.
/// @param offer The offer.
/// @param document The document as built: its fonts and colour tokens.
/// @param node The part's node as written.
void offerKeys(StyleOffer& offer, const affresco::json& document, const affresco::json& node) {
	const std::string type = node.value("type", std::string());
	const bool text = node.contains("text") || node.contains("runs") || node.contains("font") ||
	                  node.contains("textColor") || type == "label" || type == "button";
	const bool children = node.contains("children") || node.contains("gap");
	offerKey(offer, "Corners", "radius", pixelChoices(true), node);
	if(text || children) offerKey(offer, "Padding", "padding", pixelChoices(false), node);
	if(children) offerKey(offer, "Gap", "gap", pixelChoices(false), node);
	offerKey(offer, "Opacity", "opacity", {{"Full", nullptr}, {"75%", 0.75}, {"50%", 0.5}, {"25%", 0.25}}, node);
	if(!text) return;
	offerKey(offer, "Text size", "font", fontChoices(document), node);
	offerKey(offer, "Text colour", "textColor", colorChoices(document), node);
}

} // namespace

std::string styleReach(const std::string& name, std::size_t count) {
	if(count <= 1) return "Only " + name;
	std::string many = name.starts_with("the ") ? name.substr(4) : name; // NOLINT(*-magic-numbers): "the "
	const bool plural = many.ends_with('s') && !many.ends_with("ss") && !many.ends_with("us") && !many.ends_with("is");
	if(plural) return "All " + std::to_string(count) + " " + many; // named in the plural already: "the cards"
	if(many.ends_with('s') || many.ends_with('x') || many.ends_with("ch") || many.ends_with("sh")) many += "e";
	return "All " + std::to_string(count) + " " + many + "s";
}

StyleOffer styleOffer(affresco::Screen& screen, const affresco::Panel& part) {
	const affresco::json record = screen.describePart(part);
	const std::string pointer =
	    record.is_object() && record.value("pointer", affresco::json()).is_string() ? record["pointer"] : "";
	const affresco::json& document = screen.versions().document();
	const affresco::json node =
	    pointer.empty() ? affresco::json() : document.value(affresco::json::json_pointer(pointer), affresco::json());
	StyleOffer offer;
	const std::string address = record.is_object() ? record.value("node", std::string()) : std::string();
	offer.address = address.starts_with('#') ? address : pointer;
	offer.options.area = part.screenBounds();
	offer.options.options = {{.id = "apply", .label = "Apply", .icon = {}, .note = {}},
	                         {.id = "reset", .label = "Reset", .icon = {}, .note = "Takes its own style off"}};
	const affresco::json written = node.is_object() ? node : affresco::json::object();
	offerTranslucent(offer, written);
	const affresco::json elevation = written.value("elevation", affresco::json());
	offer.options.chips.push_back(chipOf("elevation", "Elevation", elevationChoices,
	                                     elevation.is_number() ? elevation.get<double>() : 0.0, offer.elevations));
	offerMomentum(offer, written);
	offerKeys(offer, document, written);
	for(const affresco::ChooseChip& chip : offer.options.chips) offer.shownChoices.push_back(chip.selected);
	const auto repeat = record.is_object() ? record.find("repeat") : record.end();
	const bool repeated = record.is_object() && repeat != record.end() && repeat->is_array() && !repeat->empty();
	offer.options.caption =
	    styleReach(spokenName(node), repeated ? builtFrom(screen, topOf(part), pointer) : std::size_t{1});
	return offer;
}

std::optional<affresco::Gesture> styleGesture(const StyleOffer& offer, const affresco::ChooseResult& chosen) {
	if(chosen.closed || chosen.chips.size() != offer.shownChoices.size() || offer.address.empty()) return std::nullopt;
	affresco::GestureStyle style;
	if(chosen.option == resetOption) {
		style.reset = true;
		return affresco::Gesture{.kind = affresco::GestureKind::Style, .addresses = {offer.address}, .style = style};
	}
	const auto turned = [&](std::size_t chip) { return chosen.chips[chip] != offer.shownChoices[chip]; };
	if(turned(translucentChip))
		style.backdrop = offer.backdrops[std::min(chosen.chips[translucentChip], offer.backdrops.size() - 1U)];
	if(turned(elevationChip))
		style.elevation = offer.elevations[std::min(chosen.chips[elevationChip], offer.elevations.size() - 1U)];
	if(offer.momentumChip && turned(*offer.momentumChip))
		style.momentum = offer.springs[std::min(chosen.chips[*offer.momentumChip], offer.springs.size() - 1U)];
	for(const StyleKeyChip& keyChip : offer.keyChips)
		if(keyChip.chip < chosen.chips.size() && turned(keyChip.chip) && !keyChip.values.empty())
			style.keys[keyChip.key] = keyChip.values[std::min(chosen.chips[keyChip.chip], keyChip.values.size() - 1U)];
	if(!style.backdrop && !style.elevation && !style.momentum && style.keys.empty()) return std::nullopt;
	return affresco::Gesture{
	    .kind = affresco::GestureKind::Style, .addresses = {offer.address}, .style = std::move(style)};
}

/// Why a choice changed nothing, as a refusal to tell the person: the part isn't written where a gesture reaches, or
/// no chip was turned.
/// @param offer What was offered.
/// @return The refusal.
affresco::SculptResult unchanged(const StyleOffer& offer) {
	return {.outcome = affresco::SculptOutcome::Refused,
	        .reason = offer.address.empty() ? "Style can't reach this part: nothing in the document writes it alone."
	                                        : "Nothing changed: turn a chip first, then Apply."};
}

/// What a Style tool holds, shared weakly with its pick's and chooser's callbacks.
struct Style::State {
	affresco::Screen& screen;                   ///< The app's screen.
	affresco::Window& window;                   ///< Its window.
	std::uint64_t picking = 0;                  ///< The pick's id while it runs, or 0.
	std::uint64_t choosing = 0;                 ///< The chooser's id while it is open, or 0.
	std::map<std::string, std::string> reach{}; ///< The pick's captions, by the part's pointer, worked out once.
	std::vector<int> revisions{};  ///< The revisions its choices made on main, the latest last: what Mod+Z undoes.
	affresco::Connection keys = 0; ///< Listening for Mod+Z.

	/// Holds the screen and the window.
	/// @param screenIn The app's screen.
	/// @param windowIn Its window.
	State(affresco::Screen& screenIn, affresco::Window& windowIn) : screen(screenIn), window(windowIn) {}

	/// The part a hit panel offers: the nearest with an address of its own.
	/// @param hit The panel under the pointer, or nullptr.
	/// @return The part, or nullptr for none (the window's background).
	[[nodiscard]] affresco::Panel* candidate(affresco::Panel* hit) const {
		affresco::Panel* part = screen.partOf(hit);
		return part == &window.root() ? nullptr : part;
	}

	/// What a choice on a part reaches, as the pick shows it beside the part.
	/// @param part The part offered.
	/// @return The words.
	std::string captionOf(const affresco::Panel& part) {
		const affresco::json record = screen.describePart(part);
		const std::string pointer = record.is_object() ? record.value("pointer", std::string()) : std::string();
		if(pointer.empty()) return {};
		const auto known = reach.find(pointer);
		if(known != reach.end()) return known->second;
		return reach[pointer] = styleOffer(screen, part).options.caption;
	}

	/// Opens the chooser by a part.
	/// @param part The part picked.
	/// @param weak The state, which may be gone when the choice ends.
	void open(const affresco::Panel& part, const std::weak_ptr<State>& weak) {
		StyleOffer offer = styleOffer(screen, part);
		affresco::ChooseOptions options = offer.options;
		choosing =
		    window.choose(std::move(options), [weak, offer = std::move(offer)](const affresco::ChooseResult& chosen) {
			    const std::shared_ptr<State> alive = weak.lock();
			    if(!alive) return;
			    alive->choosing = 0;
			    const std::optional<affresco::Gesture> gesture = styleGesture(offer, chosen);
			    if(!gesture) {
				    if(!chosen.closed) alive->tell(offer.options.area, unchanged(offer), affresco::Gesture{}, weak);
				    return;
			    }
			    const affresco::SculptResult result = alive->screen.sculpt(*gesture);
			    if(result.outcome == affresco::SculptOutcome::Landed && result.revision > 0)
				    alive->revisions.push_back(result.revision);
			    alive->tell(offer.options.area, result, *gesture, weak);
		    });
	}

	/// Undoes its latest choice on Mod+Z, a revision of its own that keeps the later ones (Screen::revert()), unless
	/// the app took the chord (its own undo, a text field's) or a pick or a choice is open.
	/// @param event A key event, after the app heard it.
	void key(const affresco::KeyEvent& event) {
		if(event.key != affresco::Key::Z || event.action != affresco::Action::Press || revisions.empty()) return;
#ifdef __APPLE__
		const bool command = event.mods.super();
#else
		const bool command = event.mods.control();
#endif
		if(!command || event.mods.shift() || event.mods.alt() || window.keyTaken()) return;
		if(window.picking() || window.choosing()) return;
		const int revision = revisions.back();
		revisions.pop_back();
		std::string error;
		if(!screen.revert(revision, &error))
			choosing = window.choose({.area = window.root().bounds(),
			                          .options = {{.id = "ok", .label = "OK", .icon = {}, .note = {}}},
			                          .selected = 0,
			                          .chips = {},
			                          .caption = "Style can't undo that: " + error},
			                         [](const affresco::ChooseResult&) {});
	}

	/// Tells the person what became of a choice that didn't land, in a note by the part: why it was refused, or what
	/// the source can't take as written, which the person may hand to the app's assistant when it has one. An id is
	/// anyone's free text, so the request reads "the part picked" for each address, the parts going beside it.
	/// @param area The part's area.
	/// @param result What Screen::sculpt() gave; nothing shows for one that landed.
	/// @param gesture The gesture.
	/// @param weak The state, which may be gone when the note closes.
	void tell(affresco::Rect area, const affresco::SculptResult& result, const affresco::Gesture& gesture,
	          const std::weak_ptr<State>& weak) {
		if(result.outcome == affresco::SculptOutcome::Landed) return; // the person sees it on the screen
		const bool asking = result.outcome == affresco::SculptOutcome::Ask;
		const affresco::json& document = screen.versions().document();
		const auto actions = document.find("actions");
		const bool canAsk =
		    asking && actions != document.end() && actions->is_object() && actions->contains(assistantAction);
		affresco::ChooseOptions note{.area = area,
		                             .options = {},
		                             .selected = 0,
		                             .chips = {},
		                             .caption =
		                                 asking ? spokenAbout(result.request, gesture.addresses) : result.reason};
		if(canAsk) note.options.push_back({.id = "ask", .label = "Ask the assistant", .icon = {}, .note = {}});
		note.options.push_back({.id = "ok", .label = canAsk ? "Not now" : "OK", .icon = {}, .note = {}});
		affresco::json request{{"text", note.caption}, {"picks", result.picks}};
		choosing = window.choose(std::move(note),
		                         [weak, canAsk, request = std::move(request)](const affresco::ChooseResult& chosen) {
			                         const std::shared_ptr<State> alive = weak.lock();
			                         if(!alive) return;
			                         alive->choosing = 0;
			                         if(canAsk && !chosen.closed && chosen.option == 0)
				                         alive->screen.runAction(assistantAction, alive->window.root(), request.dump());
		                         });
	}
};

Style::Style(affresco::Screen& screen, affresco::Window& window) : state_(std::make_shared<State>(screen, window)) {
	state_->keys = window.onKey.connect([state = state_.get()](const affresco::KeyEvent& event) { state->key(event); });
}

Style::~Style() {
	state_->window.onKey.disconnect(state_->keys);
	state_->window.cancelPick(state_->picking);
	state_->window.cancelChoose(state_->choosing);
}

void Style::start() {
	State& state = *state_;
	state.reach.clear(); // the document may have changed since the last pick
	affresco::PickOptions options;
	options.hint = "Point at a part to style it";
	options.candidate = [weak = std::weak_ptr<State>(state_)](affresco::Panel* hit) -> affresco::Panel* {
		const std::shared_ptr<State> alive = weak.lock();
		return alive ? alive->candidate(hit) : nullptr;
	};
	options.caption = [weak = std::weak_ptr<State>(state_)](const affresco::Panel& part) {
		const std::shared_ptr<State> alive = weak.lock();
		return alive ? alive->captionOf(part) : std::string();
	};
	state.picking =
	    state.window.pick(std::move(options), [weak = std::weak_ptr<State>(state_)](affresco::Panel* picked) {
		    const std::shared_ptr<State> alive = weak.lock();
		    if(!alive) return;
		    alive->picking = 0;
		    if(picked != nullptr) alive->open(*picked, weak);
	    });
}

} // namespace host
