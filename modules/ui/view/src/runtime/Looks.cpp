/// @file
/// format::Looks: a document's fonts, images, shadows and the pace of its morphs.

#include "Looks.hpp"
#include "PropertyValues.hpp"
#include "ViewEngine.hpp"

#include "affresco/core/Assets.hpp"
#include "affresco/format/App.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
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

} // namespace

Looks::Looks(ViewEngine& engine) : engine_(engine) {
	const std::filesystem::path& folder = engine_.document.baseDirectory();
	if(folder.empty()) return;
	images_.allowDirectory(folder);
	images_.allowDirectory(notationAssets(folder)); // nothing if there is no such folder
}

std::function<void()> Looks::read(const json& document, const NumberTable& numbers) {
	Fonts fonts;
	std::map<std::uint64_t, FontSource> sources;
	if(document.contains("fonts")) readFonts(document, numbers, fonts, sources);
	return [this, fonts = std::move(fonts), sources = std::move(sources)] mutable {
		fonts_ = std::move(fonts);
		fontSources_ = std::move(sources);
		variants_.clear();
	};
}

std::filesystem::path Looks::imageFile(const json& value, const std::string& path) const {
	const std::filesystem::path file = engine_.document.baseDirectory() / string(value, path);
	// A revision may change the path: it must not show a picture from anywhere on the disk
	if(!images_.allows(file))
		fail(path, "the file is outside the screen's folder and the folders the host allows: " + file.string());
	return file;
}

std::string Looks::assetImage(const json& value, const std::string& path) {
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

void Looks::readFonts(const json& doc, const NumberTable& numbers, Fonts& fonts,
                      std::map<std::uint64_t, FontSource>& sources) {
	for(const auto& [name, value] : object(doc["fonts"], "fonts").items()) {
		const std::string path = "fonts." + name;
		object(value, path);
		if(!value.contains("file") || !value.contains("size")) fail(path, R"(a font needs "file" and "size")");

		const std::string file = (engine_.document.baseDirectory() / string(value["file"], path + ".file")).string();
		const float size = fontSize(value["size"], path + ".size", numbers);
		const std::vector<std::filesystem::path> fallbacks =
		    fallbackFiles(doc["fonts"], value, path, engine_.document.baseDirectory());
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

MorphTiming Looks::morphTiming() const {
	MorphTiming timing;
	if(const std::optional<float> ms = engine_.document.numberToken("kit.morphMs"); ms && std::isfinite(*ms))
		timing.ms = static_cast<int>(std::lround(std::clamp(*ms, 0.0f, 2000.0f)));
	return timing;
}

// Like CSS box-shadow: "x" and "y" move it and "blur" softens it
Shadow Looks::shadow(const json& value, const std::string& path) const {
	Shadow result{.color = colors::black.withAlpha(0.25f)};
	for(const auto& [key, item] : object(value, path).items()) {
		const std::string at = std::format("{}.{}", path, key);
		if(key == "x") result.offset.x = finiteNumber(item, at);
		else if(key == "y") result.offset.y = finiteNumber(item, at);
		else if(key == "blur") result.blur = pixels(item, at);
		else if(key == "color") result.color = engine_.document.color(item, at);
		else fail(at, "unknown property (expected x, y, blur or color)");
	}
	return result;
}

std::shared_ptr<const Font> Looks::findFont(std::string_view name) const {
	const auto it = fonts_.find(name);
	return it == fonts_.end() ? nullptr : it->second;
}

std::shared_ptr<const Font> Looks::fontVariant(const Font* base, float pixelHeight, FontStyle style,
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

} // namespace affresco::format
