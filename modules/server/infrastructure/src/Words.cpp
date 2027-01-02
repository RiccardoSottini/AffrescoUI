/// @file
/// The table of the infrastructure's def-forms (Words.hpp).

#include "Words.hpp"

#include "affresco/infrastructure/Infrastructure.hpp"

#include <algorithm>
#include <array>

namespace affresco::infrastructure {

namespace {

/// Of `definfrastructure`.
constexpr std::array infrastructureKeys = {
    KeySpec{"provider", Shape::Name},    KeySpec{"regions", Shape::Names}, KeySpec{"runtime", Shape::Product},
    KeySpec{"secrets", Shape::Product},  KeySpec{"identity", Shape::Name}, KeySpec{"clock", Shape::Product},
    KeySpec{"seed", Shape::Count},       KeySpec{"faults", Shape::Data},   KeySpec{"connections", Shape::Data},
    KeySpec{"graphql", Shape::Data},     KeySpec{"changes", Shape::Name},  KeySpec{"rollout", Shape::Data},
    KeySpec{"objectives", Shape::Names}, KeySpec{"limits", Shape::Data},   KeySpec{"permissions", Shape::Data}};
/// Of `defresource`.
constexpr std::array resourceKeys = {KeySpec{"is", Shape::Product, true}, KeySpec{"existing", Shape::Flag},
                                     KeySpec{"sample", Shape::Number}, KeySpec{"keep", Shape::Time}};
/// Of `defprocess`.
constexpr std::array processKeys = {KeySpec{"runs", Shape::Names, true}, KeySpec{"count", Shape::Data},
                                    KeySpec{"grow", Shape::Data}};
/// Of `defentry`.
constexpr std::array entryKeys = {KeySpec{"listen", Shape::Text},      KeySpec{"loopback", Shape::Flag},
                                  KeySpec{"balancer", Shape::Product}, KeySpec{"behind", Shape::Name},
                                  KeySpec{"host", Shape::Text},        KeySpec{"tls", Shape::Name},
                                  KeySpec{"health", Shape::Text},      KeySpec{"idle", Shape::Time},
                                  KeySpec{"cutAfter", Shape::Time},    KeySpec{"drain", Shape::Time}};
/// Of `defrule`.
constexpr std::array ruleKeys = {KeySpec{"on", Shape::Name, true}, KeySpec{"over", Shape::Time},
                                 KeySpec{"always", Shape::Test}, KeySpec{"never", Shape::Test}};

/// Every def-form, as the language's table has it. Its tests are its own to read: no code runs in an infrastructure.
constexpr auto forms = std::to_array<lisp::DefForm>({
    {.name = "definfrastructure",
	 .owner = "infrastructure",
	 .sentence = "Where a server runs: its provider, its secrets, its limits, and who may change it.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .takes = {.options = true},
	 .namesDocument = true},
    {.name = "defresource",
	 .owner = "infrastructure",
	 .sentence = "Which product one of the server's resources is here.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .section = "resources",
	 .takes = {.options = true}},
    {.name = "defprocess",
	 .owner = "infrastructure",
	 .sentence = "What runs together, how many of it, and what makes it grow.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .section = "processes",
	 .takes = {.options = true}},
    {.name = "defentry",
	 .owner = "infrastructure",
	 .sentence = "Where requests come in.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .section = "entries",
	 .takes = {.options = true}},
    {.name = "defoutput",
	 .owner = "infrastructure",
	 .sentence = "A value that exists once the infrastructure is applied.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .section = "outputs",
	 .takes = {.value = true}},
    {.name = "defrule",
	 .owner = "infrastructure",
	 .sentence = "What must hold while a new program is let in, or while the server runs.",
	 .documents = lisp::DocumentKind::Infrastructure,
	 .section = "rules",
	 .takes = {.options = true}},
});

/// Their keys, in the same order.
constexpr auto words = std::to_array<WordSpec>({
    {.form = forms.data(), .keys = infrastructureKeys},
    {.form = &forms[1], .keys = resourceKeys},
    {.form = &forms[2], .keys = processKeys},
    {.form = &forms[3], .keys = entryKeys},
    {.form = &forms[4], .keys = {}},
    {.form = &forms[5], .keys = ruleKeys},
});
static_assert(forms.size() == words.size());

} // namespace

void registerInfrastructureForms() { lisp::registerDefForms(forms); }

const WordSpec* wordOf(std::string_view word) noexcept {
	// NOLINTNEXTLINE(readability-qualified-auto): an iterator, which only some libraries make a pointer
	const auto found = std::ranges::find(words, word, [](const WordSpec& one) { return one.form->name; });
	return found == words.end() ? nullptr : &*found;
}

} // namespace affresco::infrastructure
