/// @file
/// Window::choose(): options offered by a part of the window. It doesn't open yet: every choice is closed at once.

#include "affresco/render/Window.hpp"

#include <utility>

namespace affresco {

std::uint64_t Window::choose(ChooseOptions /*options*/, std::function<void(ChooseResult result)> done) {
	if(done) done(ChooseResult{.closed = true});
	return 0;
}

void Window::cancelChoose(std::uint64_t /*id*/) {}

} // namespace affresco
