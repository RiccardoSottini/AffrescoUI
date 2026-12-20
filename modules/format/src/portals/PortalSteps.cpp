/// @file
/// The portal step: an app's own button opens a portal of one of its parts (a "pop out"), asking the host
/// (Runtime::onPortalRequested). A view of the person's, never a change of the document or of the state, and only
/// from the person's own press or key, since it opens a window over the desktop. Declared ahead of the building: not
/// among the built-in steps yet (registerPortalSteps()), and a portal step is refused.

#include "Engine.hpp"
#include "StepRegistry.hpp"

#include <optional>

namespace affresco::format {

namespace {

/// Runs {"portal": "#part"}: refused, as no portal can be built yet, after the checks every portal step will keep.
/// @param s The step running.
/// @return Nothing for a step other than "portal", which another group runs; a "portal" step always throws.
/// @throws DocumentError If it isn't the person's own press, and otherwise because portals are not built yet.
std::optional<bool> runPortalStep(const Running& s) {
	if(!s.step.contains("portal")) return std::nullopt;
	s.steps.checkControl(s.where); // a revision or a preview can't open windows over the person's desktop
	if(!s.steps.engine().personPressing())
		fail(s.where + ".portal", "a portal opens only from the person's own click or key");
	fail(s.where + ".portal", "portals are not built yet");
}

} // namespace

void registerPortalSteps(StepRegistry& registry) { registry.add({"portal", {{"portal", {}, true}}, runPortalStep}); }

} // namespace affresco::format
