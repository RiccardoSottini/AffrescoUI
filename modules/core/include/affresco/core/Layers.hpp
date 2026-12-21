#pragma once

/// @file
/// An app's layers (VersionControl::layers()): its history seen as a stack the person can hide, fade or explode, and
/// what a view of it is (LayerView) and gives (LayerComposition). A layer is a view over the history, never new
/// storage: a group of commits on main by author, an installed feature, or an open proposal. Nothing on disk or on
/// the wire changes for it, and only the person's own input changes a view.

#include "affresco/core/Json.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {

/// The key of the base layer (LayerKind::Base): the document as loaded, revision 0.
inline constexpr std::string_view baseLayerKey = "revision:0";
/// What starts the key of the person's gestures layer (LayerKind::Gestures), followed by the person's author name.
inline constexpr std::string_view gesturesLayerPrefix = "gestures:";
/// What starts the key of a feature's layer (LayerKind::Feature), followed by the feature's name.
inline constexpr std::string_view featureLayerPrefix = "feature:";
/// What starts the key of an open proposal's layer (LayerKind::Proposal), followed by the proposal's id.
inline constexpr std::string_view proposalLayerPrefix = "proposal:";

/// What a layer is made of (LayerInfo::kind).
enum class LayerKind : std::uint8_t {
	Base,     ///< The document as loaded: revision 0, never hideable.
	Gestures, ///< The person's gesture commits (Sculpt's and Wire's).
	Person,   ///< The person's other commits: edits, restores, undos, the app's own commit steps.
	Author,   ///< Another author's commits on main ("agent", "studio", "plugin:<name>", ...), merges counted as their
	          ///< proposal's author's.
	Feature,  ///< An installed feature, composed in: hidden as a view, its live state kept aside.
	Proposal  ///< An open proposal, not on main: shown on top or not, never landed by its eye.
};

/// One layer of an app's history (VersionControl::layers()).
struct LayerInfo {
	/// What names it in a LayerView: baseLayerKey, the author (for LayerKind::Person and LayerKind::Author),
	/// gesturesLayerPrefix and the person's name, featureLayerPrefix and the feature's name, or proposalLayerPrefix
	/// and the proposal's id.
	std::string key{};
	std::string label{};                ///< What the person reads: "Agent changes", "Your tweaks", "<title> (pending)".
	LayerKind kind = LayerKind::Author; ///< What it is made of.
	std::size_t commits = 0;            ///< Its commits: on main, or on the proposal's branch; 0 for a feature.
	std::size_t runs = 0;               ///< Its runs on main: commits of it with no other layer's between them.
	bool hideable = true;               ///< Whether a view can hide it; not the base, nor a run that changed a model.
	std::string why{};                  ///< Why it can't be hidden ("it changed the data model 'cards'").
	int proposal = 0;                   ///< The proposal's id, for LayerKind::Proposal; else 0.
	std::string newest{};               ///< When its newest commit was made (UTC, ISO 8601); empty for none.
};

/// A layer fading in or out (LayerView::fade): a preview the person drags, which settles on or off when let go.
struct LayerFade {
	std::string key{};     ///< The layer (LayerInfo::key).
	float progress = 1.0f; ///< 0 without the layer to 1 with it.

	/// Compares two fades, member by member.
	/// @return true if they are the same.
	[[nodiscard]] bool operator==(const LayerFade&) const = default;
};

/// What the person sees of an app's layers: which landed layers are hidden and which pending ones are shown. The
/// empty view is main's head, as it is without layers, and costs nothing.
struct LayerView {
	std::vector<std::string> hidden{}; ///< The keys of the layers taken out (LayerInfo::key).
	std::vector<int> shown{};          ///< The open proposals shown on top, by id, in stack order (lowest first).
	/// The layer being faded, if any: read by the screen only, never by VersionControl::composeLayers().
	std::optional<LayerFade> fade{};

	/// Whether it is main's head: nothing hidden, nothing shown, nothing fading.
	/// @return true if it is.
	[[nodiscard]] bool empty() const noexcept { return hidden.empty() && shown.empty() && !fade; }
	/// Compares two views, member by member.
	/// @return true if they are the same.
	[[nodiscard]] bool operator==(const LayerView&) const = default;
};

/// A part two layers both changed, kept as the later layers left it (LayerComposition::overlaps).
struct LayerOverlap {
	std::string path{};                ///< Where, in the composed document (a JSON Pointer).
	std::string address{};             ///< The part there, by its node's id ("#card") where it has one; else empty.
	std::vector<std::string> layers{}; ///< The later layers whose value was kept there (LayerInfo::key).
};

/// The document a view gives (VersionControl::composeLayers()): main's head without the hidden layers' runs and with
/// the shown proposals on top, computed without committing or touching the live state.
struct LayerComposition {
	json document = nullptr;                  ///< The document; null when error says why there is none.
	std::vector<LayerOverlap> overlaps{};     ///< The parts kept as later layers left them, in document order.
	std::vector<std::string> hiddenCommits{}; ///< The ids of the commits on main taken out, oldest first.
	std::optional<std::string> error{};       ///< Why the view can't be composed; std::nullopt when it was.
};

/// The most pictures Screen::drawLayerPictures() draws: the base and the 7 upper layers shown.
inline constexpr std::size_t maxLayerPictures = 8;
/// The widest and tallest a layer's picture is, in pixels: a larger one is drawn at scale 1, then downscaled.
inline constexpr int maxLayerPictureSide = 2048;

/// A picture of one layer (Screen::drawLayerPictures()): what it adds to the pictures below it, for a plane of the
/// exploded view.
struct LayerPicture {
	std::string key{}; ///< The layer (LayerInfo::key).
	std::string png{}; ///< RGBA PNG bytes: the pixels the layer changed, the rest clear; every pixel for the base.
	int width = 0;     ///< In pixels, at most maxLayerPictureSide.
	int height = 0;    ///< In pixels, at most maxLayerPictureSide.
	/// The layers above key folded into this picture, past maxLayerPictures ("and 3 more"); 0 for the others.
	std::size_t more = 0;
};

} // namespace affresco
