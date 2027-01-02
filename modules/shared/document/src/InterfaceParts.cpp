/// @file
/// format::provideInterface() and what reads it.

#include "InterfaceParts.hpp"

#include <algorithm>

namespace affresco::format {

namespace {

/// The parts given; a function's own variable, so that it exists before any other is made at the program's start.
/// @return It.
InterfaceParts& given() noexcept {
	static InterfaceParts parts;
	return parts;
}

} // namespace

void provideInterface(const InterfaceParts& parts) noexcept { given() = parts; }

const InterfaceParts& interfaceParts() noexcept { return given(); }

StepGroupRunner interfaceRunner(std::string_view group) noexcept {
	const std::span<const InterfaceSteps> steps = given().steps;
	const auto found = std::ranges::find(steps, group, &InterfaceSteps::group);
	return found == steps.end() ? nullptr : found->run;
}

} // namespace affresco::format
