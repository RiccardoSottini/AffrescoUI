#pragma once

/// @file
/// Grants as a server judges them (RFC 0009 section 9): what a viewer who came with a grant may do of what their roles
/// may. Who keeps and signs grants implements Grants; the server asks it on every call, so nothing is decided once.

#include <affresco/server/Definition.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

class Program;

/// How many grants deep a chain goes: the first one, and those it was handed on through.
inline constexpr std::size_t maxGrants = 8;

/// One grant of a chain: how it narrows the one before it. It can't widen: a call must pass every link.
struct Link {
	std::string grant;                        ///< Its name, for the record of what it was used for.
	std::string to;                           ///< Who holds it: `table-7`, `agent/assistant`.
	std::string by;                           ///< Who gave it; "" for whoever runs the server.
	std::vector<std::string> roles;           ///< Only these roles; none: it says nothing about them.
	std::optional<std::set<std::string>> may; ///< Only `read` and these commands, if it says.
	std::optional<Condition> when;            ///< Only the records where this holds, among those of the models in `on`.
	std::set<std::string> on;                 ///< The models `when` is about: a program that lacks one stops the grant.
};

/// A chain of grants that stands, from the first to the one that was shown.
struct Standing {
	std::vector<Link> links; ///< They: 1 to maxGrants.
	std::int64_t until = 0;  ///< When the first of them ends, in ms since 1970; 0: never.
	bool counted = false;    ///< Whether one of them allows only so many runs.

	/// Whether every link lets something be done. @param action `read`, or a command's name. @return true if so.
	[[nodiscard]] bool allows(std::string_view action) const noexcept;
	/// Whether a program still has what the links are about: a condition on a field that is gone would hold nothing
	/// back.
	/// @param program The program. @return true if so.
	[[nodiscard]] bool fits(const Program& program) const;
	/// Who acts through whom, for the journal. @return `[{"grant", "to", "by"}]`, the first grant first.
	[[nodiscard]] json chain() const;
	/// What the links hold back besides roles: viewers alike in it are given the same answers. @return A text; "" if
	/// they hold nothing back.
	[[nodiscard]] std::string narrows() const;
};

/// Who keeps the grants. Asked from the server's thread.
class Grants {
public:
	Grants() = default;
	virtual ~Grants() = default;
	Grants(const Grants&) = delete;
	Grants& operator=(const Grants&) = delete;
	Grants(Grants&&) = delete;
	Grants& operator=(Grants&&) = delete;

	/// The chain a grant ends, as it stands now. @param grant Viewer::grant. @param now The time, in ms since 1970.
	/// @return It; nullptr if any of it has ended, was taken back, or isn't what was signed.
	[[nodiscard]] virtual std::shared_ptr<const Standing> standing(const std::string& grant, std::int64_t now) = 0;
	/// Counts a run against every link that allows only so many, before it runs. @param grant Viewer::grant.
	/// @return false, with nothing counted, if one of them has none left.
	[[nodiscard]] virtual bool spend(const std::string& grant) = 0;
	/// Counts a run no more: it was refused, and wrote nothing. @param grant Viewer::grant.
	virtual void giveBack(const std::string& grant) = 0;
	/// A number that changes when a grant is taken back, by any process. @return It.
	[[nodiscard]] virtual std::int64_t endings() = 0;
};

/// Reads the condition of a grant's `:when`, which holds no code: it must be in the small form (RFC 0009 section 3.5),
/// about `it` and `viewer`.
/// @param text It: `(<= it.total 6000)`. Untrusted.
/// @return It.
/// @throws DocumentError If it isn't one.
[[nodiscard]] Condition readCondition(const std::string& text);
/// Reads a grant as a person writes it: `(grant "What it is for." :to agent/assistant :may [read placeOrder] :when (<=
/// it.total 6000) :until "2027-01-16T03:00:00Z" :runs 10)`. Whether it may be given isn't looked at.
/// @param text It. Untrusted.
/// @return `{"about", "to", "roles", "may", "when", "until", "runs"}`, those it says; `when` is its text.
/// @throws DocumentError If it isn't one.
[[nodiscard]] json readGrantForm(std::string_view text);
/// The models a condition can be asked of: those with every field it begins at. @param program The program.
/// @param condition It. @return They.
[[nodiscard]] std::set<std::string> modelsOf(const Program& program, const Condition& condition);

} // namespace affresco::server
