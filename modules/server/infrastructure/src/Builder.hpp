#pragma once

/// @file
/// The steps that fill an Infrastructure: definitions read from their source, then given their types, then checked
/// against the server, then what each process may reach.

#include "Words.hpp"

#include "affresco/infrastructure/Infrastructure.hpp"
#include "affresco/infrastructure/Products.hpp"

#include <affresco/server/Forms.hpp>

#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::infrastructure {

/// A definition as written, its keys read.
struct Written {
	const WordSpec* word = nullptr; ///< Its word.
	std::string name;               ///< Its name.
	std::string about;              ///< Its sentence.
	server::Form form;              ///< Its text and its place.
	json options = json::object();  ///< Its keys; defoutput: `from` and `value`.

	/// Its word. @return `defentry`.
	[[nodiscard]] std::string_view kind() const noexcept { return word->form->name; }
};

/// Fills an Infrastructure from its source.
class Builder {
public:
	/// Starts one. @param out What to fill. @param source The document. @param program The server.
	Builder(Infrastructure& out, const json& source, const server::Program& program)
	    : out_(out), source_(source), program_(program) {}
	/// Fills it. @throws ProgramError With every error found.
	void build();

private:
	/// Runs a step, keeping the errors it throws. @param step It. @param about What it reads, or nullptr.
	void collect(const std::function<void()>& step, const Written* about = nullptr);
	/// Ends if errors were found. @throws ProgramError With them.
	void stopIfWrong();
	/// An error or a warning at a definition. @param at It. @param message What. @param error Which.
	void find(const Written& at, const std::string& message, bool error = true);

	// Infrastructure.cpp: from the source to definitions, and from those to what the document holds
	/// Finds every definition of every file.
	void readFiles();
	/// Finds a file's definitions. @param file Its name. @param texts Their texts, by name. @param definitions Gets
	/// them.
	static void readFile(const std::string& file, const json& texts, std::vector<server::Form>& definitions);
	/// Keeps a value that several definitions share. @param form A definition. @return Whether it is a `def`, or a
	/// file's `ns`, which says nothing here.
	bool isShared(const server::Form& form);
	/// Reads a definition. @param form It.
	void readDefinition(const server::Form& form);
	/// Reads what an output is. @param written It. @param value Its form: `front.address`.
	static void readOutput(Written& written, const server::Form& value);
	/// Reads a definition's keys. @param written It. @param items Its form's parts.
	void readKeys(Written& written, const std::vector<server::Form>& items);
	/// Reads a key's value. @param written The definition. @param key The key. @param value Its form.
	void readKey(Written& written, const KeySpec& key, const server::Form& value);
	/// Reads the `definfrastructure`. @param written It.
	void typeTop(const Written& written);
	/// Reads how a new program is let in. @param top The `definfrastructure`.
	void typeRollout(const Written& top);
	/// Reads a resource. @param written It.
	void typeResource(const Written& written);
	/// Reads a process. @param written It.
	void typeProcess(const Written& written);
	/// Reads what a process runs. @param written It. @param process Gets it.
	void typeRuns(const Written& written, Process& process);
	/// Reads what makes a process grow. @param written It. @param process Gets it.
	void typeGrowth(const Written& written, Process& process);
	/// Reads an entry. @param written It.
	void typeEntry(const Written& written);
	/// Reads a rule. @param written It.
	void typeRule(const Written& written);
	/// Puts what isn't said in its place: the telemetry, one process for everything, the wait before a real delete.
	void addDefaults();
	/// Writes the document.
	void writeDocument();

	// Values.cpp
	/// A form as data. @param form It. @param depth How deep it is. @return It.
	json valueOf(const server::Form& form, int depth = 0);
	/// A plain word as data: what a `def` of that name holds, or itself. @param form It. @param depth How deep.
	/// @return It.
	json wordValue(const server::Form& form, int depth);
	/// A product as data: `{"type": "sqs", "fifo": true}`. @param form It. @param depth How deep. @return It.
	json productValue(const server::Form& form, int depth);

	// Conditions.cpp
	/// A rule's test as a tree. @param form It. @param depth How deep. @return It.
	json testOf(const server::Form& form, int depth = 0) const;
	/// A list of a rule's test. @param form It. @param depth How deep. @return It.
	json testListOf(const server::Form& form, int depth) const;
	/// Checks what a test reads. @param written The rule. @param test The tree.
	void checkTest(const Written& written, const json& test);
	/// Checks a measurement a test reads. @param written The rule. @param text It: `p99.placeOrder`.
	void checkMeasure(const Written& written, const std::string& text);

