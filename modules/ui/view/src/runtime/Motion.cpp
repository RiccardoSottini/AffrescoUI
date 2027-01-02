/// @file
/// format::Motion: "every", and colours that move to another over a transition.

#include "Motion.hpp"
#include "ViewEngine.hpp"

#include "affresco/render/Label.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace affresco::format {

namespace {

/// Sets one of the colours a transition can animate.
/// @param panel The panel; a label for "textColor".
/// @param property "color", "textColor" or "borderColor".
/// @param color The colour.
void setColorOf(Panel& panel, std::string_view property, Color color) {
	if(property == "textColor") {
		if(auto* label = dynamic_cast<Label*>(&panel)) label->setTextColor(color);
	} else if(property == "borderColor") panel.setBorder(panel.borderWidth(), color);
	else panel.setColor(color);
}

/// The transition of one of a node's colours.
/// @param record The node's record.
/// @param property "color", "textColor" or "borderColor".
/// @return Its tween.
Tween& tweenOf(Record& record, std::string_view property) {
	if(property == "textColor") return record.textTween;
	if(property == "borderColor") return record.borderTween;
	return record.colorTween;
}

} // namespace

void Motion::every(Panel& panel, Record& record, double everyMs) {
	if(everyMs == record.everyMs) return;
	Window& window = *engine_.window;
	if(record.everyTimer) window.cancelTimer(std::exchange(record.everyTimer, 0));
	record.everyMs = everyMs;
	if(everyMs <= 0.0) return;
	record.everyTimer = engine_.scheduler.repeating(everyMs, [this, panel = &panel](const Scheduler::Rearm& rearm) {
		Record* r = engine_.reconciler.recordOf(panel);
		if(!r || !r->node || !r->node->own.contains("every")) return;
		r->everyTimer = rearm(r->everyMs);
		const SharedScope locals = r->locals;
		const CompiledRef node = r->node; // the handler may rebuild the panel
		engine_.runner.handle(node->own["every"]["do"], *panel, {{"type", "tick"}}, *locals, r->path + ".every.do");
	});
}

// With a transition, the colour moves from what was shown to the target over that many milliseconds
void Motion::transitionColor(Panel& panel, Record& record, const char* property, Color shown, Color target) {
	Window* window = engine_.window;
	Tween& tween = tweenOf(record, property);
	const double ms = record.transition.contains(property) ? record.transition[property].get<double>() : 0.0;

	if(!window || ms <= 0.0 || shown == target || !record.shown || engine_.handlersSuspended ||
	   window->reducedMotion()) {
		if(tween.timer && window) window->cancelTimer(std::exchange(tween.timer, 0));
		setColorOf(panel, property, target);
		return;
	}
	if(tween.timer && tween.to == target) { // already on its way there
		setColorOf(panel, property, shown);
		return;
	}
	if(tween.timer) window->cancelTimer(tween.timer);
	tween = {shown, target, engine_.now(), ms, 0};
	setColorOf(panel, property, shown);

	tween.timer = engine_.scheduler.repeating(
	    frameMs, [this, panel = &panel, name = std::string_view(property)](const Scheduler::Rearm& rearm) {
		    Record* r = engine_.reconciler.recordOf(panel);
		    if(!r) return;
		    Tween& t = tweenOf(*r, name);
		    const double progress = std::min((engine_.now() - t.start) * 1000.0 / t.ms, 1.0);
		    setColorOf(*panel, name, Color::mix(t.from, t.to, static_cast<float>(ease("out", progress))));
		    t.timer = progress < 1.0 ? rearm(frameMs) : 0;
	    });
}

void Motion::cancel(Record& record) const {
	Window* window = engine_.window;
	if(!window) return;
	if(record.everyTimer) window->cancelTimer(record.everyTimer);
	for(const Tween* tween : record.tweens())
		if(tween->timer) window->cancelTimer(tween->timer);
}

void Motion::cancelAll() {
	for(auto& [panel, record] : engine_.reconciler.records()) cancel(record);
}

} // namespace affresco::format
