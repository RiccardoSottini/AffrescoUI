/// @file
/// placesFor() and partsUnder(): regions drawn on the window as places and parts of the built tree. The seams only,
/// for now: no place, no part.

#include "Places.hpp"

namespace affresco::format {

json placesFor(Engine& /*engine*/, Rect /*region*/) {
	return json::array(); // not built yet
}

json partsUnder(Engine& /*engine*/, Rect /*region*/) {
	return json::array(); // not built yet
}

} // namespace affresco::format
