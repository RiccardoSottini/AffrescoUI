#pragma once

/// @file
/// format::SectionRegistry: the top-level sections a screen document can have, how each is checked, and which
/// grant capabilities.

#include "affresco/core/Json.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::format {

/// Checks a section's value.
/// @param value The value.
/// @param name The section's name, which is its place for errors.
/// @throws DocumentError If it is malformed; what() names the place.
using SectionValidator = void (*)(const json& value, const std::string& name);

/// One top-level section.
struct SectionType {
	std::string name;                    ///< Its key in the document.
	SectionValidator validate = nullptr; ///< Checks its value; null: anything goes (or the runtime checks it).
	/// Whether a document must have it ("version", "root"); the error then says what is missing.
	const char* missing = nullptr;
	bool capability =
	    false;          ///< It grants a capability (programs to talk to, files to write): a revision can't change it.
	bool listed = true; ///< Whether the catalog lists it under "sections".
	bool inDocument = true; ///< false for "include": merged when the file is read, so never in a live document.
};

/// The sections a screen document can have, in the order they are checked and listed.
///
/// Invariants: a name is registered once. builtInSections() fills one with registerBuiltInSections(), the definitions
/// coming from their own files, and shares it read-only. Callers: format::Rules (validate(), the capabilities in
/// checkChange()) and the runtime's catalog (sections()).
class SectionRegistry {
public:
	/// Adds a section after the others.
	/// @param section The section.
	/// @throws std::logic_error If one of that name is registered.
	void add(SectionType section);
	/// Checks a document's top-level sections: none unknown, the required ones there, each valid.
	/// @param document The document.
	/// @throws DocumentError If something is wrong; what() names the place.
	void validate(const json& document) const;
	/// Finds a section.
	/// @param name Its name.
	/// @return The section, or nullptr.
	[[nodiscard]] const SectionType* find(std::string_view name) const;
	/// Every section, in registration order.
	[[nodiscard]] const std::vector<SectionType>& sections() const noexcept { return sections_; }

private:
	std::vector<SectionType> sections_; ///< See sections().
};

/// Registers the built-in sections, in the order the catalog lists them (Sections.cpp).
/// @param registry The registry.
void registerBuiltInSections(SectionRegistry& registry);

/// The built-in sections, built once and shared: they never change, so every Rules and runtime reads the same.
/// @return The registry.
[[nodiscard]] std::shared_ptr<const SectionRegistry> builtInSections();

/// "channels": programs the screen talks to over local sockets; a capability (CapabilitySections.cpp).
/// @return The section.
[[nodiscard]] SectionType channelsSection();
/// "services": programs and folders the screen calls by method name; a capability (CapabilitySections.cpp).
/// @return The section.
[[nodiscard]] SectionType servicesSection();
/// "connections": servers the screen talks to over HTTP and WebSocket, and what it may ask them; a capability
/// (ConnectionSpec.cpp).
/// @return The section.
[[nodiscard]] SectionType connectionsSection();
/// "persist": state paths kept on disk; a capability (CapabilitySections.cpp).
/// @return The section.
[[nodiscard]] SectionType persistSection();
/// "devices": which state places every device an app is open on shares, and which each keeps; a capability
/// (DevicesSection.cpp, Devices.hpp).
/// @return The section.
[[nodiscard]] SectionType devicesSection();
/// "permissions": who may change what, and who reviews; a capability (CapabilitySections.cpp).
/// @return The section.
[[nodiscard]] SectionType permissionsSection();
/// "images": the images the screen edits, their tools and lowered limits; a capability (ImagesSection.cpp).
/// @return The section.
[[nodiscard]] SectionType imagesSection();
/// "audio": the sounds the screen plays and their sources (audio/AudioSection.cpp). Not a capability: a
/// revision may change it, within checkAudioChange(), and only the person accepts that (Rules::personLines()).
/// @return The section.
[[nodiscard]] SectionType audioSection();
/// "assets": the assets revisions brought, `name → {"type", "size", "sha256"}` (rules/AssetRules.cpp).
/// @return The section.
[[nodiscard]] SectionType assetsSection();
/// Refuses a change to the "audio" section beyond what a revision may do: a sound it adds or changes plays a
/// "file" (the screen's own, or an "asset:<name>" the document has, of a sound) or a "tone", never a "url" or a
/// host's "source" (rules/AssetRules.cpp).
/// @param before The document before.
/// @param after The document after.
/// @throws DocumentError If it goes beyond.
void checkAudioChange(const json& before, const json& after);

} // namespace affresco::format