	// ResourceChecks.cpp
	/// Checks that each of the server's resources is provided, by a product that keeps its promise.
	void checkResources();
	/// Checks one. @param written It. @param resource It, typed.
	void checkResource(const Written& written, const Resource& resource);
	/// Checks a product's options. @param written Where it is. @param product It. @param is Its options.
	void checkOptions(const Written& written, const Product& product, const json& is);
	/// Checks that `:in` names a store, for a product that is a part of one. @param written Where. @param product It.
	/// @param is Its options.
	void checkPlace(const Written& written, const Product& product, const json& is);
	/// Checks that `:product` names one of the provider's. @param written Where. @param is The product.
	void checkProductName(const Written& written, const json& is);
	/// Checks the promises the server asks for. @param written Where. @param resource It. @param product Its product.
	void checkPromises(const Written& written, const Resource& resource, const Product& product);

	// Checks.cpp
	/// Checks everything but the resources.
	void check();
	/// Finds the provider's adapter, and checks where it runs. Before the rest: its products are known by it.
	/// @throws ProgramError If there is no adapter for it.
	void checkProvider();
	/// Checks where the secrets are.
	void checkSecrets();
	/// Checks the clock, the faults and what else is said once.
	void checkTop();
	/// Checks the members of a map of the `definfrastructure`. @param key The key. @param members The names it may
	/// have.
	void checkMembers(const char* key, std::initializer_list<std::string_view> members);
	/// Checks `:limits`.
	void checkLimits();
	/// Checks `:permissions`.
	void checkPermissions();
	/// Checks `:connections`.
	void checkConnections();
	/// Checks that everything of the server is run by a process, and that a single file has a single writer.
	void checkProcesses();
	/// Checks the entries.
	void checkEntries();
	/// Checks one. @param written It. @param entry It, typed.
	void checkEntry(const Written& written, const Entry& entry);
	/// Checks one that listens. @param written It. @param entry It, typed.
	void checkListening(const Written& written, const Entry& entry);
	/// Checks one that is a provider's balancer. @param written It. @param entry It, typed.
	void checkBalancer(const Written& written, const Entry& entry);
	/// Checks the outputs, the objectives and the rollout.
	void checkNames();

	/// Every definition of a word. @param word It. @return They, in the order of the files.
	[[nodiscard]] std::vector<const Written*> all(std::string_view word) const;
	/// A definition. @param word Its word. @param name Its name. @return It, or nullptr.
	[[nodiscard]] const Written* written(std::string_view word, std::string_view name) const;

	Infrastructure& out_;                      ///< What it fills.
	const json& source_;                       ///< The document.
	const server::Program& program_;           ///< The server.
	const Adapter* adapter_ = nullptr;         ///< The provider's, or nullptr.
	std::vector<Written> written_;             ///< The definitions.
	std::map<std::string, server::Form> defs_; ///< What each `def` holds.
	const Written* top_ = nullptr;             ///< The `definfrastructure`.
	std::vector<Finding> findings_;            ///< What was found.
};

/// A form's text, which nothing works out: no provider's tool may find an expression of its own in it.
/// @param form It. @return The text; std::nullopt if it isn't one. @throws ProgramError If it holds `${` or `%{`.
[[nodiscard]] std::optional<std::string> literalOf(const server::Form& form);
/// Whether a rule's test says yes or no, not a number. @param test The tree. @return Whether it does.
[[nodiscard]] bool decides(const json& test);
/// The bindings a server serves. @param program It. @return Their names: `live`, `http`.
[[nodiscard]] std::set<std::string> bindingsOf(const server::Program& program);
/// Works out what a process may reach. @param process It. @param program The server. @return It.
[[nodiscard]] Grant grantOf(const Process& process, const server::Program& program);
/// Works out what each process may reach. @param infrastructure The infrastructure, typed. @param program The server.
/// @return It, by the process's name.
[[nodiscard]] std::map<std::string, Grant, std::less<>> grantsOf(const Infrastructure& infrastructure,
                                                                 const server::Program& program);

} // namespace affresco::infrastructure
