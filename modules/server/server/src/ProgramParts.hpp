#pragma once

/// @file
/// What a Program holds, and the steps that fill it: definitions read from their source, then typed, then checked.

#include "Conditions.hpp"
#include "affresco/server/Forms.hpp"
#include "Words.hpp"

#include "affresco/server/Program.hpp"

#include <affresco/lisp/Program.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace affresco::server {

/// What a Program holds.
struct Program::Impl {
	json document;                                              ///< See document().
	std::string commit;                                         ///< See commit().
	std::vector<Finding> warnings;                              ///< See warnings().
	Definition server;                                          ///< See server().
	Bounds bounds;                                              ///< See bounds().
	std::vector<Definition> definitions;                        ///< Every one, in the order of the files.
	std::map<std::string, Model, std::less<>> models;           ///< See models().
	json storeModels = json::object();                          ///< See storeModels().
	data::Models dataModels;                                    ///< The same, read.
	std::map<std::string, Query, std::less<>> queries;          ///< See queries().
	std::map<std::string, Command, std::less<>> commands;       ///< See commands().
	std::shared_ptr<const std::map<std::string, int>> versions; ///< See versions().
	std::map<std::string, Role, std::less<>> roles;             ///< See roles().
	std::vector<std::string> keepers;                           ///< See keepers().
	std::vector<Rule> rules;                                    ///< See rules().
	std::vector<Middleware> middleware;                         ///< See middleware().
	std::set<std::string> viewerNames;                          ///< See viewerNames().
	std::map<std::string, json> types;                          ///< The named types, resolved.
	std::map<std::string, std::map<std::string, Condition>>
	    conditions;     ///< Rules' and commands' conditions, by definition and key.
	lisp::Program code; ///< What the interpreter loads.
	std::vector<std::pair<std::string, std::string>> namespaces; ///< Files' `ns` forms for it.
};

/// Fills a Program from its document: Builder reads, Typing gives types, check() finds what else is wrong.
class Builder {
public:
	/// Starts one. @param out What to fill. @param source The document. @param around See Program's constructor.
	Builder(Program::Impl& out, const json& source, const Around& around)
	    : out_(out), source_(source), around_(around) {}
	/// Fills it. @throws ProgramError With every error found.
	void build();

private:
	/// Runs a step, keeping the errors it throws. @param step It.
	/// @param about The definition it reads, or nullptr.
	void collect(const std::function<void()>& step, const Definition* about = nullptr);
	/// Ends if errors were found. @throws ProgramError With them.
	void stopIfWrong();

	// Builder.cpp: from source to definitions
	/// Reads every file of the document.
	void readFiles();
	/// Reads one file. @param file Its name. @param definitions Its definitions' texts.
	void readFile(const std::string& file, const json& definitions);
	/// Reads a file's `ns`. @param form It.
	void readNamespace(const Form& form);
	/// Reads one form of a file. @param form It. @param name What its entry is called: the definition's name.
	void readForm(const Form& form, const std::string& name);
	/// Reads a def-form of the server. @param form It. @param items Its parts. @param word Its word's entry.
	void readDefinition(const Form& form, const std::vector<Form>& items, const WordSpec& word);
	/// Reads a definition's name, place and sentence. @param form It. @param items What it holds. @param word Its word.
	/// @return It, so far.
	[[nodiscard]] static Definition begun(const Form& form, const std::vector<Form>& items, const WordSpec& word);
	/// Reads a definition's keys. @param definition It. @param form It, written. @param items What it holds.
	/// @param word Its word. @return The first item after them.
	std::size_t readKeys(Definition& definition, const Form& form, const std::vector<Form>& items,
	                     const WordSpec& word);
	/// Reads a definition's parameters and body. @param definition It. @param items What it holds. @param from Where
	/// they start. @param word Its word.
	void readBody(Definition& definition, const std::vector<Form>& items, std::size_t from, const WordSpec& word);
	/// Checks that a value is of its key's shape. @param key The key. @param value It. @param form It, written.
	/// @param definition For errors.
	static void checkShape(const KeySpec& key, const json& value, const Form& form, const std::string& definition);
	/// Reads a key's value into the definition's options. @param definition It. @param key The key. @param pair The
	/// pair.
	void readKey(Definition& definition, const KeySpec& key, const Pair& pair);
	/// Reads the value of a key that holds code. @param definition It. @param key The key. @param pair The pair.
	void readCode(Definition& definition, const KeySpec& key, const Pair& pair);
	/// Reads a connection's operations. @param definition It. @param items Its forms.
	/// @param from The first after its keys.
	static void readOperations(Definition& definition, const std::vector<Form>& items, std::size_t from);
	/// Reads a plain `def` that names a type. @param items Its parts. @return Whether it does.
	bool readType(const std::vector<Form>& items);
	/// Reads the members of `:migrations`, `:fields` or `:arguments`. @param shape Which. @param form They.
	/// @param definition For errors. @return They.
	static json typesOf(Shape shape, const Form& form, const std::string& definition);
	/// Reads a value that a migration works out. @param value It. @param definition For errors. @return A constant as
	/// it is; code as `{{(:amount value)}}`.
	static json workedOut(const Form& value, const std::string& definition);
	/// Reads one step of a migration. @param written It. @param definition For errors. @return It.
	static json migrationStep(const Form& written, const std::string& definition);
	/// Reads a model's migrations: what `:with` and `:inverse` work out is kept as code, `{{(:amount value)}}`.
	/// @param form They. @param definition For errors. @return They, as a store reads them.
	static json migrationsIn(const Form& form, const std::string& definition);
	/// Reads a map of types or of arguments. @param definition For errors. @param form The map. @param arguments
	/// Whether a member may be `{:type ... :description ...}`. @return It as data.
	static json readTypes(const std::string& definition, const Form& form, bool arguments);
	/// Gives the program a function. @param definition For whom. @param name Its name. @param parameters Its
	/// parameters, in one text. @param body What it runs.
	void addFunction(const std::string& definition, const std::string& name, const std::string& parameters,
	                 const std::vector<Form>& body);
	/// Keeps code of a definition as a function. @param definition It. @param code The code. @param pointer Its key.
	/// @return It.
	Expression keep(Definition& definition, const Form& code, const std::string& pointer);
	/// Gives a name of the server a value in the program: its own name. @param form The definition. @param name It.
	void addName(const Form& form, const std::string& name);
	/// Gives the commands it may run of the server beside it their names.
	void addAround();

