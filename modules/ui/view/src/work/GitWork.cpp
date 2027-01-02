/// @file
/// The work of the expression functions of source control, gitStatus and gitBranches: the git grant's output
/// (services' GitOutput.hpp) read for a source control view.

#include "InterfaceWork.hpp"

#include <affresco/services/GitOutput.hpp>

#include <array>
#include <exception>

namespace affresco::format::detail {
namespace {

/// `gitStatus(output)`.
/// @param call [output].
/// @return services::readGitStatus()'s result, or null if the output isn't git's status or is over a limit.
Value gitStatus(const Call& call) {
	try {
		return Value::ownJson(services::readGitStatus(call[0].toText()));
	} catch(const std::exception&) {
		return {};
	}
}

/// `gitBranches(output)`.
/// @param call [output].
/// @return services::readGitBranches()'s result, or null if the output isn't git's branch list or is over a limit.
Value gitBranches(const Call& call) {
	try {
		return Value::ownJson(services::readGitBranches(call[0].toText()));
	} catch(const std::exception&) {
		return {};
	}
}

/// The functions this file works out.
constexpr auto table = std::to_array<FunctionWork>({
    {.name = "gitStatus", .apply = gitStatus},
    {.name = "gitBranches", .apply = gitBranches},
});

} // namespace

std::span<const FunctionWork> gitWork() noexcept { return table; }

} // namespace affresco::format::detail
