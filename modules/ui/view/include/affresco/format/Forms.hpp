#pragma once

/// @file
/// format::FormInfo: a form of an app, another root over the same state (the "forms" section), as Runtime::forms()
/// and Screen::forms() list it.

#include "affresco/format/Interface.hpp" // IWYU pragma: keep

#include <string>

namespace affresco::format {

/// One form of the document: another view of the same state, shown in place of "root" when its "when" holds or
/// when it is chosen (Runtime::setForm()).
struct FormInfo {
	std::string name{}; ///< Its name, a key of "forms" ("mini").
	std::string when{}; ///< Its "when" as written ("{{window.width <= 380}}"); empty: shown only when chosen.
	std::string note{}; ///< Its "note", for a person choosing it; empty if it has none.
};

} // namespace affresco::format
