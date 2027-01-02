#pragma once

/// @file
/// format::PortalSpec and format::PortalInfo: a part of a running app cut out into a window of its own, live (a
/// portal), as Runtime::openPortal() takes it and Runtime::portals() lists it. A portal is the person's view only:
/// never a copy, a picture or a revision, and never a new authority.

#include "affresco/format/Interface.hpp" // IWYU pragma: keep
#include "affresco/core/Json.hpp"
#include "affresco/render/Geometry.hpp"

#include <cstdint>
#include <string>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

/// Names one portal of a runtime, from Runtime::openPortal() until Runtime::closePortal().
using PortalId = std::uint32_t;

/// What a portal shows: the part's address, the item of its row, and its size when it was cut out.
struct PortalSpec {
	/// The part: its "#id", or the program address of a definition ("/program/<file>/<name>").
	std::string address{};
	/// For a part inside a row of a repeat, the item's identity: its "id", else its "ref" (a string or a number), as
	/// Morph matches items; null for a part outside a repeat.
	json item{};
	Vec2 frame{}; ///< The part's size when it was cut out, in window units.
};

/// One portal open (Runtime::portals()).
struct PortalInfo {
	PortalId id = 0;   ///< Its id.
	PortalSpec spec{}; ///< What it shows.
	bool gone = false; ///< Whether its part is no longer in the app (a revision or a change of its list took it).
};

/// The part a cut at a panel takes (Runtime::portalPartAt()): what a portal of it shows, and whether the person's
/// press there is the app's.
struct PortalPart {
	/// The part as its window holds it: the nearest part with a stable address, or the row of a repeat with an
	/// identity; the window's, never owned here.
	Panel* panel = nullptr;
	PortalSpec spec{};       ///< What a portal of it shows; its frame is the part's size now.
	bool takesPress = false; ///< Whether a press from the panel hit up to the part reaches a press or drag handler,
	                         ///< a drag source or a control (a button, a text box, a slider...).
};

} // namespace affresco::format
