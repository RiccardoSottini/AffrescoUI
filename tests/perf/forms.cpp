/// @file
/// The "forms" workloads, on the music player template (Tempo), whose window may be narrowed to 320: what choosing
/// the form after a resize costs, what switching to the mini form costs (its tree built and laid out, before Morph),
/// and what forms add to an ordinary update (the elapsed time changed, read by the progress bar), against the same
/// app with no `forms` at all. When the template has no `mini` form of its own, the workloads give it one that is its
/// whole root again, which builds as many panels as the full form: the worst a switch can build.

#include "Bench.hpp"

#include "Headless.hpp"

#include <affresco/affresco.hpp>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace affresco::bench {

namespace {

/// The width the full form is shown at: the template's own.
constexpr int wide = 1280;

/// The width the mini form is shown at.
constexpr int narrow = 360;

/// The window's height throughout.
constexpr int tall = 800;

/// The music player's folder, in JSON.
/// @param context The context.
/// @return It.
std::filesystem::path tempoFolder(const Context& context) { return context.examples() / "tempo" / "json"; }

/// Takes the forms out of a document: its "forms" section, and every file it includes for one.
/// @param document The document, its includes not yet read.
/// @param folder Where its includes are found.
/// @return Whether one of the forms taken out was a `mini`.
bool takeFormsOut(json& document, const std::filesystem::path& folder) {
	bool mini = document.contains("forms") && document["forms"].contains("mini");
	document.erase("forms");
	if(!document.contains("include")) return mini;
	json kept = json::array();
	for(const json& include : document["include"]) {
		const json included = json::parse(readFile(folder / include.get<std::string>()));
		if(!included.contains("forms")) kept.push_back(include);
		else mini = mini || included["forms"].contains("mini");
	}
	document["include"] = std::move(kept);
	return mini;
}

/// The music player's document as the host reads it, narrowable to 320, with an action that sets the elapsed time;
/// with its forms (its own, and a `mini` for 380 wide and under that is its whole root again if it has none), or
/// without any (no "forms" section, and none of the files it includes for one).
/// @param context The context.
/// @param withForms Whether it keeps forms.
/// @return The document.
json tempoDocument(const Context& context, bool withForms) {
	json document = appDocument(tempoFolder(context));
	document["window"]["minWidth"] = 320;
	document["actions"]["formsElapsed"] = json::parse(R"([{"set": "state.elapsed", "to": "{{event.elapsed}}"}])");
	json bare = document;
	const bool mini = takeFormsOut(bare, tempoFolder(context));
	if(!withForms) return bare;
	if(!mini) document["forms"]["mini"] = {{"when", "{{window.width <= 380}}"}, {"node", document["root"]}};
	return document;
}

/// The music player, loaded into a new hidden window with Morph off and drawn once.
/// @param context The context.
/// @param withForms Whether it keeps forms (tempoDocument()).
/// @return The screen.
LoadedScreen tempo(Context& context, bool withForms) {
	const LoadedScreen loaded = context.load(tempoDocument(context, withForms), tempoFolder(context));
	loaded.window.morph().setEnabled(false);
	loaded.window.render();
	return loaded;
}

/// Resizes the window and runs what the resize queued, without laying out.
/// @param loaded The screen.
/// @param width The new width.
void resize(const LoadedScreen& loaded, int width) {
	loaded.window.setSize(width, tall);
	runQueuedUpdates(loaded.window);
}

/// Checks the form shown, so that a workload never measures a switch that didn't happen.
/// @param loaded The screen.
/// @param form The form it should show.
/// @throws std::logic_error If it shows another.
void expectForm(const LoadedScreen& loaded, const std::string& form) {
	if(loaded.screen.form() != form)
		throw std::logic_error("forms: the music player shows " + loaded.screen.form() + ", not " + form);
}

/// "forms/choose/tempo" and "forms/choose/tempo/none": the window widened or narrowed by one unit, the full form
/// kept, and what the resize queued run, without laying out: the choice made again. The second is the same app with
/// no forms; the first, which runs after it, reports how many milliseconds more it takes: "overNoForms".
/// @param context The context.
/// @param withForms Whether the app has forms.
/// @param none Where the run without forms puts its value, for the other to compare with.
/// @return The workload.
Workload chooseWorkload(Context& context, bool withForms, const std::shared_ptr<double>& none) {
	const LoadedScreen loaded = tempo(context, withForms);
	const auto widened = std::make_shared<bool>(false);
	Workload workload{.name = std::string("forms/choose/tempo") + (withForms ? "" : "/none"), .unit = "ms", .runs = 15};
	workload.step = [loaded, widened] {
		*widened = !*widened;
		resize(loaded, *widened ? wide - 1 : wide);
	};
	workload.report = [loaded, withForms, none](json& result) {
		expectForm(loaded, "full");
		if(!withForms) *none = result.value("value", 0.0);
		else result["overNoForms"] = result.value("value", 0.0) - *none;
	};
	return workload;
}

/// "forms/switch/tempo": the window narrowed from the full form to the mini form's width, the mini form's tree built
/// and laid out, with Morph off (what a switch costs before Morph). Between runs, unmeasured, the window is widened
/// again and laid out, back on the full form.
/// @param context The context.
/// @return The workload.
Workload switchWorkload(Context& context) {
	const LoadedScreen loaded = tempo(context, true);
	Workload workload{.name = "forms/switch/tempo", .unit = "ms", .runs = 15};
	workload.prepare = [loaded] {
		resize(loaded, wide);
		layOut(loaded.window);
		expectForm(loaded, "full");
	};
	workload.step = [loaded] {
		resize(loaded, narrow);
		layOut(loaded.window);
	};
	workload.report = [loaded](json& result) {
		expectForm(loaded, "mini");
		result["panels"] = panelCount(loaded.window.root());
	};
	return workload;
}

/// The percentage by which one result's field is over another's.
/// @param result The result.
/// @param base The result compared with.
/// @param field E.g. "value".
/// @return The percentage, or 0 if the base has none.
double percentOver(const json& result, const json& base, const char* field) {
	const double baseValue = base.value(field, 0.0);
	return baseValue > 0.0 ? (result.value(field, 0.0) / baseValue - 1.0) * 100.0 : 0.0;
}

/// "forms/update/tempo" and "forms/update/tempo/none": the elapsed time set (a state key written, its update run
/// and laid out) on the full form, with forms and with none. The first, which runs second, reports how much longer it
/// takes than the second, as a percentage of its time ("overNoForms") and of its retired instructions
/// ("overNoFormsInstructions", the measure that holds on a busy machine).
/// @param context The context.
/// @param withForms Whether the app has forms.
/// @param none Where the run without forms puts its result, for the other to compare with.
/// @return The workload.
Workload updateWorkload(Context& context, bool withForms, const std::shared_ptr<json>& none) {
	const LoadedScreen loaded = tempo(context, withForms);
	const auto elapsed = std::make_shared<int>(0);
	Workload workload{.name = std::string("forms/update/tempo") + (withForms ? "" : "/none"), .runs = 15};
	workload.step = [loaded, elapsed] {
		*elapsed = (*elapsed + 1) % 200;
		loaded.screen.runAction("formsElapsed", loaded.window.root(), json({{"elapsed", *elapsed}}).dump());
		runQueuedUpdates(loaded.window);
		layOut(loaded.window);
	};
	workload.report = [withForms, none](json& result) {
		if(!withForms) {
			*none = result;
			return;
		}
		result["overNoForms"] = percentOver(result, *none, "value");
		if(result.contains("retiredInstructions"))
			result["overNoFormsInstructions"] = percentOver(result, *none, "retiredInstructions");
	};
	return workload;
}

} // namespace

std::vector<Workload> formWorkloads(Context& context) {
	std::vector<Workload> workloads;
	const auto chooseNone = std::make_shared<double>(0.0);
	workloads.push_back(chooseWorkload(context, false, chooseNone)); // first: the one with forms compares with it
	workloads.push_back(chooseWorkload(context, true, chooseNone));
	workloads.push_back(switchWorkload(context));
	const auto updateNone = std::make_shared<json>(json::object());
	workloads.push_back(updateWorkload(context, false, updateNone));
	workloads.push_back(updateWorkload(context, true, updateNone));
	return workloads;
}

} // namespace affresco::bench
