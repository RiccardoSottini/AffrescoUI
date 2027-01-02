#pragma once

/// @file
/// A server program: from Lisp files to a server document, from the document to checked definitions, and what `check`
/// finds in them (README.md, RFC 0009 sections 2 and 3).

#include <affresco/lisp/Interpreter.hpp>
#include <affresco/server/Answer.hpp>
#include <affresco/server/Beside.hpp>
#include <affresco/server/Definition.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::server {

/// The format of a server document.
inline constexpr std::string_view serverFormat = "affrescoui-server";

/// The bounds of a server program: files and bytes, checked before anything is read further.
struct ProgramLimits {
	static constexpr std::size_t files = 512;           ///< Files of one server.
	static constexpr std::size_t fileBytes = 1U << 20U; ///< One file.
	static constexpr std::size_t definitions = 16384;   ///< Definitions in all of them.
};

/// Something `check` says of a program.
struct Finding {
	bool error = false;     ///< The program can't run; else it is a warning.
	std::string message;    ///< What is wrong, in a sentence.
	std::string file;       ///< The file, from the server's folder.
	std::size_t line = 0;   ///< The line.
	std::size_t column = 0; ///< The column.
	std::string definition; ///< The definition, or "".

	/// It as one line. @return `menu/rules.lisp: line 3, column 1: in menuIsOpen: ...`.
	[[nodiscard]] std::string text() const;
};

/// A program that can't be read or run, with every error found.
class ProgramError : public DocumentError {
public:
	/// One. @param findings What was found; at least one is an error.
	explicit ProgramError(std::vector<Finding> findings);
	/// What was found, the warnings too. @return Them.
	[[nodiscard]] const std::vector<Finding>& findings() const noexcept { return findings_; }

private:
	std::vector<Finding> findings_; ///< See findings().
};

/// Puts a server's def-forms (`defquery`, `defrule`) in the language's table (affresco/lisp/DefForms.hpp), for whatever
/// reads or edits a server's files. Again, it changes nothing. readServer() and Program do it themselves.
/// @throws std::logic_error If another module gave a server's document one of these words.
void registerServerForms();

/// Finds the server of an app. @param given The app's folder, its `app.lisp`, or the server's own entry file.
/// @return The entry file, which may not be there. @throws ProgramError If the app can't be read, or has no `:server`.
[[nodiscard]] std::filesystem::path entryOf(const std::filesystem::path& given);

/// Reads a server from its entry file (`index.server.lisp`) and what it requires: an area's folder brings every `.lisp`
/// file in it but its cases.
/// @param entry The entry file.
/// @return The document's source: `{"format": "affrescoui-server", "version": 1, "program": {area: {file: {name:
/// text}}}}`, the definitions of a file in the order written. A definition's address is a JSON Pointer into it.
/// @throws ProgramError If a file can't be read, a required one isn't there, or they require each other in a circle.
[[nodiscard]] json readServer(const std::filesystem::path& entry);

/// Reads files' texts as the `program` of a server's document holds them, each split into its definitions. What they
/// require isn't read.
/// @param texts The texts, by the files' names: `prep.lisp`, `menu/rules.lisp`. Untrusted.
/// @return The program: Program's constructor says whether it can run.
/// @throws ProgramError If one is too large or isn't a file of a server.
[[nodiscard]] json readTexts(const std::map<std::string, std::string>& texts);

/// What a definition's code may do, by every function it reaches and the names written in them. Where a function calls
/// a word with a name worked out as it runs, and writes none, any name counts.
struct Effects {
	std::set<std::string> writes;     ///< The models it may insert into, update or delete from.
	std::set<std::string> queues;     ///< The resources it may enqueue to.
	std::set<std::string> topics;     ///< The topics it may publish.
	std::set<std::string> workflows;  ///< The workflows it may start.
	std::set<std::string> operations; ///< The operations of connections it may call: `payments.charge`.

	/// Whether it changes nothing and tells nobody. @return true if so.
	[[nodiscard]] bool none() const noexcept {
		return writes.empty() && queues.empty() && topics.empty() && workflows.empty() && operations.empty();
	}
};

/// A server's checked definitions, and the code ready to run. Immutable: a changed program is another Program, which
/// Server::use() puts in its place between two runs.
class Program {
public:
	/// Builds one from a document.
	/// @param source The document: only `format`, `version` and `program` are read (readServer()); the rest is built.
	/// @param commit The commit it is, for the journal and the traces, or "".
	/// @param around What it may name that it doesn't define, for a program that stands beside a server.
	/// @throws ProgramError If a definition is wrong.
	explicit Program(const json& source, std::string commit = "", const Around& around = {});
	~Program();
	Program(const Program&) = delete;
	Program& operator=(const Program&) = delete;
	Program(Program&&) = delete;
	Program& operator=(Program&&) = delete;

	/// The built document: the server's own keys, then `resources`, `secrets`, `models`, `queries`, `commands`,
	/// `roles`, `rules`, `routes`, `connections`, `middleware`, `topics`, `workers`, `jobs`, `workflows`, then
	/// `program`.
	/// @return It.
	[[nodiscard]] const json& document() const noexcept;
	/// The commit it is. @return It, or "".
	[[nodiscard]] const std::string& commit() const noexcept;
	/// What `check` warns of. @return The findings, none of them an error.
	[[nodiscard]] const std::vector<Finding>& warnings() const noexcept;

