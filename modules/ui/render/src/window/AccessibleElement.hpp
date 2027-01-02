#pragma once

/// @file
/// One panel as an element of the accessibility tree, for the tree and for the actions asked of it.

#include "affresco/render/Accessibility.hpp"

#include <string>

namespace affresco::detail {

/// A panel's element, with those of the parts it draws itself (Panel::describeElement()), but not of the panels inside
/// it.
/// @param panel The panel.
/// @param role Its role, not empty.
/// @param transformed Whether it or a panel it is in is drawn through a transform.
/// @return The element.
[[nodiscard]] AccessibleNode accessibleElement(const Panel& panel, std::string role, bool transformed);

} // namespace affresco::detail
