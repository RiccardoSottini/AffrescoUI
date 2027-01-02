/// @file
/// The table of the server's def-forms (Words.hpp).

#include "Words.hpp"

#include "affresco/server/Program.hpp"

#include <algorithm>
#include <array>

namespace affresco::server {

namespace {

/// Of `defserver`.
constexpr std::array serverKeys = {
    KeySpec{"serve", Shape::Data},       KeySpec{"origins", Shape::Data}, KeySpec{"signIn", Shape::Data},
    KeySpec{"middleware", Shape::Names}, KeySpec{"limits", Shape::Data},  KeySpec{"ask", Shape::Data},
    KeySpec{"permissions", Shape::Data}, KeySpec{"version", Shape::Data}, KeySpec{"spaces", Shape::Data}};
/// Of `defresource`.
constexpr std::array resourceKeys = {KeySpec{"is", Shape::Name, true}};
/// Of `defmodel`.
constexpr std::array modelKeys = {KeySpec{"fields", Shape::Types, true},   KeySpec{"one", Shape::Name},
                                  KeySpec{"version", Shape::Count},        KeySpec{"has", Shape::Data},
                                  KeySpec{"store", Shape::Name},           KeySpec{"seed", Shape::Data},
                                  KeySpec{"migrations", Shape::Migrations}};
/// Of `defquery`.
constexpr std::array queryKeys = {KeySpec{"arguments", Shape::Arguments},
                                  KeySpec{"for", Shape::Names},
                                  KeySpec{"from", Shape::Name},
                                  KeySpec{"where", Shape::Template},
                                  KeySpec{"sort", Shape::Data},
                                  KeySpec{"limit", Shape::Count},
                                  KeySpec{"one", Shape::Flag},
                                  KeySpec{"pull", Shape::Data},
                                  KeySpec{"was", Shape::Names}};
/// Of `defcommand`.
constexpr std::array commandKeys = {KeySpec{"arguments", Shape::Arguments}, KeySpec{"returns", Shape::Name},
                                    KeySpec{"undo", Shape::Undo}, KeySpec{"was", Shape::Names}};
/// Of `defrole`.
constexpr std::array roleKeys = {KeySpec{"from", Shape::Name, true}, KeySpec{"where", Shape::Template}};
/// Of `defrule`.
constexpr std::array ruleKeys = {KeySpec{"on", Shape::Names, true}, KeySpec{"who", Shape::Names},
                                 KeySpec{"may", Shape::Names},      KeySpec{"when", Shape::Code},
                                 KeySpec{"always", Shape::Code},    KeySpec{"never", Shape::Code},
                                 KeySpec{"fields", Shape::Names},   KeySpec{"instead", Shape::Data}};
/// Of `defroute`.
constexpr std::array routeKeys = {
    KeySpec{"get", Shape::Text},        KeySpec{"post", Shape::Text},         KeySpec{"put", Shape::Text},
    KeySpec{"patch", Shape::Text},      KeySpec{"delete", Shape::Text},       KeySpec{"public", Shape::Flag},
    KeySpec{"for", Shape::Names},       KeySpec{"as", Shape::Name},           KeySpec{"cache", Shape::Count},
    KeySpec{"verify", Shape::Data},     KeySpec{"headers", Shape::Arguments}, KeySpec{"cookies", Shape::Arguments},
    KeySpec{"query", Shape::Arguments}, KeySpec{"path", Shape::Arguments},    KeySpec{"body", Shape::Types},
    KeySpec{"maxKb", Shape::Count},     KeySpec{"answers", Shape::Data}};
/// Of `defmiddleware`.
constexpr std::array middlewareKeys = {KeySpec{"on", Shape::Names}, KeySpec{"for", Shape::Names},
                                       KeySpec{"only", Shape::Names}, KeySpec{"instead", Shape::Data}};
/// Of `defconnection`.
constexpr std::array connectionKeys = {KeySpec{"url", Shape::Text, true}, KeySpec{"auth", Shape::Data},
                                       KeySpec{"timeout", Shape::Count}, KeySpec{"headers", Shape::Data}};
/// Of `deftopic`.
constexpr std::array topicKeys = {KeySpec{"fields", Shape::Types, true}, KeySpec{"who", Shape::Names, true},
                                  KeySpec{"when", Shape::Code}};
/// Of `defworker`.
constexpr std::array workerKeys = {KeySpec{"from", Shape::Name, true}, KeySpec{"as", Shape::Name, true},
                                   KeySpec{"tries", Shape::Count}};
/// Of `defjob`.
constexpr std::array jobKeys = {KeySpec{"as", Shape::Name, true}, KeySpec{"at", Shape::Text},
                                KeySpec{"every", Shape::Text}, KeySpec{"zone", Shape::Text}};
/// Of `defworkflow`.
constexpr std::array workflowKeys = {KeySpec{"as", Shape::Name, true}, KeySpec{"arguments", Shape::Arguments}};

/// Of a rule, what is worked out for each record.
constexpr auto ruleConditions = std::to_array<std::string_view>({"when", "always", "never"});
/// Of a topic, what is worked out for each viewer.
constexpr auto topicConditions = std::to_array<std::string_view>({"when"});

/// Every def-form, as the language's table has it.
constexpr auto forms = std::to_array<lisp::DefForm>({
    {.name = "defserver",
	 .owner = "server",
	 .sentence = "What the server is called, how it is reached, who signs in and its limits.",
	 .documents = lisp::DocumentKind::Server,
	 .takes = {.options = true},
	 .namesDocument = true},
    {.name = "defresource",
	 .owner = "server",
	 .sentence = "Something the server uses and an infrastructure provides: a store, a queue, files.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "resources",
	 .takes = {.options = true}},
    {.name = "defsecret",
	 .owner = "server",
	 .sentence = "A value kept out of the program, which its infrastructure gives.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "secrets",
	 .takes = {.options = true}},
    {.name = "defmodel",
	 .owner = "server",
	 .sentence = "What is kept: the fields of a kind of record.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "models",
	 .takes = {.options = true},
	 .colour = lisp::DefColour::Type},
    {.name = "defquery",
	 .owner = "server",
	 .sentence = "What can be asked, as the shape of an answer or as a function.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "queries",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "defcommand",
	 .owner = "server",
	 .sentence = "What can be done: a function that writes, kept whole or not at all.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "commands",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "defrole",
	 .owner = "server",
	 .sentence = "A part someone plays, and how it is known that they do.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "roles",
	 .takes = {.options = true}},
    {.name = "defrule",
	 .owner = "server",
	 .sentence = "Who may do what, or what must always hold.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "rules",
	 .takes = {.options = true},
	 .conditions = ruleConditions},
    {.name = "defroute",
	 .owner = "server",
	 .sentence = "A path of the server, for callers that speak plain HTTP.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "routes",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "defconnection",
	 .owner = "server",
	 .sentence = "Another system the server calls, and its operations.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "connections",
	 .takes = {.options = true}},
    {.name = "defmiddleware",
	 .owner = "server",
	 .sentence = "A check of its own, before a call goes further.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "middleware",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "deftopic",
	 .owner = "server",
	 .sentence = "Something that happens, which others may hear of.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "topics",
	 .takes = {.options = true},
	 .conditions = topicConditions},
    {.name = "defworker",
	 .owner = "server",
	 .sentence = "Work done for each message of a queue or a topic.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "workers",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "defjob",
	 .owner = "server",
	 .sentence = "Work on a clock.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "jobs",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
    {.name = "defworkflow",
	 .owner = "server",
	 .sentence = "Work in steps, each remembered once it is done.",
	 .documents = lisp::DocumentKind::Server,
	 .section = "workflows",
	 .runs = lisp::DefRuns::Function,
	 .takes = {.options = true, .arguments = true},
	 .colour = lisp::DefColour::Function},
});

/// Their keys, in the same order.
constexpr auto words = std::to_array<WordSpec>({
    {.form = &forms[0], .keys = serverKeys},
    {.form = &forms[1], .keys = resourceKeys, .openKeys = true},
    {.form = &forms[2], .keys = {}},
    {.form = &forms[3], .keys = modelKeys},
    {.form = &forms[4], .keys = queryKeys},
    {.form = &forms[5], .keys = commandKeys},
    {.form = &forms[6], .keys = roleKeys},
    {.form = &forms[7], .keys = ruleKeys},
    {.form = &forms[8], .keys = routeKeys},
    {.form = &forms[9], .keys = connectionKeys, .openKeys = true},
    {.form = &forms[10], .keys = middlewareKeys},
    {.form = &forms[11], .keys = topicKeys},
    {.form = &forms[12], .keys = workerKeys, .openKeys = true},
    {.form = &forms[13], .keys = jobKeys},
    {.form = &forms[14], .keys = workflowKeys},
});
static_assert(forms.size() == words.size());

} // namespace

void registerServerForms() { lisp::registerDefForms(forms); }

std::span<const WordSpec> serverWords() noexcept { return words; }

const WordSpec* serverWord(std::string_view word) noexcept {
	const auto found = std::ranges::find(words, word, [](const WordSpec& one) { return one.form->name; });
	return found == words.end() ? nullptr : &*found;
}

} // namespace affresco::server
