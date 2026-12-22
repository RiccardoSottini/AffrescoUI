/// @file
/// host::Toolbox: Ask and Draw run the app's assistant's pointing and drawing actions, Lens points at a collection and
/// opens the lens chooser over it, Forms opens the form chooser, Cut out points at a part and lifts it out into a
/// portal, Style starts the host's Style tool. Layers opens the layers panel; the tools that edit by place pause while
/// the layers show anything but main's head.

#include "Toolbox.hpp"

#include <utility>

namespace host {

bool hasAction(affresco::Screen& screen, std::string_view action) {
	const affresco::json& document = screen.versions().document();
	const auto actions = document.find("actions");
	return actions != document.end() && actions->is_object() && actions->contains(action);
}

bool canAskAbout(affresco::Screen& screen) { return hasAction(screen, assistantPointAction); }

/// What a Toolbox holds, shared with the pick's callback so that one ending after it went is harmless.
struct Toolbox::State {
	affresco::Screen& screen;         ///< The app's screen.
	affresco::Window& window;         ///< The app's window.
	Lenses* lenses = nullptr;         ///< The app's lens chooser, or nullptr.
	Forms* forms = nullptr;           ///< The app's form chooser, or nullptr.
	Portals* portals = nullptr;       ///< The app's portals, or nullptr.
	Style* style = nullptr;           ///< The app's Style tool, or nullptr.
	Layers* layers = nullptr;         ///< The app's layers, or nullptr.
	affresco::Connection viewed = 0;  ///< Listening for the layers' view.
	affresco::Connection toggled = 0; ///< Listening for the strip opening.
	affresco::Connection changed = 0; ///< Listening for the tool.

	/// Offers Ask while the app has an assistant to ask, Draw while that assistant takes drawings, Lens while there
	/// is a chooser, Forms while the app has forms, Cut out while it has portals, Style while it has the tool, and
	/// Layers while it has layers; Sculpt, Wire, Cut out, Ask, Draw and Style pause while the layers show anything but
	/// main's head.
	void offer() const {
		window.setToolOffered(affresco::Tool::Ask, canAskAbout(screen));
		window.setToolOffered(affresco::Tool::Draw, hasAction(screen, assistantDrawAction));
		window.setToolOffered(affresco::Tool::Lens, lenses != nullptr);
		window.setToolOffered(affresco::Tool::Forms, forms != nullptr && forms->any());
		window.setToolOffered(affresco::Tool::Cut, portals != nullptr);
		window.setToolOffered(affresco::Tool::Style, style != nullptr);
		window.setToolOffered(affresco::Tool::Layers, layers != nullptr);
		if(!layers) return;
		const bool paused = !layers->atHead(); // they work from the drawn tree, which isn't main's then
		window.setToolOffered(affresco::Tool::Sculpt, !paused);
		window.setToolOffered(affresco::Tool::Wire, !paused);
		if(paused) window.setToolOffered(affresco::Tool::Cut, false);
		if(paused) window.setToolOffered(affresco::Tool::Ask, false);
		if(paused) window.setToolOffered(affresco::Tool::Draw, false);
		if(paused) window.setToolOffered(affresco::Tool::Style, false);
	}

	/// The collection a hit panel shows or is inside: the panel that shows it, or nullptr for none.
	/// @param hit The panel under the pointer.
	/// @return The collection's panel, or nullptr.
	[[nodiscard]] affresco::Panel* collectionPanel(affresco::Panel* hit) const {
		for(affresco::Panel* panel = hit; panel; panel = panel->parent()) {
			const std::optional<affresco::format::Collection> collection = screen.collectionAt(*panel);
			if(!collection) return nullptr;
			if(collection->panel == panel) return panel;
		}
		return nullptr;
	}

	/// Starts Lens's pick: the person points at a collection, and the lens chooser opens over it.
	/// @param weak The state, which may be gone when the pick asks or ends.
	void pickCollection(const std::weak_ptr<State>& weak) {
		affresco::PickOptions options;
		options.hint = "Point at a list to see it another way";
		options.candidate = [weak](affresco::Panel* hit) {
			const std::shared_ptr<State> alive = weak.lock();
			return alive ? alive->collectionPanel(hit) : nullptr;
		};
		window.pick(std::move(options), [weak](affresco::Panel* picked) {
			const std::shared_ptr<State> alive = weak.lock();
			if(alive && picked && alive->lenses) alive->lenses->open(picked);
		});
	}

	/// Starts Cut out's pick: the person points at a part, and it opens in a portal.
	/// @param weak The state, which may be gone when the pick asks or ends.
	void pickPart(const std::weak_ptr<State>& weak) {
		affresco::PickOptions options;
		options.hint = "Point at a part to cut it out";
		options.candidate = [weak](affresco::Panel* hit) -> affresco::Panel* {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive) return nullptr;
			const std::optional<affresco::format::PortalPart> part = alive->screen.portalPartAt(hit);
			return part ? part->panel : nullptr;
		};
		window.pick(std::move(options), [weak](affresco::Panel* picked) {
			const std::shared_ptr<State> alive = weak.lock();
			if(!alive || !picked || !alive->portals) return;
			// The candidate is a part already: its own part is itself
			if(const std::optional<affresco::format::PortalPart> part = alive->screen.portalPartAt(picked))
				alive->portals->cut(*part);
		});
	}
};

Toolbox::Toolbox(affresco::Screen& screen, affresco::Window& window, Lenses* lenses, Forms* forms, Portals* portals,
                 Style* style, Layers* layers)
    : state_(std::make_shared<State>(State{.screen = screen,
	                                       .window = window,
	                                       .lenses = lenses,
	                                       .forms = forms,
	                                       .portals = portals,
	                                       .style = style,
	                                       .layers = layers})) {
	State& state = *state_;
	state.offer();
	state.toggled = window.onToolboxToggled.connect([&state](bool open) {
		if(open) state.offer(); // the document may have gained or lost its assistant or its forms since
	});
	if(layers) state.viewed = layers->onViewChanged.connect([&state] { state.offer(); });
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
		} else if(tool == affresco::Tool::Cut) {
			state.pickPart(weak);
		} else if(tool == affresco::Tool::Style) {
			if(state.style) state.style->start();
		} else if(tool == affresco::Tool::Layers && state.layers) {
			state.layers->open(); // the tool is Use again once this returns, as Forms
		}
	});
}

Toolbox::~Toolbox() {
	State& state = *state_;
	state.window.onToolboxToggled.disconnect(state.toggled);
	state.window.onToolChanged.disconnect(state.changed);
	if(state.layers) state.layers->onViewChanged.disconnect(state.viewed);
	state.window.setTool(affresco::Tool::Use); // nothing is left to point with
}

} // namespace host
