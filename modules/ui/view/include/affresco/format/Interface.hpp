#pragma once

/// @file
/// useInterface(): gives the rules, the checker and the expressions what the interface's modules work out (pictures, 3D
/// meshes, the steps that need a window). Every public header of the format includes this one, so a program that links
/// the interface has it before main.

namespace affresco::format {

/// Gives the document's modules the interface's parts, once.
/// @return true.
bool useInterface() noexcept;

namespace detail {
/// Makes useInterface() run at the program's start, wherever a document is read afterwards.
inline const bool interfaceUsed = useInterface();
} // namespace detail

} // namespace affresco::format
