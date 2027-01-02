/// @file
/// html::PageReader: a window read as a page.

#include "affresco/html/PageReader.hpp"

#include "affresco/render/Panel.hpp"
#include "affresco/render/Window.hpp"

#include "Headless.hpp"

#include "Builder.hpp"
#include "Css.hpp"

#include <algorithm>
#include <utility>

namespace affresco::html {

namespace {

/// Whether a panel is in a tree.
/// @param within The tree's root.
/// @param panel The panel, which may be gone: only its address is compared.
/// @return true if it is.
bool holds(const Panel& within, const Panel* panel) { // NOLINT(misc-no-recursion): the panel tree
	return &within == panel ||
	       std::ranges::any_of(within.children(), [panel](const auto& child) { return holds(*child, panel); });
}

/// Whether a panel drawn over the window belongs in the page: menus, dialogs, the window's own questions. What marks
/// a place (the focus ring, which the page has its own of) holds nothing and isn't an overlay.
/// @param panel The panel.
/// @return true if it does.
bool belongs(const Panel& panel) { return panel.isVisible() && (panel.isOverlay() || !panel.children().empty()); }

} // namespace

/// What a reader keeps.
struct PageReader::State {
	Window& window; ///< The window.
	Ids ids;        ///< The ids given.
};

PageReader::PageReader(Window& window) : state_(std::make_unique<State>(State{.window = window, .ids = {}})) {}

PageReader::~PageReader() = default;

Page PageReader::read(bool characters) {
	Window& window = state_->window;
	Ids& ids = state_->ids;
	ids.characters = characters;
	const detail::Frame frame = detail::takeFrame(window);
	Page page;
	Builder builder(window, ids, page);
	page.root = {.id = builder.id({}, {}), .tag = Tag::Division};
	page.root.attributes.set(Attribute::Part, "window");
	page.root.styles.set(Style::Width, css::px(static_cast<float>(frame.width)));
	page.root.styles.set(Style::Height, css::px(static_cast<float>(frame.height)));
	if(const Font* font = window.defaultFont()) builder.setFont(page.root, *font);
	const auto add = [&](const Panel& panel) {
		Element element = builder.panel(panel, false);
		Builder::placeAt(element, panel.frame());
		page.root.children.push_back(std::move(element));
	};
	add(frame.root);
	for(const Panel* overlay : frame.overlays)
		if(belongs(*overlay)) add(*overlay);
	page.focus = builder.idOf(window.focusedPanel());
	ids.targets = builder.finish();
	// Parts that left keep their ids for a while, as a list scrolled back does; not for ever
	constexpr std::size_t spare = 10000;
	if(ids.given.size() > 2 * ids.targets.size() + spare)
		std::erase_if(ids.given, [&](const auto& given) { return !ids.targets.contains(given.second); });
	return page;
}

Target PageReader::target(std::uint64_t id) const {
	const auto found = state_->ids.targets.find(id);
	if(found == state_->ids.targets.end() || !found->second.panel) return {};
	const detail::Frame frame = detail::takeFrame(state_->window);
	const Panel* panel = found->second.panel;
	const bool there = holds(frame.root, panel) || std::ranges::any_of(frame.overlays, [panel](const Panel* overlay) {
		                   return holds(*overlay, panel);
	                   });
	return there ? found->second : Target{};
}

} // namespace affresco::html
