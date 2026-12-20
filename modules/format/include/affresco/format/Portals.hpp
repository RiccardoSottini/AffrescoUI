#pragma once

/// @file
/// format::PortalSpec and format::PortalInfo: a part of a running app cut out into a window of its own, live (a
/// portal), as Runtime::openPortal() takes it and Runtime::portals() lists it. A portal is the person's view only:
/// never a copy, a picture or a revision, and never a new authority.

#include "affresco/core/Json.hpp"
#include "affresco/render/Geometry.hpp"

#include <cstdint>
#include <string>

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

} // namespace affresco::format
