#pragma once

/// @file
/// detail::takeOut(): the three-way merge that takes a stretch of main's commits out of a later document while
/// keeping what came after it. The undo of an earlier commit (RepositoryUndo.cpp) and a view of the layers
/// (RepositoryLayers.cpp) both take commits out through it, so they agree on what "without it" means.

#include "affresco/core/Json.hpp"
#include "affresco/vcs/Merge.hpp"

#include <string>

namespace affresco::vcs::detail {

/// What takeOut() gives.
struct TakenOut {
	/// A data model the stretch changed that the later document changed too, by name, or "" if there is none. Its
	/// records follow its fields and its migrations, so it is never taken out part of the way: when it is set,
	/// nothing was merged and merged is empty.
	std::string model{};
	/// The later document without the stretch: what nothing later changed goes back to how it was before the
	/// stretch. Its conflicts are the parts later commits changed too ("main" is the later document's value,
	/// "proposal" the one from before the stretch); there the later value stays unless the options say otherwise.
	MergeResult merged{};
};

/// Takes a stretch of main's commits out of a later document: one three-way merge whose base is the document after
/// the stretch, one side the later document, and the other side the document before the stretch.
/// @param after The document after the stretch's last commit.
/// @param now The later document to take it out of (main's head, or what an earlier taking out left).
/// @param before The document before the stretch's first commit.
/// @param settle How the conflicts are settled: by default the later value stays; takeProposal takes the value
/// from before the stretch.
/// @return The merge, or the model that stops it.
[[nodiscard]] TakenOut takeOut(const json& after, const json& now, const json& before, const MergeOptions& settle = {});

} // namespace affresco::vcs::detail
