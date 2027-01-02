/// @file
/// Expression functions of source control: the rows of gitStatus and gitBranches. The git grant's output is read by the
/// services module, so the interface gives their work (InterfaceParts.hpp).

#include "ExpressionFunctions.hpp"

#include <array>

namespace affresco::format::detail {
namespace {

/// The table.
constexpr auto table = std::to_array<Function>({
    {.name = "gitStatus",
	 .arguments = "output",
	 .about =
	     "The output of `git status --porcelain=v2 -z --branch --untracked-files=all` read: { branch: { head, oid, "
	     "upstream, ahead, behind }, files: [{ path, original, index, worktree, kind, staged, unstaged }] }, or "
	     "null if it isn't",
	 .takes = Takes::One,
	 .remark = "up to 10000 files"},
    {.name = "gitBranches",
	 .arguments = "output",
	 .about = "The output of `git for-each-ref --format=%(HEAD)%00%(refname:short) refs/heads/` read: { current, "
	          "branches: [{ id, label, current }] }, or null if it isn't",
	 .takes = Takes::One,
	 .remark = "up to 10000 branches"},
});

} // namespace

std::span<const Function> gitFunctions() { return table; }

} // namespace affresco::format::detail
