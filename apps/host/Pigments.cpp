/// @file
/// host::Pigments (Pigments.hpp): the pick, the chooser it opens by the part picked, the gesture a choice makes, and
/// what a refused or asked one tells the person.

#include "Pigments.hpp"

#include "Sculpt.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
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

/// The Weight chip's choices: None leaves the material's own weight.
constexpr std::array<Named, 5> weightChoices{
    {{"None", 0.0}, {"Light", 0.5}, {"Normal", 1.0}, {"Heavy", 2.0}, {"Heaviest", 4.0}}};
/// The Frost chip's choices, for glass: how much what is behind blurs.
constexpr std::array<Named, 3> frostChoices{{{"Clear", 8.0}, {"Frosted", 20.0}, {"Heavy", 36.0}}};
/// The Frost chip's choice shown when the part's glass writes none: the middle one.
constexpr std::size_t unwrittenFrost = 1;
/// The Light chip's choices: where the light comes from, in degrees clockwise from the top.
constexpr std::array<Named, 5> lightChoices{
    {{"Top left", 315.0}, {"Top", 0.0}, {"Top right", 45.0}, {"Left", 270.0}, {"Right", 90.0}}};
constexpr double fullTurn = 360.0; ///< Degrees in a turn.

/// A number as a chip shows it and the document keeps it: an integer when it is one.
/// @param value The number.
/// @return It.
affresco::json numberJson(double value) {
	if(std::nearbyint(value) == value && std::abs(value) < 1e9) // NOLINT(*-magic-numbers): exact as an integer
		return static_cast<long long>(value);
	return value;
}

/// What a material name is called in the chooser: "glass" is "Glass".
/// @param name The name.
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

/// The name a material value uses: itself, or its `use`.
/// @param material A name, `{use, ...}` or null.
/// @return The name, or "" for none.
std::string nameOf(const affresco::json& material) {
	if(material.is_string()) return material.get<std::string>();
	if(material.is_object() && material.value("use", affresco::json()).is_string()) return material["use"];
	return {};
}

/// Whether a material is glass: glass itself, or an app's material made from it (its `base`).
/// @param document The document as built.
/// @param name The material's name.
/// @return true if so.
bool isGlass(const affresco::json& document, const std::string& name) {
	if(name == "glass") return true;
	const affresco::json materials = document.value("materials", affresco::json());
	const affresco::json own = materials.is_object() ? materials.value(name, affresco::json()) : affresco::json();
	return own.is_object() && own.value("base", std::string()) == "glass";
}

/// A chip of named numbers, with the one a value is marked (or the value itself added, when none is it).
/// @param role What it is known by.
/// @param label Its name.
/// @param names The choices.
/// @param value The value now, or null for none.
/// @param unwritten The choice marked when there is no value.
/// @param values Gets each choice's number.
/// @return The chip.
template <std::size_t N>
affresco::ChooseChip chipOf(std::string role, std::string label, const std::array<Named, N>& names,
                            const affresco::json& value, std::size_t unwritten, std::vector<double>& values) {
	affresco::ChooseChip chip{.role = std::move(role), .label = std::move(label), .choices = {}, .selected = unwritten};
	for(const Named& named : names) {
		chip.choices.emplace_back(named.label);
		values.push_back(named.value);
	}
	if(!value.is_number()) return chip;
	const double now = value.get<double>();
	const auto found = std::ranges::find(values, now);
	if(found != values.end() && (found != values.begin() || now != 0.0)) {
		chip.selected = static_cast<std::size_t>(found - values.begin());
		return chip;
	}
	chip.choices.push_back(numberJson(now).dump()); // the part's own value, kept when the chip isn't turned
	values.push_back(now);
	chip.selected = values.size() - 1U;
	return chip;
}

/// The Light chip's choice nearest an angle, around the circle.
/// @param angle Degrees clockwise from the top.
/// @return The choice's place.
std::size_t nearestLight(double angle) {
	std::size_t nearest = 0;
	double least = fullTurn;
	for(std::size_t i = 0; i < lightChoices.size(); ++i) {
		double apart = std::fmod(std::abs(angle - lightChoices[i].value), fullTurn);
		apart = std::min(apart, fullTurn - apart);
		if(apart < least) {
			least = apart;
			nearest = i;
		}
	}
	return nearest;
}

