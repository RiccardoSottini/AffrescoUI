/// @file
/// Window::sketch(): the person draws on the window, in a mode the window owns, while the screen hears no input. The
/// seams only, for now: every drawing is refused, and the input it would take goes on to whoever takes it today.

#include "Sketching.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>

namespace affresco {

// NOLINTNEXTLINE(readability-convert-member-functions-to-static,performance-unnecessary-value-param): kept once built
std::uint64_t Window::sketch(SketchOptions /*options*/, std::function<void(std::optional<Sketch>)> /*done*/) {
	return 0; // not built yet: refused
}

void Window::endSketch(std::uint64_t id) {
	if(sketching_ && sketching_->id == id) dropSketch();
}

void Window::showInk(std::string_view /*svgPath*/, Color /*color*/) {}

void Window::hideInk() {}

void Window::layoutSketch() {}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): built by a later change, with the members it reads
bool Window::sketchButton(const MouseButtonEvent& /*event*/) { return false; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): built by a later change, with the members it reads
bool Window::sketchMove(Vec2 /*position*/) { return false; }

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): built by a later change, with the members it reads
bool Window::sketchKey(const KeyEvent& /*event*/) { return false; }

void Window::finishSketch(std::optional<Sketch> drawn) {
	if(!sketching_) return;
	const std::unique_ptr<Sketching> ended = std::move(sketching_);
	requestLayout();
	updateCursor();
	toolPickEnded(ended->id); // Tool::Draw ends with its drawing
	if(!ended->done) return;
	// NOLINTNEXTLINE(readability-redundant-lambda-parameter-list): `] mutable` without () is C++23
	defer([done = std::move(ended->done), drawn = std::move(drawn)]() mutable { done(std::move(drawn)); });
}

void Window::dropSketch() {
	if(!sketching_) return;
	const std::uint64_t ended = sketching_->id;
	sketching_.reset();
	requestLayout();
	updateCursor();
	toolPickEnded(ended); // Tool::Draw ends with its drawing
}

void Window::forgetInSketch(const Panel& /*panel*/) noexcept {}

} // namespace affresco
