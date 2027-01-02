#pragma once

/// @file
/// format::Looks: what a document's values look like once drawn: its fonts, images, shadows and the pace of its morphs.

#include "DesignTokens.hpp"

#include "affresco/render/Font.hpp"
#include "affresco/render/FontCache.hpp"
#include "affresco/render/ImageCache.hpp"
#include "affresco/render/Morph.hpp"
#include "affresco/render/Painter.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

struct ViewEngine;

/// What the interface draws a document with, beside its colours and tokens (DocumentContext, which needs nothing that
/// draws). Main thread only.
class Looks {
public:
	/// The looks of an engine's document: none until read().
	/// @param engine The runtime; outlives this object.
	explicit Looks(ViewEngine& engine);

	/// Loads the fonts of a document's "fonts", changing nothing yet.
	/// @param document The document.
	/// @param numbers Its number tokens, for the sizes.
	/// @return What puts them in place, once the rest of the document is read too.
	/// @throws DocumentError If one is invalid or can't be loaded.
	[[nodiscard]] std::function<void()> read(const json& document, const NumberTable& numbers);

	/// Finds a font of "fonts".
	/// @param name The name.
	/// @return The font, or nullptr.
	[[nodiscard]] std::shared_ptr<const Font> findFont(std::string_view name) const;
	/// A font of "fonts" in another size or style (a bold run of rich text): its file and fallbacks, loaded
	/// through the font cache. A document has at most 32 variants, until its fonts change.
	/// @param base A font of "fonts", or nullptr for "default".
	/// @param pixelHeight The size.
	/// @param style The style.
	/// @param at Its place, for errors.
	/// @return The font, or nullptr if @p base isn't a font of "fonts".
	/// @throws DocumentError If the variants are used up, or the font can't load.
	[[nodiscard]] std::shared_ptr<const Font> fontVariant(const Font* base, float pixelHeight, FontStyle style,
	                                                      const std::string& at);
	/// Reads a "shadow": { "x", "y", "blur", "color" }, each optional.
	/// @param value The value.
	/// @param path Its place, for errors.
	/// @return The shadow.
	/// @throws DocumentError If it is malformed.
	[[nodiscard]] Shadow shadow(const json& value, const std::string& path) const;
	/// How long the document's morphs take: the number token `kit.morphMs` in the current theme (a document's
	/// own token of that name wins over the kit's), bounded to 0 to 2,000 milliseconds.
	/// @return The timing; MorphTiming's defaults when there is no such token or it isn't finite.
	[[nodiscard]] MorphTiming morphTiming() const;
	/// Where the screen's images come from: files of the allowed folders (the screen's own folder, and those the
	/// host allows), and images the host names.
	[[nodiscard]] ImageCache& images() noexcept { return images_; }
	[[nodiscard]] const ImageCache& images() const noexcept { return images_; } ///< @copydoc images()
	/// Reads an image's "file": relative to the screen's folder, inside an allowed folder.
	/// @param value The path.
	/// @param path Its place, for errors.
	/// @return The file.
	/// @throws DocumentError If it isn't text, or is outside the allowed folders.
	[[nodiscard]] std::filesystem::path imageFile(const json& value, const std::string& path) const;
	/// Reads an image's asset ("asset:<name>") of the version shown, and decodes its bytes into images() the
	/// first time (a named image, "asset:<sha256>": the same bytes decode once, whatever their name).
	/// @param value The reference.
	/// @param path Its place, for errors.
	/// @return The named image's name.
	/// @throws DocumentError If there is no such asset, it isn't a picture, or it doesn't decode.
	[[nodiscard]] std::string assetImage(const json& value, const std::string& path);

private:
	/// Fonts by name.
	using Fonts = std::map<std::string, std::shared_ptr<const Font>, std::less<>>;
	/// Where a font of "fonts" comes from, to load it in another size or style.
	struct FontSource {
		std::filesystem::path file;                   ///< Its file.
		std::vector<std::filesystem::path> fallbacks; ///< Its fallbacks' files.
	};
	/// Loads the fonts of "fonts" (read()).
	/// @param doc The document, which has "fonts".
	/// @param numbers The number tokens, for the sizes.
	/// @param fonts Gets each font, by name.
	/// @param sources Gets where each comes from, by Font::id().
	/// @throws DocumentError If one is invalid or can't be loaded.
	void readFonts(const json& doc, const NumberTable& numbers, Fonts& fonts,
	               std::map<std::uint64_t, FontSource>& sources);

	ViewEngine& engine_;                              ///< The runtime.
	Fonts fonts_;                                     ///< From "fonts".
	std::map<std::uint64_t, FontSource> fontSources_; ///< By Font::id(), for fonts_.
	Fonts variants_;                                  ///< See fontVariant(), by key.
	FontCache fontCache_; ///< By file, size and fallbacks: kept across revisions, within its bound.
	ImageCache images_;   ///< See images().
};

} // namespace affresco::format
