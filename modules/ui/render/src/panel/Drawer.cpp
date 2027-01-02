/// @file
/// Drawer: the "More" button that ends a container with tucked children, the menu it opens, and the placement of
/// tucked children that Stack and Grid share (Drawer::placeChildren()).

#include "affresco/render/Drawer.hpp"

#include "affresco/render/Window.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace affresco {

namespace {

/// The most levels firstInside() and firstLabel() look down a part for a text, an icon or a label.
constexpr int deepestLook = 8;

/// The first text or icon inside a part, depth first.
/// @param panel Where to look.
/// @param icon true for an icon's name, false for a text.
/// @param depth Levels left to look down.
/// @return It, or empty.
std::string firstInside(const Panel& panel, bool icon, int depth) {
	if(const auto* label = dynamic_cast<const Label*>(&panel)) {
		std::string found = icon ? label->icon() : label->text();
		if(!found.empty()) return found;
	}
	if(depth == 0) return {};
	for(const auto& child : panel.children())
		if(child->isVisible() && !child->isOverlay())
			if(std::string found = firstInside(*child, icon, depth - 1); !found.empty()) return found;
	return {};
}

/// The first label with text inside a part, depth first.
/// @param panel Where to look.
/// @param depth Levels left to look down.
/// @return It, or nullptr.
const Label* firstLabel(const Panel& panel, int depth) {
	if(const auto* label = dynamic_cast<const Label*>(&panel); label && !label->text().empty()) return label;
	if(depth == 0) return nullptr;
	for(const auto& child : panel.children())
		if(child->isVisible() && !child->isOverlay())
			if(const Label* found = firstLabel(*child, depth - 1)) return found;
	return nullptr;
}

} // namespace

Drawer::Drawer() {
	drawer_ = true;
	setIcon("ellipsis"); // Lucide's name for "more-horizontal"
	setText("More");
	setFitToText(true);
	setPadding(6.0f);
	setAccessibleRole("button");
	setAccessibleLabel("More");
	setCursor(Cursor::Hand);
}

Drawer::~Drawer() {
	if(choice_ != 0 && window()) window()->cancelChoose(choice_);
}

void Drawer::setOpen(bool open) {
	if(open_ == open) return;
	open_ = open;
	if(Panel* container = parent()) container->invalidate(); // it places the tucked children again
}

std::vector<Panel*> Drawer::items() const {
	std::vector<Panel*> result;
	if(const Panel* container = parent())
		for(const auto& child : container->children())
			if(child->isTucked() && child->isVisible() && !child->isOverlay()) result.push_back(child.get());
	return result;
}

std::string Drawer::itemName(const Panel& item) {
	if(!item.accessibleLabel().empty()) return item.accessibleLabel();
	if(const auto* label = dynamic_cast<const Label*>(&item); label && !label->text().empty()) return label->text();
	if(!item.tooltip().empty()) return item.tooltip();
	if(std::string text = firstInside(item, false, deepestLook); !text.empty()) return text;
	return firstInside(item, true, deepestLook);
}

bool Drawer::openMenu() {
	Window* host = window();
	const std::vector<Panel*> offered = items();
	if(!host || offered.empty() || choice_ != 0) return false;
	ChooseOptions options;
	options.area = screenBounds();
	options.options.reserve(offered.size());
	for(std::size_t i = 0; i < offered.size(); ++i) {
		std::string name = itemName(*offered[i]);
		if(name.empty()) name = "Item " + std::to_string(i + 1U);
		options.options.push_back({std::to_string(i), std::move(name), firstInside(*offered[i], true, deepestLook)});
	}
	offered_ = offered;
	choice_ = host->choose(std::move(options), [this](const ChooseResult& result) { chose(result); });
	return choice_ != 0;
}

void Drawer::chose(const ChooseResult& result) {
	choice_ = 0;
	const std::vector<Panel*> offered = std::exchange(offered_, {});
	if(result.closed || result.option >= offered.size()) return;
	// Only a part still tucked here: the menu stayed open while the app went on changing
	const std::vector<Panel*> now = items();
	Panel* chosen = offered[result.option];
	if(std::ranges::find(now, chosen) != now.end()) onChosen(*chosen);
}

void Drawer::mouseButtonEvent(const MouseButtonEvent& event) {
	Label::mouseButtonEvent(event);
	if(event.button != MouseButton::Left) return;
	if(event.action == Action::Press) {
		pressed_ = true;
		return;
	}
	const bool inside = bounds().contains(event.position);
	if(std::exchange(pressed_, false) && inside) openMenu();
}

void Drawer::placeChildren(Panel& container, std::vector<Panel*>& result) {
	result.clear();
	Drawer* drawer = nullptr;
	bool tucked = false;
	for(const auto& child : container.children()) {
		if(!child->isVisible() || child->isOverlay()) continue;
		if(child->drawer_) drawer = dynamic_cast<Drawer*>(child.get()); // only a Drawer sets drawer_
		else if(child->tucked_) tucked = true;
		else result.push_back(child.get());
	}
	if(drawer || tucked) stow(container, drawer, result);
}

void Drawer::stow(Panel& container, Drawer* drawer, std::vector<Panel*>& result) {
	bool tucked = false;
	const bool open = drawer && drawer->open_;
	for(const auto& child : container.children())
		if(child->tucked_ && child->isVisible() && !child->isOverlay()) {
			tucked = true;
			restow(container, *child, open ? Stowage::Ghosted : Stowage::Stowed);
		}
	if(drawer) {
		restow(container, *drawer, tucked ? Stowage::InPlace : Stowage::Stowed);
		if(tucked) {
			drawer->adoptLook(result);
			result.push_back(drawer);
		}
	}
	if(open)
		for(const auto& child : container.children())
			if(child->stowage_ == Stowage::Ghosted && child->tucked_) result.push_back(child.get());
}

// Its own layout, skipped when nothing about it changed, is what tells whether it is shown (Panel::clipFrame())
void Drawer::restow(Panel& container, Panel& part, Stowage stowage) noexcept {
	if(part.stowage_ == stowage) return;
	part.stowage_ = stowage;
	part.layoutDirty_ = true;
	container.list(part);
}

// Its setters change nothing once it matches, so the layout pass that calls this settles
void Drawer::adoptLook(const std::vector<Panel*>& placed) {
	for(const Panel* part : placed)
		if(const Label* text = firstLabel(*part, deepestLook)) {
			if(ownFont() != text->ownFont()) setFont(text->ownFont()); // it invalidates even when the same
			setTextColor(text->textColor());
			return;
		}
}

void openDrawers(Panel& root, bool open) {
	std::vector<Panel*> pending{&root};
	while(!pending.empty()) {
		Panel* panel = pending.back();
		pending.pop_back();
		if(auto* drawer = dynamic_cast<Drawer*>(panel)) drawer->setOpen(open);
		for(const auto& child : panel->children()) pending.push_back(child.get());
	}
}

} // namespace affresco