/// The chooser on the window's background: its one light.
/// @param area The window's area.
/// @param lightAngle Where the light comes from now.
/// @return The offer.
PigmentsOffer lightOffer(affresco::Rect area, float lightAngle) {
	PigmentsOffer offer;
	offer.light = true;
	offer.options.area = area;
	offer.options.options = {{.id = "light", .label = "Light", .icon = {}, .note = {}}};
	offer.options.caption = "Where the window's light comes from";
	offer.options.chips.push_back(
	    chipOf("light", "Light", lightChoices, affresco::json(), nearestLight(lightAngle), offer.angles));
	offer.shownChoices = {offer.options.chips.front().selected};
	return offer;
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

/// Offers None, the built-in materials and the app's own, and marks the part's current one (offered too when it is
/// neither, so that it stays).
/// @param offer The offer, its `current` set; gets its options, `materials` and the selected option.
/// @param document The document as built.
void offerMaterials(PigmentsOffer& offer, const affresco::json& document) {
	offer.options.options.push_back({.id = "none", .label = "None", .icon = {}, .note = {}});
	offer.materials.emplace_back();
	for(const std::string_view name : builtInMaterials) {
		offer.options.options.push_back(
		    {.id = std::string(name), .label = labelOf(std::string(name)), .icon = {}, .note = {}});
		offer.materials.emplace_back(name);
	}
	const affresco::json own = document.value("materials", affresco::json());
	if(own.is_object())
		for(const auto& [name, material] : own.items()) {
			if(std::ranges::find(builtInMaterials, name) != builtInMaterials.end()) continue;
			const std::string about = material.is_object() ? material.value("about", std::string()) : std::string();
			offer.options.options.push_back({.id = name, .label = labelOf(name), .icon = {}, .note = about});
			offer.materials.emplace_back(name);
		}
	const std::string current = nameOf(offer.current);
	const auto marked =
	    std::ranges::find(offer.materials, current.empty() ? affresco::json() : affresco::json(current));
	offer.options.selected = static_cast<std::size_t>(marked - offer.materials.begin());
	if(marked != offer.materials.end()) return;
	offer.options.options.push_back({.id = current, .label = labelOf(current), .icon = {}, .note = {}});
	offer.materials.emplace_back(current);
}

/// Offers the Weight chip and, for glass, the Frost chip, each at the part's current value.
/// @param offer The offer, its `current` set; gets its chips, their numbers and the choices they show.
/// @param document The document as built.
void offerChips(PigmentsOffer& offer, const affresco::json& document) {
	const affresco::json tuned = offer.current.is_object() ? offer.current : affresco::json::object();
	offer.options.chips.push_back(
	    chipOf("weight", "Weight", weightChoices, tuned.value("mass", affresco::json()), 0, offer.weights));
	if(isGlass(document, nameOf(offer.current))) {
		offer.frostChip = offer.options.chips.size();
		offer.options.chips.push_back(chipOf("frost", "Frost", frostChoices, tuned.value("blur", affresco::json()),
		                                     unwrittenFrost, offer.frosts));
	}
	for(const affresco::ChooseChip& chip : offer.options.chips) offer.shownChoices.push_back(chip.selected);
}

/// The material a choice of a named material makes, tuned by the chips: the part's other values stay when it keeps
/// its material; Frost is written once it is turned, or when the part writes it already.
/// @param offer The offer.
/// @param chosen What the person chose.
/// @param name The material chosen.
/// @return A name alone, or `{use, ...}` when anything is tuned.
affresco::json tunedMaterial(const PigmentsOffer& offer, const affresco::ChooseResult& chosen,
                             const std::string& name) {
	const bool same = nameOf(offer.current) == name;
	affresco::json tuned = same && offer.current.is_object() ? offer.current : affresco::json{{"use", name}};
	const double weight = offer.weights[std::min(chosen.chips[offer.weightChip], offer.weights.size() - 1U)];
	if(weight == 0.0) tuned.erase("mass");
	else tuned["mass"] = numberJson(weight);
	if(offer.frostChip && same) {
		const std::size_t frost = std::min(chosen.chips[*offer.frostChip], offer.frosts.size() - 1U);
		if(frost != offer.shownChoices[*offer.frostChip] || tuned.contains("blur"))
			tuned["blur"] = numberJson(offer.frosts[frost]);
	}
	return tuned.size() == 1 ? affresco::json(name) : std::move(tuned);
}

} // namespace

std::string pigmentsReach(const std::string& name, std::size_t count) {
	if(count <= 1) return "Only " + name;
	std::string many = name.starts_with("the ") ? name.substr(4) : name; // NOLINT(*-magic-numbers): "the "
	if(many.ends_with('s') || many.ends_with('x') || many.ends_with("ch") || many.ends_with("sh")) many += "e";
	return "All " + std::to_string(count) + " " + many + "s";
}

