#pragma once

/// @file
/// The Toolbox's Style tool (Tool::Style): the person points at a part, and a chooser by it offers its chips:
/// Translucent (a backdrop blur under a see-through colour), Elevation (a shadow under it), for a part that can be
/// dragged Momentum (the spring it is carried on), then Corners, Opacity, for a part with text or children Padding,
/// for one with children Gap, and for one with text Text size (the screen's fonts) and Text colour (its colour
/// tokens). Apply makes what the chips turned; Reset takes the part's own style off. One choice is one revision by the
/// person (Screen::sculpt()), in either notation, judged by the permission rules and undone as any other. The tool
/// plans nothing itself and never writes the document: the screen does.

#include <affresco/affresco.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace host {

/// A chip that sets one of the format's keys of style on a part (`radius`, `padding`, `gap`, `opacity`, `font`,
/// `textColor`), and the value each of its choices gives the key.
struct StyleKeyChip {
	std::size_t chip = 0;                 ///< Its place among the chips.
	std::string key{};                    ///< The key.
	std::vector<affresco::json> values{}; ///< Each choice's value; null takes the key off.
};

/// What the Style chooser offers for one part, and what its chips' choices mean.
struct StyleOffer {
	affresco::ChooseOptions options{};         ///< The chooser: its area is the part's.
	std::string address{};                     ///< The part's address for the gesture ("#id" or a JSON Pointer).
	std::vector<affresco::json> backdrops{};   ///< The Translucent chip's backdrops, null for Off.
	std::vector<double> elevations{};          ///< The Elevation chip's elevations, 0 for None.
	std::vector<std::string> springs{};        ///< The Momentum chip's springs, "" for Off; none when not offered.
	std::optional<std::size_t> momentumChip{}; ///< The Momentum chip's place, when the part can be dragged.
	std::vector<StyleKeyChip> keyChips{};      ///< The chips of the other keys of style, after Momentum.
	std::vector<std::size_t> shownChoices{};   ///< Each chip's choice when it opened.
};

/// The place of the Reset option, after Apply: it takes off every key of style the part has of its own.
inline constexpr std::size_t resetOption = 1;

/// The place of the Translucent chip among the chips.
inline constexpr std::size_t translucentChip = 0;
/// The place of the Elevation chip among the chips.
inline constexpr std::size_t elevationChip = 1;

/// What the Style chooser offers for a part: each chip at the part's value now (a value of its own added as a choice,
/// so that it stays when the chip isn't turned).
/// @param screen The app's screen.
/// @param part The part (Screen::partOf()).
/// @return The offer; its options' caption names the parts the choice reaches.
[[nodiscard]] StyleOffer styleOffer(affresco::Screen& screen, const affresco::Panel& part);

/// The gesture a choice in the Style chooser makes: what each chip turned away from its shown choice changes.
/// @param offer What was offered.
/// @param chosen What the person chose.
/// @return The gesture (Reset's whatever the chips), or std::nullopt when it was closed, the part has no address or
/// no chip was turned.
[[nodiscard]] std::optional<affresco::Gesture> styleGesture(const StyleOffer& offer,
                                                            const affresco::ChooseResult& chosen);

/// What a choice reaches, in words: "All 24 cards" for a repeat's node, "Only the filter menu" for a part alone.
/// @param name The part's name in words ("the card"); one named in the plural already ("the cards") is kept.
/// @param count How many parts the window shows from the same node.
/// @return The words.
[[nodiscard]] std::string styleReach(const std::string& name, std::size_t count);

/// The Style tool in one app's window: started by the Toolbox when the person chooses it. Mod+Z undoes its latest
/// choice that landed, unless the app takes the chord.
class Style {
public:
	/// Holds the app, and listens for Mod+Z.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	Style(affresco::Screen& screen, affresco::Window& window);
	/// Stops listening, and cancels a pick or a chooser it has open.
	~Style();
	Style(const Style&) = delete;            ///< Its callbacks refer to it.
	Style& operator=(const Style&) = delete; ///< Its callbacks refer to it.

	/// Lets the person point at a part, then opens the chooser by it; the tool is Use again once the pick ends.
	void start();

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the pick's and the chooser's callbacks hold it weakly.
};

} // namespace host
