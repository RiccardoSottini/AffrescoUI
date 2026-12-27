#pragma once

/// @file
/// The accessibility tree as a page's elements can hold it: with the roles, the attributes and the nesting that ARIA
/// allows, written for the page's script (Access.js). Nothing here needs a browser, so that it is tested without one.

#include "affresco/render/AccessibilityReader.hpp"

#include <string>
#include <string_view>

namespace affresco::platform {

/// Makes a tree one that browsers and screen readers read as it is meant, given the window's element. ARIA hides what
/// is inside a button, a tab or an option: the controls there go beside it instead, and the texts, which are its name,
/// go away. A list, a menu or a table holds only its own kind of item, and an item is in its own kind of holder: what
/// isn't gets a role that is true wherever it is. The bounds become each element's place in the one it is in.
/// @param window The window's element (AccessibilityReader::Shape).
void shapeForPage(AccessibleNode& window);

/// What changed, for the page's script: an object with `gone`, the ids of the elements to take away; `changed`, each
/// with its id `i`, the ids `c` of those in it, its attributes `a`, its own text `t`, its place `b` (left, top, width
/// and height, in CSS pixels) and, for a text field or a slider, `f`, what it takes and holds; and `focus`, the element
/// with the focus. A secret's text is never in it.
/// @param reader The reader, whose shape is shapeForPage().
/// @param changes What it read last.
/// @return JSON, in UTF-8 whatever the texts hold.
[[nodiscard]] std::string pageChanges(const AccessibilityReader& reader, const AccessibleChanges& changes);

/// Whether a panel's text is kept in the page's own field (PageField), rather than gathered as it is typed.
/// @param panel The panel.
/// @return true for a text area and an editor.
[[nodiscard]] bool isPageField(const Panel& panel) noexcept;

} // namespace affresco::platform
