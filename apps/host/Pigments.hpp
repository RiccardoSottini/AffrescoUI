#pragma once

/// @file
/// The Toolbox's Pigments tool (Tool::Pigments): the person points at a part, and a chooser by it offers what it is
/// made of (None, the built-in materials, then the app's own) with its weight and, for glass, its frost; on the
/// window's background it turns the one light instead. One choice is one revision by the person (Screen::sculpt()),
/// in either notation, judged by the permission rules and undone as any other. The tool plans nothing itself and
/// never writes the document: the screen does.

#include <affresco/affresco.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace host {

/// The materials offered in every app, after None and before the app's own (the node key `material`).
inline constexpr std::array<std::string_view, 4> builtInMaterials{"glass", "paper", "metal", "matte"};

/// What the Pigments chooser offers for one part, and what its options and chips mean.
struct PigmentsOffer {
	affresco::ChooseOptions options{};       ///< The chooser: its area is the part's.
	std::string address{};                   ///< The part's address for the gesture ("#id" or a JSON Pointer).
	bool light = false;                      ///< The window's background: its one chip turns the light.
	affresco::json current{};                ///< The part's material as written: a name, `{use, ...}` or null.
	std::vector<affresco::json> materials{}; ///< Each option's material: null for None, else its name.
	std::vector<double> weights{};           ///< The Weight chip's masses, 0 for None.
	std::vector<double> frosts{};            ///< The Frost chip's blurs, when it is offered.
	std::vector<double> angles{};            ///< The Light chip's angles, on the background.
	std::size_t weightChip = 0;              ///< The Weight chip's place among the chips.
	std::optional<std::size_t> frostChip{};  ///< The Frost chip's place, when the part's material is glass.
	std::vector<std::size_t> shownChoices{}; ///< Each chip's choice when it opened.
};

/// What the Pigments chooser offers for a part.
/// @param screen The app's screen.
/// @param part The part (Screen::partOf()), or the window's root for the background.
/// @param lightAngle Where the window's light comes from now (Window::light()), for the Light chip.
/// @return The offer; its options' caption names the parts the choice reaches.
[[nodiscard]] PigmentsOffer pigmentsOffer(affresco::Screen& screen, const affresco::Panel& part, float lightAngle);

/// The gesture a choice in the Pigments chooser makes.
/// @param offer What was offered.
/// @param chosen What the person chose.
/// @return The gesture, or std::nullopt when it was closed or changes nothing.
[[nodiscard]] std::optional<affresco::Gesture> pigmentsGesture(const PigmentsOffer& offer,
                                                               const affresco::ChooseResult& chosen);

/// What a choice reaches, in words: "All 24 cards" for a repeat's node, "Only the filter menu" for a part alone.
/// @param name The part's name in words ("the card").
/// @param count How many parts the window shows from the same node.
/// @return The words.
[[nodiscard]] std::string pigmentsReach(const std::string& name, std::size_t count);

/// The Pigments tool in one app's window: started by the Toolbox when the person chooses it. Mod+Z undoes its latest
/// choice that landed, unless the app takes the chord.
class Pigments {
public:
	/// Holds the app, and listens for Mod+Z.
	/// @param screen The app's screen; must outlive this.
	/// @param window The app's window; must outlive this.
	Pigments(affresco::Screen& screen, affresco::Window& window);
	/// Stops listening, and cancels a pick or a chooser it has open.
	~Pigments();
	Pigments(const Pigments&) = delete;            ///< Its callbacks refer to it.
	Pigments& operator=(const Pigments&) = delete; ///< Its callbacks refer to it.

	/// Lets the person point at a part, then opens the chooser by it; the tool is Use again once the pick ends.
	void start();

private:
	struct State;
	std::shared_ptr<State> state_; ///< What it holds; the pick's and the chooser's callbacks hold it weakly.
};

} // namespace host