	/// The `defserver`. @return It.
	[[nodiscard]] const Definition& server() const noexcept;
	/// Its `:limits`. @return Them, with the defaults for those it doesn't say.
	[[nodiscard]] const Bounds& bounds() const noexcept;
	/// The definitions of a word, in the order of the files: how the packages that run routes, topics, workers, jobs,
	/// workflows, connections, resources and secrets find theirs.
	/// @param kind The word: `defroute`.
	/// @return Them.
	[[nodiscard]] std::vector<const Definition*> all(std::string_view kind) const;
	/// A definition. @param kind Its word. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Definition* find(std::string_view kind, std::string_view name) const;

	/// The models, by name. @return Them.
	[[nodiscard]] const std::map<std::string, Model, std::less<>>& models() const noexcept;
	/// The models as a store follows them (data::Store::follow()). @return A `models` section.
	[[nodiscard]] const json& storeModels() const noexcept;
	/// The queries, by name. @return Them.
	[[nodiscard]] const std::map<std::string, Query, std::less<>>& queries() const noexcept;
	/// The commands, by name. @return Them.
	[[nodiscard]] const std::map<std::string, Command, std::less<>>& commands() const noexcept;
	/// The queries every server answers those who keep it (keepers()), whatever its program says: its records, who ran
	/// what, its traces, the changes that wait... One the program has of the same name takes its place.
	/// @return They, by name.
	[[nodiscard]] static const std::map<std::string, Query, std::less<>>& ownQueries();
	/// The roles its `:permissions` name: who may change it, or review its changes. `agent` isn't one: an agent reads
	/// as whom it acts for. @return Them.
	[[nodiscard]] std::vector<std::string> keepers() const;
	/// A query by its name, or by one it had before (`:was`), or one of ownQueries().
	/// @param name The name. @return It, or nullptr.
	[[nodiscard]] const Query* query(std::string_view name) const;
	/// A command by its name, or by one it had before. @param name The name. @return It, or nullptr.
	[[nodiscard]] const Command* command(std::string_view name) const;
	/// The versions of the models: what a contract of this program stands for (Request::knows). @return They, by name.
	[[nodiscard]] const std::shared_ptr<const std::map<std::string, int>>& versions() const noexcept;
	/// The roles, by name. @return Them.
	[[nodiscard]] const std::map<std::string, Role, std::less<>>& roles() const noexcept;
	/// The rules, in the order of the files. @return Them.
	[[nodiscard]] const std::vector<Rule>& rules() const noexcept;
	/// The middleware that runs, in the order `defserver` lists it. @return It.
	[[nodiscard]] const std::vector<Middleware>& middleware() const noexcept;
	/// The arguments of a definition that isn't a query or a command: a workflow's `:arguments`, a topic's `:fields`, a
	/// route's `:body`, `:query`, `:headers`...
	/// @param definition The definition.
	/// @param key The key that holds them: `body`.
	/// @return Them; none if it has no such key.
	[[nodiscard]] static std::vector<Argument> typed(const Definition& definition, const std::string& key);

	/// The names of a workflow's steps, also those in functions it calls: what a run in flight must still find.
	/// @param workflow The workflow. @return They.
	[[nodiscard]] std::vector<std::string> steps(const Definition& workflow) const;

	/// Whom a topic tells, among those who may hear it: its `:when`, of `it` (the event) and `viewer`.
	/// @param topic The topic. @return It, or nullptr if it says none.
	[[nodiscard]] const Condition* topicWhen(const std::string& topic) const;

	/// The rules that let one of some roles do something with a model.
	/// @param roles The roles.
	/// @param action `read` or a command's name.
	/// @param model The model.
	/// @return Them: none means that nobody of those roles ever may.
	[[nodiscard]] std::vector<const Rule*> letting(const std::vector<std::string>& roles, std::string_view action,
	                                               std::string_view model) const;
	/// Whether a role is offered a query: what its contract lists. @param query The query. @param roles The roles.
	/// @return true if one of them is.
	[[nodiscard]] bool offers(const Query& query, const std::vector<std::string>& roles) const;
	/// Whether a role is offered a command. @param command The command. @param roles The roles.
	/// @return true if one of them is.
	[[nodiscard]] bool offers(const Command& command, const std::vector<std::string>& roles) const;
	/// What a definition's body may do. The commands it runs count as its own.
	/// @param definition A definition with a body.
	/// @return It.
	[[nodiscard]] Effects effects(const Definition& definition) const;
	/// What a definition reaches outside the server, as sentences: those of the workers its messages go to and of the
	/// steps of the workflows it starts, where they call a connection.
	/// @param definition A definition with a body: a command.
	/// @return The sentences, each once.
	[[nodiscard]] std::vector<std::string> outside(const Definition& definition) const;
	/// The `viewer` names the program reads, `id` among them if it does, and `*` if it takes the viewer whole: viewers
	/// alike in these and in their roles see the same. @return Them.
	[[nodiscard]] const std::set<std::string>& viewerNames() const noexcept;

	/// Loads the code into an interpreter that has the host's words already. Internal to the module.
	/// @param interpreter The interpreter.
	void load(lisp::Interpreter& interpreter) const;

	struct Impl; ///< What it holds (ProgramParts.hpp).

private:
	std::unique_ptr<Impl> impl_; ///< It.
};

/// Whether somebody reads a program whole: its text, its versions, and what a change of it does. The one place that
/// says so, whatever they ask through: those of its keepers who hold no mere part of their own rights
/// (Viewer::part). Anyone else is told what their contract offers them.
/// @param program The program. @param viewer Who, as they are now. @return Whether they do.
[[nodiscard]] bool keeps(const Program& program, const Viewer& viewer);

} // namespace affresco::server
