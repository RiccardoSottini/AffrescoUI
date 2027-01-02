/// @file
/// format::FormLayer: the choice of the form shown, and the switch (FormLayer.hpp).

#include "FormLayer.hpp"
#include "ComposedVersions.hpp"
#include "ViewEngine.hpp"
#include "FormSection.hpp"
#include "NodeKeys.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <utility>

namespace affresco::format {

namespace {

/// Calls a function on a panel and on each panel below it.
/// @param panel The first.
/// @param visit The function.
template <typename Visit> void eachPanel(Panel& panel, const Visit& visit) {
	visit(panel);
	for(const std::unique_ptr<Panel>& child : panel.children()) eachPanel(*child, visit);
}

/// Which of the nodes with its id a node is, in the order of the tree: the copies of a repeat share their id.
/// @param root The window's root.
/// @param node The node.
/// @return Its place among them, from 0.
std::size_t placeAmongId(Panel& root, const Panel& node) {
	std::size_t before = 0;
	bool found = false;
	eachPanel(root, [&](Panel& panel) {
		if(&panel == &node) found = true;
		else if(!found && panel.id() == node.id()) ++before;
	});
	return before;
}

/// The node a switch gives the focus back to: the one in the kept place among the nodes of the kept id (a repeat's
/// copy, where both forms repeat the same list), else the first of that id.
/// @param root The window's root.
/// @param id The id kept; empty for none.
/// @param place Its place among the nodes of that id.
/// @return The node, or nullptr.
Panel* focusTarget(Panel& root, const std::string& id, std::size_t place) {
	if(id.empty()) return nullptr;
	Panel* same = nullptr;
	std::size_t seen = 0;
	if(place != 0)
		eachPanel(root, [&](Panel& panel) {
			if(!same && panel.id() == id && seen++ == place) same = &panel;
		});
	return same ? same : root.findById(id);
}

} // namespace

ComposedVersions& FormLayer::composed() const { return dynamic_cast<ComposedVersions&>(engine_.versions); }

std::vector<FormInfo> FormLayer::forms() const {
	std::vector<FormInfo> result;
	const json* forms = formsOf(composed().unlensed()); // a program's forms are built (defform)
	if(!forms) return result;
	for(const auto& [name, form] : forms->items()) {
		if(!form.is_object()) continue;
		FormInfo info{.name = name};
		if(const auto when = form.find("when"); when != form.end() && when->is_string()) info.when = *when;
		if(const auto note = form.find("note"); note != form.end() && note->is_string()) info.note = *note;
		result.push_back(std::move(info));
	}
	return result;
}

namespace {

/// Whether a JSON Pointer is a place or a place below it.
/// @param pointer The pointer.
/// @param place The place.
/// @return true if @p pointer is @p place or starts with it and a "/".
bool within(std::string_view pointer, std::string_view place) {
	return pointer.starts_with(place) && (pointer.size() == place.size() || pointer[place.size()] == '/');
}

} // namespace

std::string FormLayer::writtenPointer(std::string_view built) const {
	const std::string& form = composed().form();
	constexpr std::string_view root = "/root";
	if(form.empty() || !within(built, root)) return std::string(built);
	return std::format("/forms/{}/node{}", form, built.substr(root.size()));
}

std::string FormLayer::builtPointer(std::string_view written) const {
	const std::string& form = composed().form();
	if(form.empty()) return std::string(written);
	const std::string node = std::format("/forms/{}/node", form);
	if(!within(written, node)) return std::string(written);
	return std::format("/root{}", written.substr(node.size()));
}

bool FormLayer::pin(std::string_view name) {
	if(name == automaticForm) {
		pinned_.clear();
	} else if(name == fullForm || formNode(composed().unlensed(), name)) {
		pinned_ = name;
	} else {
		return false;
	}
	dirty_ = true;
	engine_.reconciler.requestReconcile("form");
	return true;
}

std::string FormLayer::bySize() {
	const json* forms = formsOf(composed().unlensed());
	if(!forms) return std::string(fullForm);
	return pinned_.empty() && !picture_ ? shown_ : choose(*forms);
}

bool FormLayer::beginPicture(std::string_view form) {
	const std::string forced = form == automaticForm ? std::string() : std::string(form);
	if(!forced.empty() && forced != fullForm && !formNode(engine_.versions.sourceDocument(), forced)) return false;
	if(!formsOf(composed().unlensed())) return true; // no form to switch to: the picture is the root's anyway
	if(!quiet_ && engine_.window) {                  // the person's focus and scroll positions, for the switch back
		focused_.clear();
		if(const Panel* focused = engine_.window->focusedPanel()) focused_ = focused->id();
		keepScrolls();
	}
	picture_ = quiet_ = dirty_ = true;
	forced_ = forced;
	engine_.reconciler.requestReconcile("form");
	return true;
}

void FormLayer::endPicture() {
	picture_ = false;
	forced_.clear();
	dirty_ = true;
	engine_.reconciler.requestReconcile("form");
}

std::string FormLayer::choose(const json& forms) {
	reads_ = {};
	std::string chosen = firstHolding(forms);
	readThrough();
	return chosen;
}

std::string FormLayer::firstHolding(const json& forms) {
	const DocumentContext::ReadScope reading(engine_.document, &reads_);
	for(const auto& [name, form] : forms.items()) {
		const auto when = form.find("when");
		if(when == form.end()) continue; // shown only when chosen
		const std::string where = std::format("forms.{}.when", name);
		try {
			if(truthy(engine_.document.evaluate(*when, *noVariables(), emptyObject(), where))) return name;
		} catch(const DocumentError& error) { // the form isn't chosen; the next one may be
			engine_.report(error.what());
		}
	}
	return std::string(fullForm);
}

// The form is chosen before the computed values are settled, so a change isn't on their own places yet
void FormLayer::readThrough() {
	std::vector<std::string> seen;                   // each value once, so their reads end
	std::vector<std::string> waiting = reads_.paths; // reads_ may merge its paths as it grows
	while(!waiting.empty()) {
		const std::string place = std::move(waiting.back());
		waiting.pop_back();
		if(!contains(places::computed, place) || std::ranges::find(seen, place) != seen.end()) continue;
		seen.push_back(place);
		const ReadSet* reads = engine_.computed.readsAt(place);
		if(!reads) continue;
		reads_.add(*reads);
		waiting.insert(waiting.end(), reads->paths.begin(), reads->paths.end());
	}
}

bool FormLayer::touched(const StateChanges& changes) const {
	if(changes.all || reads_.always) return true;
	for(const std::string& written : changes.paths)
		for(const std::string& read : reads_.paths)
			if(overlaps(read, written)) return true;
	return false;
}

bool FormLayer::follow(StateChanges& changes, bool full) {
	const json& document = composed().unlensed();
	const json* forms = formsOf(document);
	if(!forms && pinned_.empty() && shown_ == fullName) return false; // no forms: no cost
	if(!dirty_ && !full && !touched(changes)) return false;
	dirty_ = false;
	const std::string next = wanted(document, forms);
	if(next == shown_ && (next == fullName || composed().form() == next)) {
		if(!picture_) quiet_ = false; // the picture changed nothing, or its form is put back
		return false;
	}
	show(next);
	markSwitched(changes);
	return true;
}

std::string FormLayer::wanted(const json& document, const json* forms) {
	if(!pinned_.empty() && pinned_ != fullName && !formNode(document, pinned_))
		pinned_.clear(); // a revision removed it
	std::string next = picture_ ? forced_ : pinned_;
	if(next.empty()) next = forms ? choose(*forms) : std::string(fullName);
	else if(!picture_) reads_ = {};
	return next;
}

void FormLayer::markSwitched(StateChanges& changes) {
	DocumentContext& context = engine_.document;
	context.markGlobalChanged("form");
	const StateChanges marked = context.takeChanges(); // they belong to this update, as UpdateFrame::begin()'s
	if(marked.all) changes.addAll();
	for(const std::string& place : marked.paths) changes.add(place);
}

void FormLayer::keepScrolls() {
	if(!engine_.window) return;
	std::vector<Scroll>& kept = scrolls_[shown_];
	kept.clear();
	eachPanel(engine_.window->root(), [&](Panel& panel) {
		if(panel.isScrollable() && !panel.id().empty()) kept.emplace_back(panel.id(), panel.scrollOffset());
	});
}

void FormLayer::show(const std::string& next) {
	if(!quiet_ && engine_.window) {
		// A form a switch took the focus from keeps the id to give it back: a look at a form and back again
		if(const Panel* focused = engine_.window->focusedPanel()) {
			focused_ = focused->id();
			focusedPlace_ = placeAmongId(engine_.window->root(), *focused);
		} else if(!focusLost_) {
			focused_.clear();
			focusedPlace_ = 0;
		}
		keepScrolls();
		engine_.frame.captureNow(MorphCause::Form); // the panels still show the form before
	}
	before_ = composed().setForm(next == fullName ? std::string() : next);
	engine_.builder.compiler().forgetVersion(); // what was compiled is the other form's
	shown_ = next;
	switched_ = true;
}

void FormLayer::afterSwitch() {
	if(!std::exchange(switched_, false)) return;
	before_ = json(); // nothing compiled points into it any more
	if(!engine_.window) return;
	if(picture_) return; // a picture's form: the person's focus comes back with theirs
	const bool quiet = std::exchange(quiet_, false);
	Window& window = *engine_.window;
	Panel* focused = focusTarget(window.root(), focused_, focusedPlace_);
	focusLost_ = focused == nullptr;                               // an empty id kept is the same as one cleared
	if(focused || window.focusedPanel()) window.setFocus(focused); // the node with its id, else none
	// The scroll positions come back once the new form is laid out (its content's size bounds them)
	engine_.scheduler.once(0.0, [this, form = shown_] {
		if(form != shown_ || !engine_.window) return;
		const auto kept = scrolls_.find(form);
		if(kept == scrolls_.end()) return;
		for(const auto& [id, offset] : kept->second)
			if(Panel* panel = engine_.window->root().findById(id); panel && panel->isScrollable())
				static_cast<void>(
				    panel->scrollBy({offset.x - panel->scrollOffset().x, offset.y - panel->scrollOffset().y}));
	});
	if(changed_ && !quiet) engine_.scheduler.defer(changed_);
}

} // namespace affresco::format
