/// @file
/// format::DocumentContext: colours, fonts, the theme, the globals, computed values and navigation.

#include "DocumentContext.hpp"
#include "Engine.hpp"
#include "Limits.hpp"
#include "PropertyValues.hpp"
#include "affresco/format/App.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace affresco::format {

namespace {

constexpr std::size_t fallbackLimit = 8; ///< Fallback fonts one font may name.

/// Reads a font's "fallback": the files of the fonts it names, in order. A fallback's own fallbacks are not
/// followed, and its size is not used: its glyphs are drawn at the size of the font that names it.
/// @param fonts The "fonts" section.
/// @param font The font's entry.
/// @param path The entry's place, for errors.
/// @param base The directory the files are relative to.
/// @return The files; none without "fallback".
/// @throws DocumentError If it isn't a list of names of fonts in the section, or names more than eight.
std::vector<std::filesystem::path> fallbackFiles(const json& fonts, const json& font, const std::string& path,
                                                 const std::filesystem::path& base) {
	std::vector<std::filesystem::path> files;
	if(!font.contains("fallback")) return files;

	const std::string at = path + ".fallback";
	const json& names = font["fallback"];
	if(!names.is_array()) fail(at, "expected a list of font names, like [\"symbols\"]");
	if(names.size() > fallbackLimit) fail(at, "at most " + std::to_string(fallbackLimit) + " fallback fonts");

	for(std::size_t i = 0; i < names.size(); ++i) {
		const std::string place = at + "[" + std::to_string(i) + "]";
		const std::string name = string(names[i], place);
		if(!fonts.contains(name) || !fonts[name].is_object() || !fonts[name].contains("file"))
			fail(place, "unknown font '" + name + "'");
		files.push_back(base / string(fonts[name]["file"], "fonts." + name + ".file"));
	}
	return files;
}

/// Reads a font's "size": a number, or "@name" of a number token (in the base theme: fonts don't switch).
/// @param value The value.
/// @param path Its place, for errors.
/// @param tokens The number tokens.
/// @return The size.
/// @throws DocumentError If it is neither.
float fontSize(const json& value, const std::string& path, const NumberTable& tokens) {
	if(value.is_string() && value.get_ref<const std::string&>().starts_with('@')) {
		const auto it = tokens.find(std::string_view(value.get_ref<const std::string&>()).substr(1));
		if(it == tokens.end()) fail(path, "unknown number token '" + value.get<std::string>() + "'");
		return it->second.base;
	}
	return number(value, path);
}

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
      nodeLookup_([this](std::string_view id) { return node(id); }),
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
	      return engine_.lenses.items(address, part, locals, where);
      }) {
	if(baseDirectory_.empty()) return;
	images_.allowDirectory(baseDirectory_);
	images_.allowDirectory(format::notationAssets(baseDirectory_)); // nothing if there is no such folder
}

std::filesystem::path DocumentContext::imageFile(const json& value, const std::string& path) const {
	const std::filesystem::path file = baseDirectory_ / string(value, path);
	// A revision may change the path: it must not show a picture from anywhere on the disk
	if(!images_.allows(file))
		fail(path, "the file is outside the screen's folder and the folders the host allows: " + file.string());
	return file;
}

std::string DocumentContext::assetImage(const json& value, const std::string& path) {
	const std::string name = string(value, path).substr(assetScheme.size());
	const std::vector<AssetInfo> assets = engine_.versions.assets();
	const auto asset = std::ranges::find(assets, name, &AssetInfo::name);
	if(asset == assets.end()) fail(path, "no asset '" + name.substr(0, 100) + "'");
	if(!asset->type.starts_with("image/")) fail(path, "the asset '" + name + "' isn't a picture");
	std::string key = std::string(assetScheme) + asset->sha256;
	if(images_.named(key)) return key;
	const std::shared_ptr<const std::string> bytes = engine_.versions.assetBytes(name);
	if(!bytes) fail(path, "the asset '" + name + "' can't be read");
	try {
		images_.setNamed(key,
		                 Bitmap::decode({reinterpret_cast<const std::uint8_t*>(bytes->data()), bytes->size()}, {}));
	} catch(const std::exception& error) {
		fail(path, "the asset '" + name + "' doesn't decode: " + error.what());
	}
	return key;
}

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

