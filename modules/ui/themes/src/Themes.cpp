/// @file
/// The shipped kits and themes (Themes.hpp): the embedded files, built into one ComponentLibrary.

#include "affresco/themes/Themes.hpp"

#include "Kits.hpp"

#include <affresco/core/Json.hpp>

#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace affresco::themes {

namespace {

/// The library made of what is embedded: the kits as the build made them, or their files, built here (Kits.hpp).
class EmbeddedLibrary final : public ComponentLibrary {
public:
	/// Reads every embedded file.
	/// @throws DocumentError If one is malformed or two define one name.
	EmbeddedLibrary() {
		json kits = builtKits(embeddedFiles());
		components_ = std::move(kits["components"]);
		tokens_ = std::move(kits["tokens"]);
		for(const auto& [name, definition] : components_.items()) byName_.emplace(name, &definition);
		for(const auto& [name, token] : tokens_.items()) {
			const bool colour = token.contains("dark");
			plain_[name] = colour ? token["dark"] : token.value("value", json(0));
			themed_[name] =
			    colour ? json{{"dark", token["dark"]}, {"light", token.value("light", token["dark"])}} : plain_[name];
		}
	}

	/// @copydoc affresco::ComponentLibrary::component
	[[nodiscard]] const json* component(std::string_view name) const override {
		const auto found = byName_.find(name);
		return found == byName_.end() ? nullptr : found->second;
	}

	/// @copydoc affresco::ComponentLibrary::components
	[[nodiscard]] const json& components() const override { return components_; }
	/// @copydoc affresco::ComponentLibrary::tokens
	[[nodiscard]] const json& tokens() const override { return tokens_; }
	/// @copydoc affresco::ComponentLibrary::tokenDefaults
	[[nodiscard]] const json& tokenDefaults(bool themed) const override { return themed ? themed_ : plain_; }

private:
	json components_ = json::object(); ///< Name → definition.
	json tokens_ = json::object();     ///< Name → {dark, light, about} or {value, about}.
	json plain_ = json::object();      ///< tokenDefaults(false).
	json themed_ = json::object();     ///< tokenDefaults(true).
	/// Each component by name, found in log time (a use looks its component up each time it is built).
	std::map<std::string, const json*, std::less<>> byName_;
};

} // namespace

const ComponentLibrary& library() {
	static const EmbeddedLibrary made;
	return made;
}

void install() { installComponentLibrary(&library()); }

} // namespace affresco::themes
