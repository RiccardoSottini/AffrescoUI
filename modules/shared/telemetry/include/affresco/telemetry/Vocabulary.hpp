#pragma once

/// @file
/// telemetry::Vocabulary: the names a program gives telemetry when it is built. A span can hold nothing else.

#include "affresco/telemetry/Words.hpp"

#include <affresco/core/Json.hpp>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace affresco::telemetry {

class Vocabulary;

/// One of a program's definitions. Only its Vocabulary makes one, so it can't carry an id, an argument or a text.
class Definition {
public:
	/// No definition.
	Definition() = default;
	/// Whether it is a definition. @return false for none.
	[[nodiscard]] explicit operator bool() const noexcept { return at_ != none; }
	/// In the program's order, none last; equal when they are the same definition of the same program.
	auto operator<=>(const Definition&) const = default;

private:
	friend class Vocabulary;
	static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max(); ///< No definition's place.
	/// The definition at a place. @param at The place.
	explicit Definition(std::uint32_t at) noexcept : at_(at) {}
	std::uint32_t at_ = none; ///< Its place in the vocabulary.
};

/// One of a program's roles. Only its Vocabulary makes one.
class Role {
public:
	/// Nobody's role: nobody is signed in, or the server acts by itself.
	Role() = default;
	/// Whether it is a role. @return false for nobody's.
	[[nodiscard]] explicit operator bool() const noexcept { return at_ != 0; }
	/// Equal when they are the same role of the same program.
	bool operator==(const Role&) const = default;
	/// Its place among the program's roles. @return From 1; 0 for nobody's.
	[[nodiscard]] std::size_t place() const noexcept { return at_; }

private:
	friend class Vocabulary;
	/// The role at a place. @param at The place, from 1.
	explicit Role(std::uint16_t at) noexcept : at_(at) {}
	std::uint16_t at_ = 0; ///< See place().
};

/// A definition as the program gives it.
struct Named {
	Sort sort = Sort::function;         ///< What it is.
	std::string owner;                  ///< The connection of an operation, the workflow of a step; else empty.
	std::string name;                   ///< Its name, as contracts write it.
	std::string sentence;               ///< Its sentence.
	std::string file;                   ///< The file it is written in, for log lines.
	std::vector<std::string> refusedBy; ///< The rules and middleware that may refuse a call to it.
};

/// What a program gives when it is built.
struct ProgramNames {
	std::string server;                     ///< The server's name.
	std::string commit;                     ///< The commit it was built from, as traces show it.
	std::vector<Named> definitions;         ///< Every definition that runs or logs.
	std::vector<std::string> roles;         ///< The roles a viewer may have.
	std::vector<Binding> served;            ///< The bindings it answers on.
	std::vector<std::string> privateFields; ///< The fields marked `:private`, dropped from log lines by name.
};

/// A program's names, checked and fixed: made when the program is built, shared by everything that watches it run.
class Vocabulary {
public:
	static constexpr std::size_t maxDefinitions = 20000;  ///< The most definitions.
	static constexpr std::size_t maxRoles = 256;          ///< The most roles.
	static constexpr std::size_t maxNameBytes = 128;      ///< The longest name, commit or role.
	static constexpr std::size_t maxSentenceBytes = 1000; ///< The longest sentence.

	/// Checks the names and keeps them.
	/// @param names The names.
	/// @throws DocumentError If a name is empty, too long, holds a space or a control character, or is given twice, if
	/// refusedBy names no rule or middleware, or if there are too many.
	explicit Vocabulary(ProgramNames names);

	/// Finds a definition.
	/// @param sort What it is.
	/// @param name Its name.
	/// @param owner Its connection or its workflow, if it has one.
	/// @return It, or none.
	[[nodiscard]] Definition find(Sort sort, std::string_view name, std::string_view owner = {}) const;
	/// Finds a role. @param name Its name. @return It, or nobody's.
	[[nodiscard]] Role role(std::string_view name) const;

	/// What the program gave for a definition. @param definition It. @return It, or nullptr for none.
	[[nodiscard]] const Named* named(Definition definition) const noexcept;
	/// A definition's name, with its owner's: "placeOrder", "printer.print".
	/// @param definition It.
	/// @return The name; empty for none.
	[[nodiscard]] std::string_view name(Definition definition) const noexcept;
	/// A role's name. @param role It. @return The name; empty for nobody's.
	[[nodiscard]] std::string_view name(Role role) const noexcept;
	/// The rules and middleware that may refuse a definition. @param definition It. @return Them, in the order given.
	[[nodiscard]] const std::vector<Definition>& refusers(Definition definition) const noexcept;
	/// Every definition, in the order given. @return Them.
	[[nodiscard]] std::vector<Definition> definitions() const;
	/// Whether a field is marked `:private` anywhere in the program. @param field Its name. @return true if so.
	[[nodiscard]] bool isPrivate(const std::string& field) const { return private_.contains(field); }

	/// The server's name. @return It.
	[[nodiscard]] const std::string& server() const noexcept { return names_.server; }
	/// The commit it was built from. @return It.
	[[nodiscard]] const std::string& commit() const noexcept { return names_.commit; }
	/// The roles' names. @return Them, a role's at its place() less one.
	[[nodiscard]] const std::vector<std::string>& roles() const noexcept { return names_.roles; }
	/// The bindings it answers on. @return Them.
	[[nodiscard]] const std::vector<Binding>& served() const noexcept { return names_.served; }

private:
	/// Adds the definition at a place to the index. @param at The place. @throws DocumentError See the constructor.
	void index(std::uint32_t at);
	/// Finds what refusedBy names. @param named The definition. @return The rules and middleware.
	/// @throws DocumentError If one is unknown.
	[[nodiscard]] std::vector<Definition> resolve(const Named& named) const;

	ProgramNames names_;                                           ///< What the program gave.
	std::vector<std::string> qualified_;                           ///< Each definition's name(), in order.
	std::vector<std::vector<Definition>> refusers_;                ///< Each definition's refusers(), in order.
	std::map<std::pair<Sort, std::string>, std::uint32_t> places_; ///< Where a sort's name is.
	std::unordered_set<std::string> private_;                      ///< See isPrivate().
};

} // namespace affresco::telemetry