void DocumentContext::readFonts(const json& doc, const NumberTable& numbers,
                                std::map<std::string, std::shared_ptr<const Font>, std::less<>>& fonts,
                                std::map<std::uint64_t, FontSource>& sources) {
	for(const auto& [name, value] : object(doc["fonts"], "fonts").items()) {
		const std::string path = "fonts." + name;
		object(value, path);
		if(!value.contains("file") || !value.contains("size")) fail(path, R"(a font needs "file" and "size")");

		const std::string file = (baseDirectory_ / string(value["file"], path + ".file")).string();
		const float size = fontSize(value["size"], path + ".size", numbers);
		const std::vector<std::filesystem::path> fallbacks = fallbackFiles(doc["fonts"], value, path, baseDirectory_);
		const FontStyle style{value.contains("bold") && boolean(value["bold"], path + ".bold"),
		                      value.contains("italic") && boolean(value["italic"], path + ".italic")};
		try {
			std::shared_ptr<const Font> font = fontCache_.load(file, size, fallbacks, style);
			sources[font->id()] = {file, fallbacks};
			fonts.emplace(name, std::move(font));
		} catch(const std::runtime_error& error) {
			fail(path, error.what());
		}
	}
}

// Throws, changing nothing, if a color or a font is invalid
void DocumentContext::readDerived() {
	const json& doc = engine_.versions.document();
	auto newColors = readColors(doc);
	auto newNumbers = readTokens(doc, newColors);
	decltype(fonts_) newFonts;
	decltype(fontSources_) newSources;
	// Read again only when they changed: compiling them is the costly part
	const auto languages = doc.find("languages");
	static const json noLanguages;
	const json& languagesSource = languages == doc.end() ? noLanguages : *languages;
	std::shared_ptr<const LanguageCatalog> newLanguages = languages_;
	if(languagesSource != languagesSource_)
		newLanguages = languagesSource.is_null() ? nullptr : LanguageCatalog::read(languagesSource);

	if(doc.contains("fonts")) readFonts(doc, newNumbers, newFonts, newSources);

	colors_ = std::move(newColors);
	numberTokens_ = std::move(newNumbers);
	fonts_ = std::move(newFonts);
	fontSources_ = std::move(newSources);
	languages_ = std::move(newLanguages);
	languagesSource_ = languagesSource;
	variants_.clear();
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
	               engine_.lenses.active() ? &lensCall_ : nullptr,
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

json DocumentContext::node(std::string_view id) const {
	const Panel* panel = engine_.window ? engine_.window->root().findById(id) : nullptr;
	if(!panel) return nullptr;
	const Rect& f = panel->frame();
	return {{"x", f.left}, {"y", f.top}, {"width", f.width()}, {"height", f.height()}, {"visible", panel->isShown()}};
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

MorphTiming DocumentContext::morphTiming() const {
	MorphTiming timing;
	if(const std::optional<float> ms = numberToken("kit.morphMs"); ms && std::isfinite(*ms))
		timing.ms = static_cast<int>(std::lround(std::clamp(*ms, 0.0f, 2000.0f)));
	return timing;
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

// Like CSS box-shadow: "x" and "y" move it and "blur" softens it
Shadow DocumentContext::shadow(const json& value, const std::string& path) const {
	Shadow result{.color = colors::black.withAlpha(0.25f)};
	for(const auto& [key, item] : object(value, path).items()) {
		const std::string at = std::format("{}.{}", path, key);
		if(key == "x") result.offset.x = finiteNumber(item, at);
		else if(key == "y") result.offset.y = finiteNumber(item, at);
		else if(key == "blur") result.blur = pixels(item, at);
		else if(key == "color") result.color = color(item, at);
		else fail(at, "unknown property (expected x, y, blur or color)");
	}
	return result;
}

std::shared_ptr<const Font> DocumentContext::findFont(std::string_view name) const {
	const auto it = fonts_.find(name);
	return it == fonts_.end() ? nullptr : it->second;
}

std::shared_ptr<const Font> DocumentContext::fontVariant(const Font* base, float pixelHeight, FontStyle style,
                                                         const std::string& at) {
	constexpr std::size_t variantLimit = 32;
	if(!base) {
		const auto found = fonts_.find("default");
		if(found == fonts_.end()) return nullptr;
		base = found->second.get();
	}
	const auto source = fontSources_.find(base->id());
	if(source == fontSources_.end()) return nullptr;
	if(pixelHeight == base->pixelHeight() && style == base->style())
		return fontCache_.load(source->second.file, pixelHeight, source->second.fallbacks, style);
	const std::string key = std::format("{}/{}/{}{}", base->id(), pixelHeight, style.bold, style.italic);
	if(const auto found = variants_.find(key); found != variants_.end()) return found->second;
	if(variants_.size() >= variantLimit)
		fail(at, std::format("at most {} sizes and styles of fonts in a document", variantLimit));
	try {
		auto font = fontCache_.load(source->second.file, pixelHeight, source->second.fallbacks, style);
		return variants_.emplace(key, std::move(font)).first->second;
	} catch(const std::runtime_error& error) {
		fail(at, error.what());
	}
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
	if(engine_.window) engine_.window->setLocaleRightToLeft(strings_.rightToLeft());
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