	// Typing.cpp: from options to typed definitions
	/// Puts named types in place, everywhere types are. @param definition For errors. @param type A type, or a name.
	/// @param depth How deep it is. @return The type.
	json resolved(const Definition& definition, const json& type, int depth);
	/// Resolves every definition's types in its options.
	void resolveTypes();
	/// Reads the models. Also gives storeModels.
	void typeModels();
	/// Reads one model. @param definition It.
	void typeModel(const Definition& definition);
	/// Reads the typed definitions but the models.
	void typeOthers();
	/// Reads a query. @param definition It.
	void typeQuery(const Definition& definition);
	/// Reads a command. @param definition It.
	void typeCommand(const Definition& definition);
	/// Reads a rule. @param definition It.
	void typeRule(const Definition& definition);
	/// Reads a pull. @param definition For errors. @param model The model. @param value It as data. @param depth How
	/// deep.
	/// @return It.
	Pull pullOf(const Definition& definition, const Model& model, const json& value, int depth);
	/// Reads the limits and the middleware of the `defserver`.
	void typeServer();
	/// Reads the ways to sign in, and the roles each gives.
	void typeSignIn();
	/// Checks who may have a space of their own (`:spaces`), for the server definition.
	void typeSpaces();

	// Check.cpp: what else is wrong
	/// Checks what the definitions name, and warns of what isn't bounded.
	void check();
	/// Checks what the code names. Also gives viewerNames.
	void checkCode();
	/// Builds the code, and finds what nothing defines. @return Whether it could be built.
	bool buildCode();
	/// A file's place in the server's folder. @param file Its name in the code. @return It.
	[[nodiscard]] std::string placed(const std::string& file) const;
	/// Finds something about a function. @param function It. @param message What. @param error Whether it is an error.
	void say(const std::string& function, const std::string& message, bool error);
	/// Checks what a function reads of the host. @param function It. @param path `data.menu`, `viewer.table`.
	void checkRead(const std::string& function, const std::string& path);
	/// Checks a model a function names. @param function It. @param word `insert`, `record`. @param model The model.
	void checkRecords(const std::string& function, const std::string& word, const std::string& model);
	/// Checks an operation a function calls. @param function It. @param operation `payments.charge`.
	void checkRequest(const std::string& function, const std::string& operation);
	/// Builds the document's sections from the definitions.
	void writeDocument();

	/// An error or a warning at a definition. @param definition It. @param message What. @param error Which.
	void find(const Definition& definition, const std::string& message, bool error = true);
	/// The one definition of a name, whatever its word. @param name The name. @return It, or nullptr.
	[[nodiscard]] const Definition* named(std::string_view name) const;
	/// Checks that names in a definition's key are definitions of a word. @param definition It. @param key The key.
	/// @param word The word.
	void expectNames(const Definition& definition, const char* key, std::string_view word);

	friend struct Checks;
	Program::Impl& out_;            ///< What it fills.
	const json& source_;            ///< The document.
	const Around& around_;          ///< What it may name besides.
	std::vector<Finding> findings_; ///< What was found.
	std::string prefix_;            ///< The server's folder in the interpreter's names of files: `server/`.
};

/// Finds who may change a program (Program::keepers()). @param built The program, built. @return The roles.
[[nodiscard]] std::vector<std::string> keepersOf(const Program::Impl& built);
/// Reads a map of arguments or types. @param arguments It, resolved. @param where Its place, for errors. @return They.
[[nodiscard]] std::vector<Argument> argumentsOf(const json& arguments, const std::string& where);

} // namespace affresco::server
