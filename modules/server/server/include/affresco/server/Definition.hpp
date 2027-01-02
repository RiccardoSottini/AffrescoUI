#pragma once

/// @file
/// The definitions of a server document, read and checked: what a query, a command, a rule and the others say
/// (README.md, RFC 0009 section 3).

#include <affresco/core/Json.hpp>
#include <affresco/data/Model.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace affresco::server {

/// Code a definition holds in one of its keys (`:when`, `~viewer.table`): its text, and the function of the loaded
/// program that works it out.
struct Expression {
	std::string text;     ///< As written.
	std::string function; ///< The function's name in the loaded program.
	std::size_t line = 0; ///< The line it starts on.
};

/// One side of a comparison in a rule's small form.
struct Operand {
	/// Where the value comes from.
	enum class From : std::uint8_t {
		Value, ///< A constant.
		It,    ///< The record.
		Was,   ///< The record before the command.
		Viewer ///< Who is asking.
	};
	From from = From::Value;       ///< Where from.
	std::vector<std::string> path; ///< The fields to follow, through references: `order`, `table`.
	json value;                    ///< The constant.
};

/// A rule's condition. In the small form (RFC 0009 section 3.5) it is a tree of comparisons that can be compared with
/// another and handed to a store; a part that isn't in it is Op::Code.
///
/// A comparison by size (`<`) with nothing on one side is neither true nor false: it lets nobody in, and holds nothing.
struct Condition {
	/// What it says.
	enum class Op : std::uint8_t {
		All,          ///< Every part holds (`and`); no part: it always holds.
		Any,          ///< One part holds (`or`).
		Not,          ///< Its part doesn't hold.
		Equal,        ///< `=`
		Less,         ///< `<`
		LessEqual,    ///< `<=`
		Greater,      ///< `>`
		GreaterEqual, ///< `>=`
		Truthy,       ///< The left value alone: neither nothing nor false.
		Nil,          ///< `nil?`: the left value is nothing.
		Deleted,      ///< `(deleted? it)`: the command took the record out.
		Code          ///< Anything else, run by the program.
	};
	Op op = Op::All;              ///< What it says.
	std::vector<Condition> parts; ///< All, Any and Not: their parts.
	Operand left;                 ///< Comparisons: the left side.
	Operand right;                ///< Comparisons: the right side.
	Expression code;              ///< Code: what to run.

	/// Whether all of it is in the small form, so that a review can prove what a change to it lets through.
	/// @return true if no part is Op::Code.
	[[nodiscard]] bool small() const noexcept;
};

/// Works a condition out on values that are given, with no record: how two versions of a rule are compared.
/// @param condition It.
/// @param valueOf The value of an operand that isn't a constant.
/// @param run Whether a part that isn't in the small form holds.
/// @param deleted Whether the command took the record out.
/// @return Whether it holds, or std::nullopt when it can't be said (`<` with nothing on one side).
[[nodiscard]] std::optional<bool> holdsWith(const Condition& condition,
                                            const std::function<const json&(const Operand& operand)>& valueOf,
                                            const std::function<bool(const Expression& code)>& run, bool deleted);

/// What every definition has.
struct Definition {
	std::string kind;                    ///< Its word: `defquery`.
	std::string name;                    ///< Its name.
	std::string about;                   ///< Its sentence: what a person, a refusal, a contract and a trace say of it.
	std::string area;                    ///< The folder it is in, or "" at the server's root.
	std::string file;                    ///< Its file, from the server's folder: `menu/controller.lisp`.
	std::size_t line = 0;                ///< The line it starts on.
	std::size_t column = 0;              ///< The column it starts on.
	std::string address;                 ///< `/server/program/menu/controller.lisp/menu`.
	json options = json::object();       ///< Its keys as the built document holds them; code is `{"lisp": text}`.
	std::vector<std::string> parameters; ///< The names its body is given, in order.
	bool body = false;                   ///< Whether it has a body.
	std::string function;                ///< The function of the loaded program its body is, or "".
	std::map<std::string, Expression> code; ///< The code of its keys, by JSON Pointer into options.
};

/// An argument of a query, a command or a workflow, a field of a topic, a header of a route.
struct Argument {
	std::string name;  ///< Its name.
	std::string about; ///< What it is for.
	data::Field type;  ///< Its type, the named types in it (`:of order-line`) already in place.
};

/// The other end of a reference: `:has {:lines (many :of lines :by order)}`.
struct Relation {
	std::string name;  ///< What a pull calls it.
	std::string model; ///< The model whose records refer here.
	std::string by;    ///< Their field that does.
	bool many = true;  ///< A list; else the one record.
};

