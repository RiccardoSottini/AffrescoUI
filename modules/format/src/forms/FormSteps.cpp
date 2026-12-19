/// @file
/// The form step: pins a form of the app ("forms"), or chooses them by their "when" again.

#include "Engine.hpp"
#include "FormSection.hpp"
#include "StepRegistry.hpp"

namespace affresco::format {

namespace {

/// Runs {"form": name}: the form named is shown from the next update on, whatever the window's size; "auto" lets
/// the forms' "when" choose again. A view of the person's, never a change of the document or of the state.
/// @param s The step running.
/// @return true for a "form" step; nothing for any other, which another group runs.
/// @throws DocumentError If the name is no form of the document, "full" or "auto".
std::optional<bool> runFormStep(const Running& s) {
	if(!s.step.contains("form")) return std::nullopt;
	const std::string name = string(s.value("form"), s.where + ".form");
	if(!s.steps.engine().forms.pin(name))
		fail(s.where + ".form", std::string(1, '"').append(name).append(
		                            R"(" is no form: the names are those of "forms", "full" and "auto")"));
	return true;
}

} // namespace

void registerFormSteps(StepRegistry& registry) { registry.add({"view", {{"form", {}}}, runFormStep}); }

} // namespace affresco::format
