/// @file
/// format::DocumentContext: colours, fonts, the theme, the globals, computed values and navigation.

#include "DocumentContext.hpp"
#include "Engine.hpp"
#include "Limits.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace affresco::format {

namespace {

/// Reads a hex colour.
/// @param hex The value.
/// @param at Its place, for errors.
/// @return The colour.
/// @throws DocumentError If it isn't one.
Color hexColor(const json& hex, const std::string& at) {
	const auto parsed = Color::parseHex(string(hex, at));
	if(!parsed) fail(at, "expected a hex color like \"#6366f1\"");
	return *parsed;
}

} // namespace

DocumentContext::DocumentContext(Engine& engine, std::filesystem::path baseDirectory)
    : engine_(engine), baseDirectory_(std::move(baseDirectory)),
      computedLookup_([this](std::string_view name) { return engine_.computed.computed(name); }),
      nodeLookup_([this](std::string_view id) { return engine_.nodeGeometry(id); }),
      modelLookup_([this](std::string_view place) { return engine_.models.at(place); }),
      variableLookup_([this](std::string_view name) {
	      const json* global = values_.global(name);
	      return global ? global : variable(name);
      }),
      computedValueLookup_([this](std::string_view name) { return &engine_.computed.value(name); }),
      programCall_([this](const std::string& name, std::vector<json> arguments, const Scope& locals, const json& event,
	                      const std::string& where) {
	      return engine_.programs.read(name, std::move(arguments), locals, event, where);
      }),
      lensCall_([this](std::string_view address, std::string_view part, const Scope& locals, const std::string& where) {
	      return engine_.lensItems(address, part, locals, where);
      }) {}

std::map<std::string, DocumentContext::NamedColor, std::less<>> DocumentContext::readColors(const json& doc) {
	std::map<std::string, NamedColor, std::less<>> result;
	if(!doc.contains("colors")) return result;
	for(const auto& [name, value] : object(doc["colors"], "colors").items()) {
		const std::string path = "colors." + name;
		NamedColor named;
		if(value.is_object()) { // per theme: {"light": "#ffffff", "dark": "#111827"}
			if(value.empty()) fail(path, "expected at least one theme");
			for(const auto& [themeName, hex] : value.items())
				named.themes.emplace(themeName, hexColor(hex, std::format("{}.{}", path, themeName)));
			named.base = named.themes.at(value.begin().key());
		} else {
			named.base = hexColor(value, path);
		}
		result.emplace(name, std::move(named));
	}
	return result;
}

// Throws, changing nothing, if a color or a font is invalid
void DocumentContext::readDerived() {
	const json& doc = engine_.versions.document();
	auto newColors = readColors(doc);
	auto newNumbers = readTokens(doc, newColors);
	// Read again only when they changed: compiling them is the costly part
	const auto languages = doc.find("languages");
	static const json noLanguages;
	const json& languagesSource = languages == doc.end() ? noLanguages : *languages;
	std::shared_ptr<const LanguageCatalog> newLanguages = languages_;
	if(languagesSource != languagesSource_)
		newLanguages = languagesSource.is_null() ? nullptr : LanguageCatalog::read(languagesSource);

	const std::function<void()> keepLooks = engine_.readLooks(doc, newNumbers);

	colors_ = std::move(newColors);
	numberTokens_ = std::move(newNumbers);
	if(keepLooks) keepLooks();
	languages_ = std::move(newLanguages);
	languagesSource_ = languagesSource;
	strings_.read(doc);
	changeAppearance();
	requestUpdate("revision"); // everything is evaluated again, the readers outside the panels too (Tracker)
	json sections = json::object();
	for(const char* key : {"colors", "tokens", "fonts"})
		if(doc.contains(key)) sections[key] = doc[key];
	if(sections != lookSections_) {
		lookSections_ = std::move(sections);
		++looks_;
	}
}

/* Values */