PigmentsOffer pigmentsOffer(affresco::Screen& screen, const affresco::Panel& part, float lightAngle) {
	const affresco::json record = screen.describePart(part);
	const std::string pointer =
	    record.is_object() && record.value("pointer", affresco::json()).is_string() ? record["pointer"] : "";
	const affresco::Rect area = part.screenBounds();
	if(pointer.empty() || pointer == "/root") return lightOffer(area, lightAngle);
	const affresco::json& document = screen.versions().document();
	const affresco::json node = document.value(affresco::json::json_pointer(pointer), affresco::json());
	PigmentsOffer offer;
	const std::string address = record.value("node", std::string());
	offer.address = address.starts_with('#') ? address : pointer;
	offer.current = node.is_object() ? node.value("material", affresco::json()) : affresco::json();
	offer.options.area = area;
	offerMaterials(offer, document);
	offerChips(offer, document);
	const auto repeat = record.find("repeat");
	const bool repeated = repeat != record.end() && repeat->is_array() && !repeat->empty();
	offer.options.caption =
	    pigmentsReach(spokenName(node), repeated ? builtFrom(screen, topOf(part), pointer) : std::size_t{1});
	return offer;
}

std::optional<affresco::Gesture> pigmentsGesture(const PigmentsOffer& offer, const affresco::ChooseResult& chosen) {
	if(chosen.closed || chosen.chips.size() != offer.shownChoices.size()) return std::nullopt;
	if(offer.light) {
		const std::size_t choice = chosen.chips.front();
		if(choice == offer.shownChoices.front() || choice >= offer.angles.size()) return std::nullopt;
		return affresco::Gesture{.kind = affresco::GestureKind::Light, .lightAngle = offer.angles[choice]};
	}
	if(chosen.option >= offer.materials.size()) return std::nullopt;
	const affresco::json& picked = offer.materials[chosen.option];
	affresco::json material = picked.is_string() ? tunedMaterial(offer, chosen, picked.get<std::string>()) : picked;
	if(material == offer.current) return std::nullopt;
	return affresco::Gesture{
	    .kind = affresco::GestureKind::Material, .addresses = {offer.address}, .material = std::move(material)};
}

/// What a Pigments tool holds, shared weakly with its pick's and chooser's callbacks.
struct Pigments::State {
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

	/// The part a hit panel offers: the nearest with an address, else the window's background.
	/// @param hit The panel under the pointer, or nullptr.
	/// @return The part.
	[[nodiscard]] affresco::Panel* candidate(affresco::Panel* hit) const {
		affresco::Panel* part = screen.partOf(hit);
		return part != nullptr ? part : &window.root();
	}

	/// What a choice on a part reaches, as the pick shows it beside the part.
	/// @param part The part offered.
	/// @return The words.
	std::string captionOf(const affresco::Panel& part) {
		const affresco::json record = screen.describePart(part);
		const std::string pointer = record.is_object() ? record.value("pointer", std::string()) : std::string();
		if(pointer.empty() || pointer == "/root") return "The light";
		const auto known = reach.find(pointer);
		if(known != reach.end()) return known->second;
		return reach[pointer] = pigmentsOffer(screen, part, window.light().angle).options.caption;
	}

	/// Opens the chooser by a part.
	/// @param part The part picked.
	/// @param weak The state, which may be gone when the choice ends.
	void open(const affresco::Panel& part, const std::weak_ptr<State>& weak) {
		PigmentsOffer offer = pigmentsOffer(screen, part, window.light().angle);
		affresco::ChooseOptions options = offer.options;
		choosing =
		    window.choose(std::move(options), [weak, offer = std::move(offer)](const affresco::ChooseResult& chosen) {
			    const std::shared_ptr<State> alive = weak.lock();
			    if(!alive) return;
			    alive->choosing = 0;
			    const std::optional<affresco::Gesture> gesture = pigmentsGesture(offer, chosen);
			    if(!gesture) return;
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
			                          .caption = "Pigments can't undo that: " + error},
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

Pigments::Pigments(affresco::Screen& screen, affresco::Window& window)
    : state_(std::make_shared<State>(screen, window)) {
	state_->keys = window.onKey.connect([state = state_.get()](const affresco::KeyEvent& event) { state->key(event); });
}

Pigments::~Pigments() {
	state_->window.onKey.disconnect(state_->keys);
	state_->window.cancelPick(state_->picking);
	state_->window.cancelChoose(state_->choosing);
}

void Pigments::start() {
	State& state = *state_;
	state.reach.clear(); // the document may have changed since the last pick
	affresco::PickOptions options;
	options.hint = "Point at a part to choose what it is made of";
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
