#pragma once

/// @file
/// The values a walk tries: few for each type, the smallest and the largest, and every record there is for a reference.

#include "Ground.hpp"

#include <affresco/server/Program.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace affresco::evidence {

/// How many values are tried.
enum class Breadth : std::uint8_t {
	Plain, ///< The plainest one of each type, and every record for a reference: to go far.
	Wide   ///< A handful, the smallest and the largest among them.
};

/// Values for a type. @param type The type. @param world The records references may name. @param now The time.
/// @param breadth How many. @return At most a handful, the plainest first; none for a reference to a model with no
/// record.
[[nodiscard]] std::vector<json> valuesOf(const data::Field& type, const World& world, std::int64_t now,
                                         Breadth breadth = Breadth::Wide);

/// The arguments a command is tried with: every combination of values when they are few, else the plainest ones with
/// one argument changed at a time. @param arguments What it takes. @param world The records. @param now The time.
/// @param breadth How many values of each. @return They; none if a required one has no value.
[[nodiscard]] std::vector<json> argumentsFor(const std::vector<server::Argument>& arguments, const World& world,
                                             std::int64_t now, Breadth breadth);

/// Who a walk plays: the viewers of the cases, and for each role somebody else of it.
/// @param program The program. @param cases The cases' viewers.
/// @return At most two for each role.
[[nodiscard]] std::vector<server::Viewer> viewersFor(const server::Program& program,
                                                     const std::vector<server::Viewer>& cases);

/// One record of each model, with the plainest values, for a program nobody wrote a case for.
/// @param program The program. @param now The time. @return A case's `:given`.
[[nodiscard]] json plainRecords(const server::Program& program, std::int64_t now);

} // namespace affresco::evidence