Context DocumentContext::context(const Scope& locals, const json& event) const {
	static const json none = json::object(); // the globals are read by name, when read (HostVariables)
	return Context{engine_.versions.state(),
	               none,
	               none,
	               event,
	               locals,
	               none,
	               &nodeLookup_,
	               &computedLookup_,
	               budget_,
	               reads_,
	               &modelLookup_,
	               &variableLookup_,
	               &strings_,
	               &computedValueLookup_,
	               &programCall_,
	               engine_.lensesActive() ? &lensCall_ : nullptr,
	               marked_};
}

const json* DocumentContext::variable(std::string_view name) const {
	// The records (DataLayer): what reads them the expressions record, "/~d/<collection or query>"
	if(name == "data") return engine_.data.variable();
	return values_.variable(name);
}

void DocumentContext::markPlaceChanged(const std::string& place) {
	const bool hostValue = place.starts_with(places::globals) || place.starts_with(places::variables);
	if(hostValue) ++stateVersion_; // computed values may read a global or a variable
	changes_.add(place);
	values_.placeMarked(place);
}

void DocumentContext::reviewChanged() {
	for(const char* name : {"proposals", "history", "revision", "preview", "mode"}) markGlobalChanged(name);
	markVariableChanged("peers");
}

json::json_pointer DocumentContext::writtenPlace(std::string_view path, const Scope& locals,
                                                 const std::string& where) const {
	return engine_.deviceWrites.marks().placed(
	    [&] { return statePointer(path, context(locals, emptyObject()), where); });
}

// NOLINTNEXTLINE(bugprone-exception-escape): it only throws if memory runs out, which ends the program anyway
void DocumentContext::noteWrite(std::string_view place) noexcept {
	engine_.mirror.wrote(place);
	engine_.deviceWrites.wrote(place);
	DeviceMarks& marks = engine_.deviceWrites.marks();
	if(!marks.active() || ownMarks_ || place.empty()) return;
	const std::string written(place);
	marks.wrote(written, marked_ && marked_->any ? MarkedParts{std::string()} : MarkedParts{});
}

// NOLINTNEXTLINE(bugprone-exception-escape): as noteWrite()
void DocumentContext::noteMoved(const std::string& place, std::size_t index, std::size_t count, bool removed) noexcept {
	DeviceMarks& marks = engine_.deviceWrites.marks();
	if(marks.active()) marks.moved(place, index, count, removed);
}

/* The work budget */

DocumentContext::BudgetScope::BudgetScope(DocumentContext& context) noexcept : context_(context) {
	if(context_.budget_) return; // inside another event or update: its budget goes on
	budget_ = {stepsPerEvent, operationsPerEvent, bytesPerEvent};
	context_.budget_ = &budget_;
	outermost_ = true;
}

DocumentContext::BudgetScope::~BudgetScope() {
	if(outermost_) context_.budget_ = nullptr;
}

void DocumentContext::spendStep(const std::string& where) const {
	if(!budget_) return;
	if(budget_->steps == 0)
		fail(where, "the event ran more than " + std::to_string(stepsPerEvent) +
		                " steps, its work budget: the action stopped");
	--budget_->steps;
}

void DocumentContext::spendBytes(const json& value, const std::string& where) const {
	if(!budget_) return;
	const std::size_t bytes = approximateBytes(value, budget_->bytes);
	if(bytes > budget_->bytes)
		fail(where, "the event wrote more than " + std::to_string(bytesPerEvent >> 20) +
		                " MiB into the state, its work budget: the action stopped");
	budget_->bytes -= bytes;
}

json DocumentContext::evaluate(const json& value, const Scope& locals, const json& event,
                               const std::string& where) const {
	return format::evaluate(value, context(locals, event), where);
}

json DocumentContext::evaluate(const json& value, const Scope& locals, const json& event, const std::string& where,
                               MarkedParts& parts) const {
	const DeviceMarks& marks = engine_.deviceWrites.marks();
	if(!marks.active()) return evaluate(value, locals, event, where);
	MarkedReads reads{.marks = &marks};
	const MarkedScope scope(*this, &reads);
	const Context context = this->context(locals, event);
	return format::evaluateMarked(value, context, where, parts);
}

