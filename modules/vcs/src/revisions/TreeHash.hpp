#pragma once

/// @file
/// @brief The tree of main's head kept as the text of each top-level section with the SHA-256 state before it, so a
/// commit that changed a few sections hashes its document (sha256(document.dump()), the tree its id covers) without
/// writing the others out again.

#include "affresco/core/Json.hpp"
#include "affresco/core/Sha256.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace affresco::vcs::detail {

/// @brief One document's text, section by section, and its tree. Owned by a Repository, used on its thread only.
///
/// The text is byte for byte what nlohmann's dump() writes: "{", then each member as dump() of its key, ':' and dump()
/// of its value, separated by ',', then "}". So the hash of the pieces in order is the hash of document.dump(),
/// and a section that didn't change has the text it had.
class TreeHash {
public:
	/// @brief A document whose text is longer is never kept: memory per repository stays at one ordinary document's
	/// text.
	static constexpr std::size_t largestKept = std::size_t{8} << 20u;

	/// @brief The tree of a document, written out in full; keeps its sections when it fits (an object, at most
	/// largestKept bytes), else forgets what it kept.
	/// @param document The document.
	/// @return sha256(document.dump()), as hex.
	/// @throws json::type_error As dump() does (text that isn't UTF-8).
	[[nodiscard]] std::string fill(const json& document);

	/// @brief The tree of a document that differs from the one kept only in some sections, writing out only those;
	/// what is kept then follows it.
	/// @param parentTree The tree of the document it was made from: what is kept is used only if it is that one.
	/// @param document The document.
	/// @param sections Its top-level sections that may differ (at least one).
	/// @return sha256(document.dump()), as hex; std::nullopt (nothing changed) if what is kept is another document,
	/// the keys aren't the same ones in the same order, or a section isn't one of them.
	/// @throws json::type_error As dump() does; what is kept is unchanged then.
	[[nodiscard]] std::optional<std::string> update(const std::string& parentTree, const json& document,
	                                                std::span<const std::string> sections);

	/// @brief Forgets what is kept.
	void clear() noexcept;

	/// @brief The tree of what is kept, or empty.
	[[nodiscard]] const std::string& tree() const noexcept { return tree_; }

	/// @brief Bytes of the document written out by the last fill() or update().
	[[nodiscard]] std::size_t serialized() const noexcept { return serialized_; }
	/// @brief Bytes of the document's text hashed by the last fill() or update().
	[[nodiscard]] std::size_t hashed() const noexcept { return hashed_; }

private:
	/// @brief A top-level section, as the document's text holds it.
	struct Section {
		std::string key;         ///< Its key.
		std::string text;        ///< Its text: ',' if it isn't the first, the key's text, ':', the value's text.
		sha256::Hasher before{}; ///< The hash of the text before it ("{" and the sections before).
	};

	/// @brief The text of a section.
	/// @param key Its key.
	/// @param value Its value.
	/// @param first Whether it is the first (no ',' before it).
	/// @return The text.
	[[nodiscard]] static std::string textOf(const std::string& key, const json& value, bool first);

	std::vector<Section> sections_; ///< The sections of the document kept, in order; empty when none is.
	std::string tree_;              ///< Its tree; empty when none is kept.
	std::size_t length_ = 0;        ///< The length of its text.
	std::size_t serialized_ = 0;    ///< See serialized().
	std::size_t hashed_ = 0;        ///< See hashed().
};

} // namespace affresco::vcs::detail
