/// @file
/// host::Toolbox: Ask and Draw run the app's assistant's pointing and drawing actions, Lens points at a collection and
/// opens the lens chooser over it, Forms opens the form chooser, Style starts the host's Style tool.

#include "Toolbox.hpp"

#include "PersonFiles.hpp"

#include <memory>
#include <utility>
#include <vector>

namespace host {

namespace {

constexpr std::size_t maxToolboxFileBytes = 4096; ///< The most a toolbox file may hold.

} // namespace

std::filesystem::path toolboxFile(const std::filesystem::path& dataDirectory, std::string_view id,
                                  const std::filesystem::path& location) {
	if(dataDirectory.empty()) return {};
	try {
		return affresco::Screen::appDataDirectory(dataDirectory, id, location) / "toolbox.json";
	} catch(const affresco::ScreenError&) {
		return {}; // no folder can be this place's: nothing is kept
	}
}

bool saveToolboxPlace(const std::filesystem::path& file, affresco::Vec2 place) {
	if(file.empty()) return false;
	return writePersonFile(file, affresco::json{{"strip", {place.x, place.y}}}.dump(1, '\t') + "\n");
}

std::optional<affresco::Vec2> loadToolboxPlace(const std::filesystem::path& file) {
	if(file.empty()) return std::nullopt;
	std::error_code error;
	if(!std::filesystem::exists(file, error)) return std::nullopt;
	const std::optional<std::string> text = readPersonFile(file, maxToolboxFileBytes);
	if(!text) return std::nullopt;
	const affresco::json parsed = affresco::json::parse(*text, nullptr, false);
	const auto strip = parsed.is_object() ? parsed.find("strip") : parsed.end();
	if(strip == parsed.end() || !strip->is_array() || strip->size() != 2U || !(*strip)[0].is_number() ||
	   !(*strip)[1].is_number())
		return std::nullopt;
	const auto x = (*strip)[0].get<float>(), y = (*strip)[1].get<float>();
	if(!(x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f)) return std::nullopt; // NaN too
	return affresco::Vec2{x, y};
}

bool hasAction(affresco::Screen& screen, std::string_view action) {
	const affresco::json& document = screen.versions().document();
	const auto actions = document.find("actions");
	return actions != document.end() && actions->is_object() && actions->contains(action);
}

bool canAskAbout(affresco::Screen& screen) { return hasAction(screen, assistantPointAction); }

namespace {

/// A panel inside another, found by its address alone, so one that is gone is never read.
/// @param holder The panel to look in, itself included.
/// @param wanted The panel, which may be gone.
/// @return It, if it is the holder or inside it; nullptr otherwise.
[[nodiscard]] const affresco::Panel* inside(const affresco::Panel& holder, const affresco::Panel* wanted) {
	if(!wanted) return nullptr;
	std::vector<const affresco::Panel*> pending{&holder};
	while(!pending.empty()) {
		const affresco::Panel* at = pending.back();
		pending.pop_back();
		if(at == wanted) return at;
		for(const std::unique_ptr<affresco::Panel>& child : at->children()) pending.push_back(child.get());
	}
	return nullptr;
}

} // namespace

/// What a Toolbox holds, shared with the pick's callback so that one ending after it went is harmless.
struct Toolbox::State {
	affresco::Screen& screen;         ///< The app's screen.
	affresco::Window& window;         ///< The app's window.
	Lenses* lenses = nullptr;         ///< The app's lens chooser, or nullptr.
	Forms* forms = nullptr;           ///< The app's form chooser, or nullptr.
	Style* style = nullptr;           ///< The app's Style tool, or nullptr.
	affresco::Connection toggled = 0; ///< Listening for the strip opening.
	affresco::Connection changed = 0; ///< Listening for the tool.
	affresco::Connection moved = 0;   ///< Listening for the strip being dragged.
	std::filesystem::path file{};     ///< Where the strip's place is kept; empty for nowhere.
	/// The panel Lens's pick last offered a list for, never read through: it may be gone, so it is only compared.
	const affresco::Panel* pointed = nullptr;

