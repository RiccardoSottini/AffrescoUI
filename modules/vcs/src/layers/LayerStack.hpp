#pragma once

/// @file
/// vcs::Repository::LayerStack: main's commits grouped into layers (L2), worked out by one walk of main the first
/// time anyone asks and followed one commit at a time after, and the last view of them composed. Nothing here
/// rebuilds a document to list the layers, and nothing runs while nobody asks: the empty view never makes one.

#include "affresco/vcs/Repository.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace affresco::vcs {

namespace detail {
/// Hashes a layer's key whether it comes as a std::string or a std::string_view, so a lookup needn't copy it.
struct LayerKeyHash {
	using is_transparent = void; ///< Lets find() take a std::string_view.
	/// The key's hash.
	/// @param key The key.
	/// @return Its hash.
	[[nodiscard]] std::size_t operator()(std::string_view key) const noexcept {
		return std::hash<std::string_view>{}(key);
	}
};
} // namespace detail

/// main's commits grouped into layers, and the last composition of a view. Owned by its repository, on the thread
/// that owns the repository; it reads the repository's commits and never changes them.
struct Repository::LayerStack {
	/// A stretch of one layer's commits on main with no other layer's between them, by position on main.
	struct Run {
		std::size_t first = 0; ///< Its oldest commit's position.
		std::size_t last = 0;  ///< Its newest commit's position.
	};

	/// A layer of commits on main: the base, the person's gestures, the person's other commits, or an author's.
	struct Landed {
		LayerInfo info{};        ///< As layers() lists it, but for its counts, its time and why it can't be hidden.
		std::vector<Run> runs{}; ///< Its runs, oldest first.
		std::size_t commits = 0; ///< How many commits it holds.
		std::size_t newest = 0;  ///< Its newest commit's position.
		/// The first commit of it that changed a data model, by position, or 0 if none did (the base never counts).
		std::size_t modelChange = 0;
		std::size_t modelRun = 0; ///< The run that commit is in.
		std::string model{};      ///< The model it changed, by name; "" for the models as a whole.
	};

	/// The composition of a view, and what it was composed from.
	struct Composed {
		std::string head{};                  ///< main's head then.
		std::vector<std::string> hidden{};   ///< The view's hidden layers.
		std::vector<int> shown{};            ///< The view's shown proposals.
		std::vector<std::string> branches{}; ///< Each shown proposal's base and head then, in turn.
		LayerComposition composition{};      ///< What it gave.
	};

	std::vector<Landed> landed{}; ///< The layers of commits, by first commit on main.
	/// Each of them by key, as a position in landed.
	std::unordered_map<std::string, std::size_t, detail::LayerKeyHash, std::equal_to<>> byKey{};
	std::vector<std::size_t> layerAt{}; ///< The layer of each commit on main, by position.
	std::string walked{};               ///< The last commit walked: main_[layerAt.size() - 1].
	std::optional<Composed> composed{}; ///< The last view composed, if it is still worth keeping.

	struct Composer; ///< Composes one view (RepositoryLayers.cpp).

	/// The repository's stack, made the first time anyone asks, and followed up to main's head.
	/// @param repository The repository.
	/// @return It.
	[[nodiscard]] static LayerStack& followed(const Repository& repository);
	/// Composes a view: the last composition when nothing it was composed from changed, else a new one (Composer).
	/// @param repository The repository.
	/// @param view The view: something hidden or shown.
	/// @return The composition, or why there is none.
	/// @throws DocumentError If a document can't be rebuilt: the history is damaged.
	[[nodiscard]] LayerComposition compose(const Repository& repository, const LayerView& view);
	/// Walks the commits main gained since the last call; walks it all again when main is no longer the one walked
	/// (a history loaded, an import or a commit taken back).
	/// @param repository The repository.
	void follow(const Repository& repository);
	/// Adds the commit at a position on main to its layer.
	/// @param repository The repository.
	/// @param position The position, right after the last one walked.
	void step(const Repository& repository, std::size_t position);
	/// Finds the layer a commit belongs to, adding it when it is the first commit of it.
	/// @param repository The repository.
	/// @param commit The commit, on main.
	/// @return Its position in landed.
	[[nodiscard]] std::size_t layerOf(const Repository& repository, const Commit& commit);
	/// Tells why a layer of commits can't be hidden.
	/// @param layer The layer.
	/// @return Why ("revision 7 changed the data model 'cards'"), or "" if it can be.
	[[nodiscard]] static std::string whyKept(const Landed& layer);
	/// Lists the layers of commits as layers() gives them.
	/// @param repository The repository.
	/// @return Them, bottom first.
	[[nodiscard]] std::vector<LayerInfo> listLanded(const Repository& repository) const;
};

/// Test-only hooks: nothing in a document, a revision, a channel or MCP reaches them.
namespace testing {

/// What composing views of layers did, counted since the counts were last cleared.
struct LayerWork {
	std::size_t walked = 0;   ///< Commits of main walked to group them into layers.
	std::size_t merges = 0;   ///< Three-way merges run: one per stretch taken out, one per proposal shown.
	std::size_t rebuilt = 0;  ///< Documents rebuilt from a snapshot and deltas.
	std::size_t composed = 0; ///< Views composed, not taken from the last composition.
};

/// The work counted so far.
/// @return It.
[[nodiscard]] LayerWork layerWork() noexcept;
/// Clears the counts.
void clearLayerWork() noexcept;

} // namespace testing

namespace detail {
/// The counts testing::layerWork() reads, for the code that does the work to add to.
/// @return Them.
[[nodiscard]] testing::LayerWork& layerWorkCounts() noexcept;
} // namespace detail

} // namespace affresco::vcs
