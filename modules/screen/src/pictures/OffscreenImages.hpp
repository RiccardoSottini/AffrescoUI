#pragma once

/// @file
/// @brief detail::OffscreenImages: pictures of a screen, drawn offscreen by its window.

#include "affresco/core/ScreenImages.hpp"
#include "affresco/core/VersionControl.hpp"
#include "affresco/format/Runtime.hpp"

#include "pictures/Inspector.hpp"
#include "Png.hpp"

#include <functional>

namespace affresco::detail {

/// @brief Draws a screen offscreen, the way the rendering check does (Window::saveScreenshot at a fixed scale), and
/// encodes it as a PNG.
///
/// To draw a proposal it previews it, draws, and puts back the preview that was shown before (or none), all within
/// one call on the main thread: no frame is presented in between, so the window never shows it. The tasks main had
/// deferred run first, on main; then, until the screen is put back, the runtime's handlers are suspended
/// (Runtime::setHandlersSuspended), so the proposal's onShow, onHide and watch steps, and main's when it comes back,
/// never run: a picture changes nothing the person sees or what runs next.
/// Main thread only.
class OffscreenImages final : public ScreenImages {
public:
	/// @brief Draws a screen.
	/// @param versions Its document; must outlive this object.
	/// @param runtime Its panels and window; must outlive this object.
	OffscreenImages(VersionControl& versions, format::Runtime& runtime)
	    : versions_(versions), runtime_(runtime), inspector_(versions, runtime) {}

	/// @copydoc affresco::ScreenImages::render
	[[nodiscard]] std::optional<std::string> render(const ImageRequest& request, Image& image) override;
	/// @copydoc affresco::ScreenImages::rendering
	[[nodiscard]] bool rendering() const noexcept override { return rendering_; }
	/// @copydoc affresco::ScreenImages::evidence
	[[nodiscard]] std::optional<std::string> evidence(int proposal, int scale, Evidence& evidence) override;
	/// @brief Turns the inspector on or off (a picture drawn for a peer never shows it).
	/// @param on true to show it.
	/// @return An error (no window yet), or std::nullopt.
	[[nodiscard]] std::optional<std::string> inspect(bool on) override { return inspector_.setOn(on); }
	/// @brief Draws what the window shows now, offscreen, as pixels: nothing is presented, so the person sees no
	/// flicker (a run's evidence, before and after it).
	/// @param scale Pixels per window unit, 1 to ScreenImages::maxScale.
	/// @param pixels Receives the picture.
	/// @return An error (no window yet, a picture being drawn, drawing failed), or std::nullopt.
	[[nodiscard]] std::optional<std::string> drawShown(int scale, RgbImage& pixels);
	/// @brief The inspector, for the host's own controls and tests.
	[[nodiscard]] Inspector& inspector() noexcept { return inspector_; }

	/// @brief Plays the screen's scenarios on a document (JSON text): `[{"name", "passed", "message"}]`.
	using ScenarioCheck = std::function<json(const std::string& document)>;
	/// @brief Sets how evidence plays the screen's scenarios; without one, evidence has none.
	/// @param check The check, or an empty function.
	void setScenarioCheck(ScenarioCheck check) { scenarioCheck_ = std::move(check); }

private:
	/// @brief Puts back what the person sees, whatever happens while a picture is drawn.
	class PutBack;

	/// @brief Previews a proposal, or ends the preview.
	/// @param proposal The proposal, or std::nullopt for main.
	/// @return An error, or std::nullopt.
	std::optional<std::string> show(std::optional<int> proposal);
	/// @brief Draws what the window shows now.
	/// @param scale Pixels per window unit.
	/// @param image Receives the picture.
	/// @return An error, or std::nullopt.
	std::optional<std::string> draw(int scale, Image& image) const;
	/// @brief Draws what the window shows now, as pixels.
	/// @param scale Pixels per window unit.
	/// @param pixels Receives the picture.
	/// @return An error, or std::nullopt.
	std::optional<std::string> drawPixels(int scale, RgbImage& pixels) const;
	/// @brief Main and a proposal, drawn one after the other (drawBoth()).
	struct Comparison {
		RgbImage before;      ///< Main.
		RgbImage after;       ///< The proposal.
		json main;            ///< Main's document.
		std::string document; ///< The proposal's document, as JSON text.
	};
	/// @brief Draws main and a proposal, one after the other, and puts back what the person sees.
	/// @param proposal The proposal.
	/// @param scale Pixels per window unit.
	/// @param drawn Receives both.
	/// @return An error, or std::nullopt.
	std::optional<std::string> drawBoth(int proposal, int scale, Comparison& drawn);

	VersionControl& versions_;    ///< The document.
	format::Runtime& runtime_;    ///< Has the window.
	bool rendering_ = false;      ///< See rendering().
	ScenarioCheck scenarioCheck_; ///< See setScenarioCheck().
	Inspector inspector_;         ///< See inspect().
};

} // namespace affresco::detail