bool DocumentContext::markedChoice(std::string_view name) const {
	const json& document = engine_.versions.document();
	const auto theme = document.find("theme");
	const json chosen = name == "locale" ? strings_.localeValue() : theme != document.end() ? *theme : json();
	MarkedParts parts;
	static_cast<void>(evaluate(chosen, *noVariables(), json::object(), std::string(name), parts));
	return !parts.empty();
}

/* Colours, fonts, theme */

// "#rrggbb", "@name" (from "colors", in the current theme) or "transparent"
Color DocumentContext::color(const json& value, const std::string& path) const {
	if(value.is_null()) return colors::transparent; // its data isn't there: nothing drawn, rather than no screen
	const std::string name = string(value, path);
	if(name == "transparent") return colors::transparent;

	if(name.starts_with('@')) {
		const auto it = colors_.find(std::string_view(name).substr(1));
		if(it == colors_.end()) fail(path, "unknown color '" + name + "'");
		return it->second.in(theme_);
	}

	const auto parsed = Color::parseHex(name);
	if(!parsed) fail(path, R"(expected a color: "#rrggbb", "#rrggbbaa", "@name" or "transparent")");
	return *parsed;
}

Color DocumentContext::namedColor(std::string_view name) const {
	const auto it = colors_.find(name);
	if(it == colors_.end()) throw DocumentError("AffrescoUI screen: unknown color '" + std::string(name) + "'");
	return it->second.in(theme_);
}

std::optional<float> DocumentContext::numberToken(std::string_view name) const {
	const auto it = numberTokens_.find(name);
	if(it == numberTokens_.end()) return std::nullopt;
	return it->second.in(theme_);
}

// NOLINTBEGIN(bugprone-return-const-ref-from-parameter): callers pass the document's values
const json& DocumentContext::resolveToken(const json& value, json& scratch) const {
	if(!value.is_string()) return value;
	const auto& text = value.get_ref<const std::string&>();
	if(!text.starts_with('@')) return value;
	const auto number = numberToken(std::string_view(text).substr(1));
	if(!number) return value;
	// NOLINTEND(bugprone-return-const-ref-from-parameter)
	scratch = *number;
	return scratch;
}

const json& DocumentContext::resolveMemberTokens(const json& value, json& scratch) const {
	bool copied = false;
	for(const auto& [key, member] : value.items()) {
		json number;
		const json& resolved = resolveToken(member, number);
		if(&resolved == &member) continue;
		if(!std::exchange(copied, true)) scratch = value;
		scratch[key] = std::move(number);
	}
	// NOLINTNEXTLINE(bugprone-return-const-ref-from-parameter): like resolveToken(), callers pass the document's values
	return copied ? scratch : value;
}

bool DocumentContext::updateTheme() {
	const json& document = engine_.versions.document();
	std::string theme =
	    document.contains("theme") ? text(evaluate(document["theme"], *noVariables(), json::object(), "theme")) : "";
	if(theme == theme_) return false;
	theme_ = std::move(theme);
	markGlobalChanged("theme");
	changeAppearance();
	++looks_;
	return true;
}

bool DocumentContext::updateLocale() {
	const json& chosen = strings_.localeValue();
	std::string tag = chosen.is_null() ? "" : text(evaluate(chosen, *noVariables(), json::object(), "strings.locale"));
	if(tag.empty()) tag = hostLocale_;
	const std::string before = strings_.locale();
	strings_.select(tag);
	engine_.writtenRightToLeft(strings_.rightToLeft());
	if(strings_.locale() == before) return false;
	markGlobalChanged("locale");
	markStateChanged(); // what t() and the format functions wrote is written again
	changeAppearance();
	return true;
}

/* Navigation */

void DocumentContext::keepScreen(const json& document) {
	if(document.contains("screens") && document["screens"].is_object() && !document["screens"].empty() &&
	   !document["screens"].contains(screen_)) {
		screen_ = document["screens"].begin().key();
		screenHistory_.clear();
	}
}

void DocumentContext::navigate(const std::string& name) {
	if(name != screen_) screenHistory_.push_back(screen_);
	screen_ = name;
}

bool DocumentContext::back() {
	if(screenHistory_.empty()) return false;
	screen_ = screenHistory_.back();
	screenHistory_.pop_back();
	return true;
}

} // namespace affresco::format