/// A kind of record.
struct Model : Definition {
	std::string one;                          ///< The word for one of them: `dish`.
	std::string store = "main";               ///< The resource that keeps them.
	std::vector<Relation> has;                ///< The other ends of references to it.
	std::set<std::string> privateFields;      ///< Fields never in a log or a replay, nor in what runs for an agent.
	std::map<std::string, std::string> files; ///< Fields of the type `file`, and the resource each is kept by.
	data::Model fields;                       ///< Its fields and version, as the store reads them.
};

struct PullBeyond;

/// What to take of a record, and of those it leads to: `[state total {:lines [count {:dish [name]}]}]`.
struct Pull {
	std::vector<std::string> fields; ///< Fields of the record itself.
	std::vector<PullBeyond> through; ///< References and relations, and what to take beyond each.
	std::vector<std::string> said{}; ///< A caller's pull: `fields` by the names it said, which may be older ones.
};
/// What to take beyond a reference or a relation. A type of its own: a pair would have to know Pull whole.
struct PullBeyond {
	std::string name; ///< The reference or the relation: `lines`.
	Pull pull;        ///< What to take there.
};

/// A named, typed read.
struct Query : Definition {
	std::vector<Argument> arguments;  ///< What a caller may give.
	std::vector<std::string> roles;   ///< The roles it is offered to; none named: every role that may read it.
	std::string from;                 ///< A shape's model; "" for a function.
	json where = json::object();      ///< A shape's conditions; code is `{"lisp": text}`.
	json sort = json::array();        ///< Its order.
	std::optional<std::size_t> limit; ///< Its own limit.
	bool one = false;                 ///< A single record or nothing, not a list.
	std::optional<Pull> pull;         ///< What to take of each record; nothing: its fields.
	bool own = false; ///< Not the program's: every server's, for whoever keeps it (Program::ownQueries()).
	bool byPrivate = false; ///< Whether its `:where` or `:sort` goes by a private field: it isn't there for an agent.
};

/// A named, typed write: one transaction, one journal entry.
struct Command : Definition {
	std::vector<Argument> arguments;    ///< What a caller gives.
	std::string returns;                ///< The model of the record it answers with, or "".
	bool undo = false;                  ///< Whether its caller may take it back.
	std::optional<Condition> undoWhile; ///< Only while this holds of the record it answered with.
};

/// Who a viewer is.
struct Role : Definition {
	std::string from;            ///< `code` (how they signed in), or a model whose record says so.
	json where = json::object(); ///< Which record of that model.
};

/// Who may, or what must hold.
struct Rule : Definition {
	/// What kind of rule it is.
	enum class Kind : std::uint8_t {
		May,    ///< Lets roles do something.
		Always, ///< Must hold of a record, whoever writes it.
		Never   ///< Must not hold.
	};
	Kind says = Kind::May;           ///< Which.
	std::vector<std::string> models; ///< The models it is about; none: all of them (`:on all`).
	std::vector<std::string> roles;  ///< May: who.
	std::set<std::string> actions;   ///< May: `read`, commands' names, or `run` for every command.
	std::optional<Condition> holds;  ///< May: only where this holds (`:when`). Always, Never: what they say.
	std::optional<std::set<std::string>> fields; ///< May: only these fields.
	json instead;                                ///< What a refused caller can do next, or null.
};

/// A check of the app's own that runs before a call.
struct Middleware : Definition {
	std::set<std::string> verbs; ///< The verbs it stands before; none: all.
	std::set<std::string> roles; ///< The roles; none: all.
	std::set<std::string> only;  ///< The queries and commands; none: all.
	json instead;                ///< What a refused caller can do next, or null.
};

/// What one viewer can ask of the server (`:limits`, RFC 0009 section 15).
struct Bounds {
	std::int64_t runMs = 200;          ///< The time one run may take.
	std::size_t operations = 10000000; ///< The work one run may do.
	std::size_t bytes = 64U << 20U;    ///< The memory one run may use.
	std::size_t queryRows = 1000;      ///< The most records a query gives, whatever its `:limit`.
	std::size_t listRows = 100;        ///< What a query with no `:limit` gives.
	std::size_t bodyKb = 64;           ///< The size of one message.
	std::size_t runsPerMinute = 60;    ///< The runs of one viewer.
	std::size_t watches = 32;          ///< The watches of one connection.
};

} // namespace affresco::server
