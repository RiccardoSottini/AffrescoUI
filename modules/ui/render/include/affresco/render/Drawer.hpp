#pragma once

/// @file
/// Drawer: the "More" button that ends a container whose children are tucked away (Panel::setTucked()), and the
/// menu of them it opens.

#include "affresco/core/Signal.hpp"
#include "affresco/render/Label.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace affresco {

struct ChooseResult;

/// The "More" button that ends a row, a column or a grid with tucked children: an icon (`ellipsis`, Lucide's three
/// dots) and "More", placed after the children in place, and shown only while a child is tucked. A click (or an
/// assistive technology's press) opens a menu of the tucked children (Window::choose()), each by its name (itemName()),
/// and choosing one tells onChosen, which runs that child's click.
///
/// Open (setOpen(), every drawer of a window at once with openDrawers()), it also places the tucked children after
/// itself, drawn faintly (Panel::isGhosted()), where a person can see them and bring them back: their boxes are
/// their bounds() after the layout, in items()' order.
///
/// A container takes it as any child; its layout (Stack, Grid) places it last whatever its place among the
/// children, so a builder may put it first, among the children it creates itself. Main thread only.
class Drawer : public Label {
public:
	/// A closed drawer: "More", with its icon, the role "button".
	Drawer();
	/// Ends the menu it opened, if any, without telling onChosen.
	~Drawer() override;

	Drawer(const Drawer&) = delete;
	Drawer& operator=(const Drawer&) = delete;
	Drawer(Drawer&&) = delete;
	Drawer& operator=(Drawer&&) = delete;

	/// Opens the drawer, or closes it: open, its container places the tucked children after it, ghosted.
	/// @param open true to open it.
	void setOpen(bool open);
	/// The flag set by setOpen().
	[[nodiscard]] bool isOpen() const noexcept { return open_; }

	/// The children of its container tucked away, in their order: what its menu offers and, open, what it shows.
	/// @return Them; empty without a container.
	[[nodiscard]] std::vector<Panel*> items() const;

	/// Opens the menu of the tucked children under the button, as a click does.
	/// @return Whether it opened: there is a tucked child, a window, and no other choice, pick or question.
	bool openMenu();
	/// Whether its menu is open.
	[[nodiscard]] bool menuOpen() const noexcept { return choice_ != 0; }

	/// A tucked child chosen from the menu: still a tucked child of its container when this is told.
	Signal<Panel&> onChosen;

	/// What a menu names a part by: its accessible label, its own text, its tooltip (a title), the first text or
	/// the first icon inside it, in that order.
	/// @param item The part.
	/// @return The name; empty when it has none.
	[[nodiscard]] static std::string itemName(const Panel& item);

	/// The children a container places, in order: those visible, not overlays and not tucked, then its drawer
	/// while one is tucked, then, while the drawer is open, the tucked ones (ghosted). Marks each tucked child and
	/// the drawer as placed or left out, which isShown() follows. With no drawer and nothing tucked it only lists.
	/// @param container The container.
	/// @param result Set to the children placed.
	static void placeChildren(Panel& container, std::vector<Panel*>& result);

protected:
	/// Opens the menu on a click that ends on it.
	/// @param event The event.
	void mouseButtonEvent(const MouseButtonEvent& event) override;

private:
	/// Tells onChosen the part the menu chose, if it is still tucked here.
	/// @param result What the menu answered.
	void chose(const ChooseResult& result);
	/// Marks the tucked children and the drawer as placed or left out, and adds those placed to the list.
	/// @param container Their container.
	/// @param drawer Its drawer, or nullptr.
	/// @param result The children placed so far; gets the drawer and the ghosted children.
	static void stow(Panel& container, Drawer* drawer, std::vector<Panel*>& result);
	/// Sets how a child is stowed; one that changes is laid out again in this pass, so whether it is shown follows.
	/// @param container Its container, being laid out.
	/// @param part The tucked child, or the drawer.
	/// @param stowage How it is stowed now.
	static void restow(Panel& container, Panel& part, Stowage stowage) noexcept;
	/// Takes the font and the text colour of the first text among the parts placed before it, so it reads as one of
	/// them.
	/// @param placed The children placed before it.
	void adoptLook(const std::vector<Panel*>& placed);

	bool open_ = false;           ///< See isOpen().
	bool pressed_ = false;        ///< A press began on it.
	std::uint64_t choice_ = 0;    ///< The menu open (Window::choose()), or 0.
	std::vector<Panel*> offered_; ///< The parts the open menu offers, in its order.
};

/// Opens or closes every Drawer under a panel: what a window's tool does (open in Sculpt).
/// @param root Where to look; a whole window's root, usually.
/// @param open true to open them.
void openDrawers(Panel& root, bool open);

} // namespace affresco
