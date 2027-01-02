/// @file
/// Contributions a window shows: its title, its native menu bar, and the `context` variable.

#include "WindowContributions.hpp"
#include "Contributions.hpp"
#include "ViewEngine.hpp"

#include "affresco/render/TextEditor.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

/// A native menu item from a resolved one (menuOf()); choosing it runs its action, like the drawn menus do.
/// @param engine The runtime.
/// @param entry The resolved item.
/// @param budget Native items still allowed in the bar.
/// @return The item.
MenuItem nativeItem(ViewEngine& engine, const json& entry, MenuBudget& budget) {
	MenuItem item;
	item.separator = entry.value("separator", false);
	if(item.separator) return item;
	if(const auto title = entry.find("title"); title != entry.end() && title->is_string()) item.title = *title;
	if(const auto label = entry.find("keyLabel"); label != entry.end() && label->is_string()) item.keyLabel = *label;
	item.enabled = entry.value("enabled", true);
	if(const auto submenu = entry.find("submenu"); submenu != entry.end() && submenu->is_array())
		for(const json& child : *submenu) {
			if(!takeItem(engine, budget, "window.menuBar")) break;
			item.submenu.push_back(nativeItem(engine, child, budget));
		}
	if(const auto run = entry.find("run"); run != entry.end()) {
		json step = {{"run", *run}};
		if(const auto with = entry.find("with"); with != entry.end() && !with->is_null()) step["with"] = *with;
		item.run = [&engine, step = std::move(step)] {
			if(engine.window)
				engine.runner.handle(json::array({step}), engine.window->root(), {{"type", "menu"}}, *noVariables(),
				                     "window.menuBar");
		};
	}
	return item;
}

} // namespace

json contextOf(ViewEngine& engine) {
	Panel* focused = engine.window ? engine.window->focusedPanel() : nullptr;
	json context = json::object();
	json path = json::array();
	std::vector<Panel*> chain; // the focused panel's ancestors, the root first
	for(Panel* p = focused; p; p = p->parent()) chain.insert(chain.begin(), p);
	for(const Panel* p : chain) {
		if(!p->id().empty()) path.push_back(p->id());
		const Record* record = engine.reconciler.recordOf(p);
		if(!record || !record->context.is_object()) continue;
		try { // an inner node's keys win
			context.update(
			    engine.document.evaluate(record->context, *record->locals, json::object(), record->path + ".context"));
		} catch(const DocumentError& error) {
			engine.report(error.what());
		}
	}
	const bool overlay = overlayShown(engine);
	engine.frame.contextBuilt(overlay); // the panels it read: UpdateFrame marks it changed when they change
	context["focus"] = focused && !focused->id().empty() ? json(focused->id()) : json();
	context["focusPath"] = std::move(path);
	context["textInputFocus"] = dynamic_cast<const TextArea*>(focused) || dynamic_cast<const TextEditor*>(focused);
	context["overlay"] = overlay;
	context["chord"] = engine.events.chord().empty() ? json() : json(engine.events.chord());
	context["platform"] = platformName();
	return context;
}

void showWindowTitle(ViewEngine& engine) {
	if(!engine.window) return;
	const json& document = engine.versions.document();
	const auto settings = document.find("window");
	if(settings == document.end() || !settings->is_object()) return;
	const auto declared = settings->find("title");
	if(declared == settings->end() || !declared->is_string() || !declared->get_ref<const std::string&>().contains("{{"))
		return; // plain text was set when the window opened, and the host may have changed it since
	const std::string title = declaredText(engine, *settings, "title", "AffrescoUI", "window.title");
	if(title != engine.window->title()) engine.window->setTitle(title);
}

namespace {

/// The menu bar a document declares, each menu with its title shown and its items: `[{title, submenu}]`.
/// @param engine The engine, for the document's menus and titles.
/// @param document The document.
/// @return The bar; empty if it declares none.
/// @throws DocumentError If the bar, a menu of it or its title is malformed.
json declaredMenuBar(ViewEngine& engine, const json& document) {
	json bar = json::array();
	if(!document.contains("window") || !document["window"].is_object() || !document["window"].contains("menuBar"))
		return bar;
	const json& menuBar = document["window"]["menuBar"];
	if(!menuBar.is_array()) expect::fail("window.menuBar", "expected a list of menus");
	const json* menus = engine.document.variable("menus");
	for(std::size_t i = 0; i < menuBar.size(); ++i) {
		const std::string at = "window.menuBar[" + std::to_string(i) + "]";
		const json& top = expect::object(menuBar[i], at);
		const std::string& name = expect::string(top.contains("menu") ? top["menu"] : json(), at + ".menu");
		if(!menus || !menus->contains(name)) expect::fail(at + ".menu", "there is no menu '" + name + "' in \"menus\"");
		if(top.contains("title")) static_cast<void>(expect::string(top["title"], at + ".title"));
		bar.push_back(
		    {{"title", declaredText(engine, top, "title", name, at + ".title")}, {"submenu", (*menus)[name]}});
	}
	return bar;
}

} // namespace

void showMenuBar(ViewEngine& engine) {
	Window* window = engine.window;
	const json& document = engine.versions.document();
	if(!window) return;
	try {
		json bar = declaredMenuBar(engine, document);
		if(bar == engine.menuBar) return;
		// The bar may list a menu many times; Win32 numbers its items with 16 bits, so the bar keeps to one budget
		std::vector<MenuItem> items;
		MenuBudget budget;
		for(const json& entry : bar) {
			if(!takeItem(engine, budget, "window.menuBar")) break;
			items.push_back(nativeItem(engine, entry, budget));
		}
		engine.menuBar = std::move(bar);
		window->setMenuBar(std::move(items));
	} catch(const DocumentError& error) {
		engine.report(error.what());
	}
}

std::size_t keysFingerprint(ViewEngine& engine) {
	std::size_t sum = 0;
	for(const auto& [panel, record] : engine.reconciler.records())
		if(!panel->id().empty() && record.keys.is_object() && !record.keys.empty())
			sum += std::hash<std::string>{}(panel->id()) ^ (record.keysHash * 31u);
	return sum;
}

bool overlayShown(ViewEngine& engine) {
	return std::ranges::any_of(engine.reconciler.records(),
	                           [](const auto& entry) { return entry.second.overlayOpen && entry.first->isShown(); });
}

void hideMenuBar(ViewEngine& engine) {
	if(!engine.window || engine.menuBar.empty()) return;
	engine.menuBar = json::array();
	engine.window->setMenuBar({});
}

} // namespace affresco::format
