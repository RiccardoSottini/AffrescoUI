#pragma once

/// @file
/// InterfaceParts: what the interface's modules give the rules, the checker, the expressions and the steps. Those know
/// the interface's words (a step's name, a function's arguments) wherever a document is read; the work behind them
/// needs a window, a picture decoder or a 3D scene, which a program with no interface doesn't hold. There, each is
/// refused by name.

#include "ExpressionFunctions.hpp"
#include "SectionRegistry.hpp"
#include "StepRegistry.hpp"

#include "affresco/core/Json.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// An expression function's work: its row is in the function tables, without an implementation.
struct FunctionWork {
	std::string_view name;                         ///< The function, e.g. "meshExtrude".
	Value (*apply)(const detail::Call&) = nullptr; ///< Its implementation.
};

/// The runner of one of the interface's step groups.
struct InterfaceSteps {
	std::string_view group;        ///< The group, e.g. "pick" (InterfaceSteps.cpp).
	StepGroupRunner run = nullptr; ///< Its runner.
};

/// An operation of the "image" step, as the checker knows it.
struct ImageOperationWords {
	std::string_view name;              ///< Its name, e.g. "addLayer".
	std::vector<std::string_view> with; ///< The keys of "with" it reads.
};

/// What the interface's modules give (provideInterface()). A null member is a part this program doesn't hold.
struct InterfaceParts {
	std::span<const FunctionWork> functions{}; ///< The functions of curves, gradients, timelines and meshes.
	std::span<const InterfaceSteps> steps{};   ///< The step groups' runners.
	SectionValidator images = nullptr;         ///< Checks the "images" section.
	/// The operations of the "image" step, in the reference's order.
	std::vector<ImageOperationWords> (*imageOperations)() = nullptr;
	/// Decodes a picture to see that it does: `{"width", "height"}`; throws std::exception if it doesn't.
	json (*probePicture)(std::span<const std::uint8_t> bytes) = nullptr;
	/// Decodes a sound to see that it plays: its length in seconds, or std::nullopt in a build without audio; throws
	/// DocumentError if it doesn't.
	std::optional<double> (*probeSound)(const std::string& bytes, std::string_view type) = nullptr;
};

/// Gives this program the interface's parts: once, before the first document is read (the interface's headers do it
/// before main).
/// @param parts They.
void provideInterface(const InterfaceParts& parts) noexcept;

/// The interface's parts.
/// @return Them; all null in a program that holds none of the interface.
[[nodiscard]] const InterfaceParts& interfaceParts() noexcept;

/// The runner of a group of the interface's steps.
/// @param group The group, e.g. "pick".
/// @return It, or nullptr if this program holds none.
[[nodiscard]] StepGroupRunner interfaceRunner(std::string_view group) noexcept;

} // namespace affresco::format