	/// Offers Ask while the app has an assistant to ask, Draw while that assistant takes drawings, Lens while there
	/// is a chooser, Forms while the app has forms, and Style while it has the tool.
	void offer() const {
		window.setToolOffered(affresco::Tool::Ask, canAskAbout(screen));
		window.setToolOffered(affresco::Tool::Draw, hasAction(screen, assistantDrawAction));
		window.setToolOffered(affresco::Tool::Lens, lenses != nullptr);
		window.setToolOffered(affresco::Tool::Forms, forms != nullptr && forms->any());
		window.setToolOffered(affresco::Tool::Style, style != nullptr);
	}

	/// The collection a hit panel is inside, as the person sees it: the panel that shows it, or nullptr for none.
	/// @param hit The panel under the pointer.
	/// @return The collection's panel (the hit panel or an ancestor), else the hit panel when the collection is drawn
	/// in another instance's panel; nullptr for none.
	[[nodiscard]] affresco::Panel* collectionPanel(affresco::Panel* hit) const {
		if(!hit) return nullptr;
		const std::optional<affresco::format::Collection> collection = screen.collectionAt(*hit);
		if(!collection) return nullptr;
		for(affresco::Panel* panel = hit; panel; panel = panel->parent())
			if(panel == collection->panel) return panel;
		return hit;
	}

	/// Starts Lens's pick: the person points at a collection, and the lens chooser opens over it.
	/// @param weak The state, which may be gone when the pick asks or ends.
	void pickCollection(const std::weak_ptr<State>& weak) {
		affresco::PickOptions options;
		options.hint = "Point at a list to see it another way";
		options.none = "No list here";
		options.candidate = [weak](affresco::Panel* hit) -> affresco::Panel* {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive) return nullptr;
			alive->pointed = hit;
			return alive->collectionPanel(hit);
		};
		window.pick(std::move(options), [weak](affresco::Panel* picked) {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive || !picked || !alive->lenses) return;
			// The list the pointer was in, when that part is still inside the one picked: the panel picked may hold
			// other lists too
			const affresco::Panel* over = inside(*picked, std::exchange(alive->pointed, nullptr));
			if(!over || !alive->lenses->open(over)) alive->lenses->open(picked);
		});
	}
};

Toolbox::Toolbox(affresco::Screen& screen, affresco::Window& window, Lenses* lenses, Forms* forms, Style* style,
                 std::filesystem::path file)
    : state_(std::make_shared<State>(State{.screen = screen,
	                                       .window = window,
	                                       .lenses = lenses,
	                                       .forms = forms,
	                                       .style = style,
	                                       .file = std::move(file)})) {
	State& state = *state_;
	state.offer();
	if(const std::optional<affresco::Vec2> place = loadToolboxPlace(state.file)) window.setToolboxPlace(place);
	state.moved = window.onToolboxMoved.connect([&state](affresco::Vec2 place) {
		if(!state.file.empty() && !saveToolboxPlace(state.file, place))
			affresco::log(affresco::LogLevel::Warning,
			              "AffrescoUI host: could not keep where the tools were put in " + state.file.string());
	});
	state.toggled = window.onToolboxToggled.connect([&state](bool open) {
		if(open) state.offer(); // the document may have gained or lost its assistant or its forms since
	});
	state.changed = window.onToolChanged.connect([&state, weak = std::weak_ptr<State>(state_)](affresco::Tool tool) {
		if(tool == affresco::Tool::Ask) {
			// From the person's own press or key, as its "pick" step asks; it starts the pick the tool lasts for
			state.screen.runAction(assistantPointAction, state.window.root());
		} else if(tool == affresco::Tool::Draw) {
			// The same for a drawing: its "pick" step ("sketch") starts the drawing the tool lasts for
			state.screen.runAction(assistantDrawAction, state.window.root());
		} else if(tool == affresco::Tool::Forms) {
			if(state.forms) state.forms->open(); // the tool is Use again once this returns (Window::setTool())
		} else if(tool == affresco::Tool::Lens) {
			state.pickCollection(weak);
		} else if(tool == affresco::Tool::Style) {
			if(state.style) state.style->start();
		}
	});
}

Toolbox::~Toolbox() {
	State& state = *state_;
	state.window.onToolboxToggled.disconnect(state.toggled);
	state.window.onToolChanged.disconnect(state.changed);
	state.window.onToolboxMoved.disconnect(state.moved);
	state.window.setTool(affresco::Tool::Use); // nothing is left to point with
}

} // namespace host
