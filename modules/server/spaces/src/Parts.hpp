#pragma once

/// @file
/// What Spaces holds: the spaces, and who may reach which.

#include "Space.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace affresco::spaces {

/// What Spaces holds.
struct Spaces::Impl {
	/// Somebody let into a space.
	struct Entered {
		Space* space = nullptr; ///< Which.
		std::string name;       ///< What they name in it: `addPrep`.
	};
	/// What somebody may do about spaces themselves.
	struct Standing {
		server::Viewer now; ///< They, as the server sees them at this moment.
		bool owner = false; ///< Whether they review the server's own changes.
		bool whole = false; ///< Whether they act for themselves, with all their rights: no agent, no part of a grant.
		bool reads = false; ///< Whether they may read.
	};

	/// Who tried to begin a space of their own this hour.
	struct Beginning {
		std::int64_t hour = 0;                    ///< Which hour, since 1970.
		std::map<std::string, std::size_t> tries; ///< How often each tried.
	};

	server::Server& shared;                               ///< The server they stand beside.
	Options options;                                      ///< What they were handed.
	std::map<std::string, std::unique_ptr<Space>> spaces; ///< They, by key.
	std::uint64_t slots = 0;                              ///< The number given to a space last.
	std::vector<std::string> wrong;                       ///< What is wrong with where they come from.
	Beginning beginning;                                  ///< See mayBegin().

	/// The space of a role's people, opened if it isn't there. @param name The role. @return It, or nullptr: there is
	/// no such role, or there are too many spaces.
	Space* team(const std::string& name);
	/// Opens those of the folder and of the teams.
	void openTeams();
	/// Opens the kept ones of one person each.
	void openAlone();
	/// Opens one. @param whose Whose. @return It, or nullptr if there are too many.
	Space* open(Whose whose);
	/// Where one's database is. @param whose Whose. @return The file; empty in memory.
	[[nodiscard]] std::filesystem::path fileOf(const Whose& whose) const;
	/// What a name of a space means for somebody. @param viewer Who. @param space `kitchen`, `my`; the owner says
	/// `my/ana` too. @return Its key.
	[[nodiscard]] static std::string keyOf(const server::Viewer& viewer, const std::string& space);
	/// Whether somebody is one of a space's people. @param now They, as they are now. @param whose Whose it is.
	/// @return true if so.
	[[nodiscard]] bool isOf(const server::Viewer& now, const Whose& whose) const;
	/// Lets somebody in. @param viewer Who. @param name `kitchen/addPrep`.
	/// @return Where, or the refusal: the same whether there is no such space or it isn't theirs.
	[[nodiscard]] std::variant<Entered, server::Refusal> enter(const server::Viewer& viewer, const std::string& name);
	/// What somebody may do about spaces. @param viewer Who. @return It.
	[[nodiscard]] Standing standing(const server::Viewer& viewer) const;

	/// See Spaces::ask(). @param viewer Who. @param asked What, an object. @return The answer.
	[[nodiscard]] server::Answer answer(const server::Viewer& viewer, const json& asked);
	/// `list`. @param who Who asks. @return The answer.
	[[nodiscard]] server::Answer list(const Standing& who);
	/// One space, in short. @param space It. @return `{"space", "on", "runs", "version", ...}`.
	[[nodiscard]] static json shortly(Space& space);
	/// `show`. @param space Which. @return The answer.
	[[nodiscard]] static server::Answer show(Space& space);
	/// `change`. @param viewer Who. @param who They, now. @param asked What. @return The answer.
	[[nodiscard]] server::Answer change(const server::Viewer& viewer, const Standing& who, const json& asked);
	/// The space somebody would change. @param viewer Who. @param who They, now. @param name Its name.
	/// @return It; nullptr for their own, not there yet; or why they may not.
	[[nodiscard]] std::variant<Space*, server::Refusal> toChange(const server::Viewer& viewer, const Standing& who,
	                                                             const std::string& name);
	/// Counts a try to begin somebody's own space. @param person Who. @return false if the hour has had them all.
	[[nodiscard]] bool mayBegin(const std::string& person);
	/// Begins somebody's own space, if what it is to say can run. @param whose Whose. @param files What it is to say.
	/// @return It, empty; or why not.
	[[nodiscard]] std::variant<Space*, server::Refusal> begun(const Whose& whose, const Files& files);
	/// Why a space takes no change now. @param space Which. @param asked What, with the version it was made on.
	/// @return The refusal, if it takes none.
	[[nodiscard]] static std::optional<server::Refusal> unready(Space& space, const json& asked);
	/// Leaves a version for a space's people to accept. @param space Which. @param version It. @return The answer.
	[[nodiscard]] server::Answer proposed(Space& space, Version version) const;
	/// `accept`, `reject` and `restore`. @param space Which. @param who Who. @param asked What. @return The answer.
	[[nodiscard]] server::Answer decide(Space& space, const Standing& who, const json& asked) const;
	/// `restore`. @param space Which, kept. @param who Who. @param asked What. @return The answer.
	[[nodiscard]] server::Answer restore(Space& space, const Standing& who, const json& asked) const;
	/// What only a person does about a space. @param space Which. @param who Who. @param theirs Whether it is theirs.
	/// @param asked What. @return The answer.
	[[nodiscard]] server::Answer decided(Space& space, const Standing& who, bool theirs, const json& asked) const;
	/// `switch`. @param space Which. @param asked What. @return The answer.
	[[nodiscard]] static server::Answer switched(Space& space, const json& asked);
	/// `adopt`. @param space Which. @param asked What. @return The answer.
	[[nodiscard]] server::Answer adopt(Space& space, const json& asked) const;
	/// Makes a version the newest. @param space Which. @param version It. @return The answer.
	[[nodiscard]] static server::Answer land(Space& space, Version version);
};

/// The one refusal for what isn't there and what isn't one's own. @return It.
[[nodiscard]] server::Refusal noSuchSpace();

} // namespace affresco::spaces
