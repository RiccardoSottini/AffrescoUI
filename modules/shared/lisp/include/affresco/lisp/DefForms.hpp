#pragma once

/// @file
/// The def-forms: the words a program's top level is written with. One table says what each is, where it goes, what
/// it takes and what it builds; the compiler, the definitions, the edits of source, features, the rules and the
/// notation read it, and no other list of them exists.
///
/// The language gives its own. A module that adds words keeps them in a constant table and registers it as the
/// program starts:
///
/// @code{.cpp}
/// constexpr auto words = std::to_array<lisp::DefForm>({
///     {.name = "defjob", .owner = "work", .sentence = "Work on a clock.",
///      .documents = lisp::DocumentKind::Server, .section = "jobs", .prefix = "jobs",
///      .runs = lisp::DefRuns::Function, .takes = {.options = true, .arguments = true}},
/// });
/// void registerWords() { lisp::registerDefForms(words); }
/// @endcode
///
/// A program that says `(defjob closeDay "Closes the day." :at "04:00" [] (close-day))` then builds, in a server's
/// document, `jobs.closeDay`: `{"at": "04:00", "description": "Closes the day.", "do": [{"lisp": "jobs.closeDay"}]}`,
/// and defines the function `jobs.closeDay`. What each part builds:
///
/// | It takes | It builds |
/// |---|---|
/// | DefTakes::options | Its pairs, as a template's (`~form` is worked out); DefForm::conditions as bindings |
/// | DefTakes::doc | `description`, unless an option gives it |
/// | DefTakes::arguments | A function named as the address, with `do` that runs it, and `arguments`, the names |
/// | DefTakes::value, DefTakes::valueFirst | The value itself, as the member; `value`, beside options |
/// | DefForm::namesDocument | The document's own top level: `name`, `description` and its options |

#include <affresco/notation/DefForms.hpp>

#include <string_view>

namespace affresco::lisp {

using notation::DefAddress;
using notation::DefColour;
using notation::DefFeatureName;
using notation::DefForm;
using notation::defForm;
using notation::defForms;
using notation::DefRuns;
using notation::DefTakes;
using notation::DocumentKind;
using notation::DocumentKinds;
using notation::everyDocument;
using notation::registerDefForms;

/// A kind of document, as an error names it.
/// @param kind The kind.
/// @return "a screen", "a server" or "an infrastructure".
[[nodiscard]] std::string_view documentName(DocumentKind kind) noexcept;

/// The `format` a built document of a kind says it is.
/// @param kind The kind.
/// @return "affrescoui-screen", "affrescoui-server" or "affrescoui-infrastructure".
[[nodiscard]] std::string_view documentFormat(DocumentKind kind) noexcept;

/// The `version` a built document of a kind says it is.
/// @param kind The kind.
/// @return 2 for a screen, 1 for the others.
[[nodiscard]] int documentVersion(DocumentKind kind) noexcept;

/// Tells whether definitions of a kind only build a part of the document, with nothing that code can call or read:
/// a member of a section (`defstate`, `defstyle`), or several (`defpart`). What one does is in what it builds.
/// @param word The kind, a form's head.
/// @return true if so; false for a word that is no def-form.
[[nodiscard]] bool onlyBuilds(std::string_view word) noexcept;

/// Tells whether definitions of a kind are functions code calls by name: `defn`, `defcommand`; no view.
/// @param word The kind, a form's head.
/// @return true if so.
[[nodiscard]] bool definesFunction(std::string_view word) noexcept;

} // namespace affresco::lisp
