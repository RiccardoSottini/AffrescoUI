#pragma once

/// @file
/// format::checkMaterialsSection(), materialProblem(), resolveMaterial(), elevationShadow(), contrastRatio(): the
/// "materials" section and a node's "material", a name, `{"use": name, ...}` or null.
///
/// A material is `{base, tint, blur, saturation, refraction, rim, grain, elevation, mass, bounce, friction, about}`:
/// its base kind (glass, paper, metal or matte) gives every value it leaves out. A name is looked up in the
/// document's materials, then in the kit's (ComponentLibrary::material()). Values are checked when the document is
/// read and by the checker, and clamped where they are applied (MaterialLook::clamped(), Weight::clamped()).

#include "affresco/core/Json.hpp"
#include "affresco/render/Material.hpp"
#include "affresco/render/Painter.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::format {

class DocumentContext;

/// The most materials a document defines.
inline constexpr std::size_t mostMaterials = 64;
/// The most keys of one material.
inline constexpr std::size_t mostMaterialKeys = 16;
/// The most bytes of a material's name.
inline constexpr std::size_t mostMaterialNameBytes = 64;
/// The least contrast between text and the material it is on, over a black and over a white backdrop.
inline constexpr float leastMaterialContrast = 4.5f;

/// One number of a material: its key, its range, and the member of the look or of the weight it sets.
struct MaterialNumber {
	std::string_view key;                 ///< "blur".
	float low = 0.0f;                     ///< Its least value.
	float high = 0.0f;                    ///< Its greatest value.
	float MaterialLook::* look = nullptr; ///< The look's member it sets, or nullptr for a weight's.
	float Weight::* weight = nullptr;     ///< The weight's member it sets, or nullptr for a look's.
};

/// A material as it is applied: its look and its weight.
struct AppliedMaterial {
	MaterialLook look{}; ///< Given to Panel::setMaterial().
	Weight weight{};     ///< Given to Panel::setWeight() and to the morph's spring.
};

/// How a material is written: what its keys may be.
enum class MaterialForm : std::uint8_t {
	Definition, ///< An entry of "materials": `base` required, `about` allowed.
	Tuning,     ///< A node's `{"use": name, ...}`: `use` required, then values.
};

/// Every number a material has, in the order of the reference.
/// @return The numbers: blur, saturation, refraction, rim, grain, elevation, mass, bounce and friction.
[[nodiscard]] std::span<const MaterialNumber> materialNumbers() noexcept;

/// One number of a material by its key.
/// @param key "blur".
/// @return Its number (materialNumbers()), or nullptr if no number has that key.
[[nodiscard]] const MaterialNumber* materialNumber(std::string_view key) noexcept;
/// Whether a text can name a material: a letter or '_', then letters, digits, '_' and '-', at most
/// mostMaterialNameBytes bytes.
/// @param name The text.
/// @return true if it can.
[[nodiscard]] bool validMaterialName(std::string_view name);

/// A base kind by name.
/// @param base "glass", "paper", "metal" or "matte".
/// @return Its kind, or std::nullopt for another name.
[[nodiscard]] std::optional<MaterialKind> materialKind(std::string_view base);

/// What a base kind gives the values a material leaves out.
/// @param kind The kind.
/// @return Its look (its tint is MaterialLook's: the caller gives the kind's tint token) and its weight.
[[nodiscard]] AppliedMaterial baseMaterial(MaterialKind kind);

/// The kit colour token a base kind's tint comes from when a material names none.
/// @param kind The kind.
/// @return "kit.glassTint" for glass, "kit.surface" for the others.
[[nodiscard]] std::string_view baseTintToken(MaterialKind kind) noexcept;

/// The first problem of one material's keys and values.
/// @param material The material, as written.
/// @param form Whether it is a definition or a node's tuning.
/// @return {the place after the material's own (".blur", or "" for the material), what is wrong}, or std::nullopt
/// if it is well formed. A value that is an expression ("{{...}}") is left to the runtime.
[[nodiscard]] std::optional<std::pair<std::string, std::string>> materialProblem(const json& material,
                                                                                 MaterialForm form);

/// Checks the "materials" section: at most mostMaterials, each name valid (validMaterialName()) and each material
/// well formed (materialProblem()).
/// @param value The section's value.
/// @param name The section's name, its place for errors.
/// @throws DocumentError If it is malformed; what() names the place ("materials.pane.blur").
void checkMaterialsSection(const json& value, const std::string& name);

/// Finds a material: the document's own, else the kit's.
/// @param document The document.
/// @param name Its name.
/// @return Its definition, or nullptr if neither has it.
[[nodiscard]] const json* findMaterial(const json& document, std::string_view name);

/// The kit's materials as a SCREEN_FORMAT.md table: name, base, values, and what each is for.
/// @return The table, its header first.
[[nodiscard]] std::string kitMaterialTable();

/// Resolves a node's "material" into what is applied, every value clamped.
/// @param document The document context: its materials, colours and tokens.
/// @param value The value, evaluated: a name, `{"use": name, ...}` or null.
/// @param at Its place, for errors.
/// @return The material, or std::nullopt for null.
/// @throws DocumentError If it names no material or is malformed.
[[nodiscard]] std::optional<AppliedMaterial> resolveMaterial(const DocumentContext& document, const json& value,
                                                             const std::string& at);

/// The shadow an elevation casts: away from the light, by elevation / tan(height), blurred by the elevation.
/// @param elevation How high the part stands, in pixels (clamped to 0 to materialLimits::maxElevation).
/// @param light The light (clamped).
/// @return The shadow; none (transparent) for an elevation of 0.
[[nodiscard]] Shadow elevationShadow(float elevation, const Light& light);

/// The contrast of text on a tint laid over a backdrop, as WCAG measures it.
/// @param text The text's colour (laid over the tinted backdrop by its alpha).
/// @param tint The material's tint (laid over the backdrop by its alpha).
/// @param backdrop What is behind, opaque.
/// @return The ratio, 1 to 21.
[[nodiscard]] float contrastRatio(Color text, Color tint, Color backdrop);

} // namespace affresco::format
