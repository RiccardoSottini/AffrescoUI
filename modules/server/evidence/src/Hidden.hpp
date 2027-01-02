#pragma once

/// @file
/// Private fields kept out of what is recorded and compared.

#include <affresco/server/Answer.hpp>
#include <affresco/server/Program.hpp>

#include <set>
#include <string>

namespace affresco::evidence {

/// The names of a model's private fields. @param program The program. @param model The model. @return They.
[[nodiscard]] const std::set<std::string>& privateOf(const server::Program& program, const std::string& model);
/// Takes members out of a value, however deep. @param value The value. @param names The members' names.
void hide(json& value, const std::set<std::string>& names);
/// An answer as it is recorded. @param answer The answer. @param names The names to keep out.
/// @return `{"value"}`, or `{"kind", "rule", "at"}` for a refusal.
[[nodiscard]] json answerJson(const server::Answer& answer, const std::set<std::string>& names);

} // namespace affresco::evidence
