#pragma once

/// @file
/// An app as version control keeps it: the server's source with its clients', and what its rules judge (RFC 0009
/// section 10).

#include <affresco/core/DocumentRules.hpp>
#include <affresco/core/Json.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Program.hpp>

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::change {

/// The bounds of one revision, checked before any of it is applied.
struct RevisionLimits {
	static constexpr std::size_t places = 512;            ///< Definitions and values it sets or removes.
	static constexpr std::size_t bytes = 1U << 20U;       ///< All of it, as JSON.
	static constexpr std::size_t message = 2000;          ///< Its message, in bytes.
	static constexpr std::size_t clientBytes = 4U << 20U; ///< The clients of an app, as JSON.
};

/// An app as it is versioned: the server's source, and its clients' under their names.
/// @param server The server's document (server::readServer()).
/// @param clients `{name: document}`.
/// @return `{"format", "version", "program", "clients"}`.
[[nodiscard]] json appOf(const json& server, const json& clients = json::object());

/// An agent as the author of a change: with whom it acts for, since anyone may give their agent any name.
/// @param viewer The agent, signed in. @return `agent/assistant of anna`.
[[nodiscard]] std::string agentOf(const server::Viewer& viewer);

/// The person behind an author. @param author `agent/assistant of anna`, `owner/anna`. @return `anna`.
[[nodiscard]] std::string_view personOf(std::string_view author);

/// Who a change is by, as the permissions name them: `agent/assistant of anna`, `owner/anna`. It comes from the
/// connection; no message can say it.
/// @param viewer Who is signed in, with their roles.
/// @param document The app, whose permissions say which roles may change it.
/// @return The author; std::nullopt when no permission names a role of theirs: they change nothing.
[[nodiscard]] std::optional<std::string> authorOf(const server::Viewer& viewer, const json& document);

/// Turns a revision's places, as they are written on the wire, into what version control applies.
///
/// `set` puts a definition's text or a client's value at an address (`/server/program/menu/models.lisp/dishes`,
/// `/clients/guest/program/menu.lisp/dish-row`), and null takes it out; `remove` lists what to take out. Nothing else
/// is in a revision: what it could do besides (steps to run, files, the records themselves) is refused by its name.
/// @param revision The revision.
/// @param document The app now: what is there already is replaced, what isn't is added with the folders above it.
/// @return A JSON Patch.
/// @throws DocumentError If it is malformed or too large.
[[nodiscard]] json patchOf(const json& revision, const json& document);
/// The places a patch touches, as the wire writes them. @param patch It. @return The addresses.
[[nodiscard]] std::vector<std::string> addressesOf(const json& patch);

/// What version control asks about an app. A rule is judged by what a change does: it sees the app as it is built, each
/// definition with its text and a hash of all the code it reaches, so changing a function that a rule calls is changing
/// the rule. The permissions themselves are changed by no revision.
class AppRules final : public DocumentRules {
public:
	void validate(const json& document) const override;
	[[nodiscard]] std::optional<std::string> findNode(const json& /*document*/,
	                                                  std::string_view /*id*/) const override {
		return std::nullopt;
	}
	[[nodiscard]] bool severalAuthors() const override { return true; }
	[[nodiscard]] bool sameAuthor(std::string_view one, std::string_view other) const override;
	[[nodiscard]] Permissions permissions(const json& document) const override;
	[[nodiscard]] std::optional<json> built(const json& document) const override;
	void checkChange(const json& before, const json& after) const override;
	void checkRevision(const json& patch) const override;

	/// The program of an app's document, built once for each. @param document The app as versioned.
	/// @return It. @throws server::ProgramError If it can't run.
	[[nodiscard]] std::shared_ptr<const server::Program> program(const json& document) const;

private:
	/// The programs built last, by the digest of their source: a change is judged several times over.
	mutable std::deque<std::pair<std::string, std::shared_ptr<const server::Program>>> programs_;
};

} // namespace affresco::change
