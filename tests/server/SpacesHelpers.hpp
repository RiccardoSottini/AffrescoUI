#pragma once

/// @file
/// Osteria with people's own spaces beside it.

#include "Lent.hpp"

#include <affresco/spaces/Spaces.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::spaces {

using server::Answer;
using server::Change;
using server::Refusal;
using server::RefusalKind;
using server::Request;
using server::Result;
using server::Verb;
using server::Viewer;
using server::test::done;
using server::test::Lent;
using server::test::refused;
using server::test::Room;
using server::test::the;

/// A file of a space. @param space The space's name. @param text Its definitions. @return It, with its name above.
inline std::string file(const std::string& space, const std::string& text) {
	return "(ns osteria.spaces." + space + ".list)\n\n" + text;
}

/// A list with one thing in it to keep, to read and to do. @param more Definitions besides. @return Them.
inline std::string aList(const std::string& more = "") {
	return R"lisp((defmodel notes "What is noted."
  :one note
  :fields {:text (string :required true :maxLength 20000)})
(defquery all "All of it." :from notes)
(defcommand note "Notes something."
  :arguments {:text {:type (string :required true :maxLength 20000) :description "What."}}
  :undo {}
  [text]
  (insert "notes" :fields {:text text}))
)lisp" + more;
}

/// The server, and the spaces beside it.
struct Town {
	/// Opens it. @param change Changes what the spaces are handed.
	explicit Town(const std::function<void(Options&)>& change = {}) {
		Options options;
		options.folder = std::string(AFFRESCOUI_EXAMPLES) + "/osteria/spaces";
		options.clock = [this] { return *at.room.clock; };
		options.ids = [this] { return "id" + std::to_string(++ids); };
		options.stopwatch = [this] { return time; };
		options.grants = at.signIn.grants();
		options.wake = [this] { ++wakes; };
		if(change) change(options);
		given = std::move(options);
		at.room.give("staff", {{"id", "s2"}, {"person", "carlo"}, {"name", "Carlo"}, {"role", "kitchen"}});
		at.room.give("staff", {{"id", "s3"}, {"person", "dora"}, {"name", "Dora"}, {"role", "kitchen"}});
		stand();
	}
	~Town() { server().stand(nullptr); }
	Town(const Town&) = delete;
	Town& operator=(const Town&) = delete;
	Town(Town&&) = delete;
	Town& operator=(Town&&) = delete;

	/// Opens the spaces, again if they were: as a server that starts does.
	void stand() {
		server().stand(nullptr);
		spaces.reset();
		spaces = std::make_shared<Spaces>(server(), given);
		server().stand(spaces);
		for(const std::string& problem : spaces->problems()) MESSAGE(problem);
	}
	/// The server. @return It.
	server::Server& server() { return at.room.server; }
	/// One of the staff, by a token. @param person `carlo`, `dora` or `ana`, the owner. @return Them.
	Viewer staff(const std::string& person) { return at.in("token", at.signIn.give({.way = "token", .id = person})); }
	/// Changes a space. @param who Who. @param space Which. @param base The version they saw. @param text Its file's.
	/// @return The answer.
	Answer change(const Viewer& who, const std::string& space, int base, const std::string& text) const {
		return spaces->ask(who, {{"do", "change"},
		                         {"space", space},
		                         {"base", base},
		                         {"about", "Something new."},
		                         {"files", {{"list.lisp", file(space, text)}}}});
	}
	/// Sees to all the work there is.
	void work() const {
		for(int turns = 0; spaces->turn() && turns < 100; ++turns) {
		}
	}

	std::int64_t time = 0;          ///< The stopwatch, in microseconds: it stands still.
	int ids = 0;                    ///< The ids given.
	int wakes = 0;                  ///< How often a turn was asked for.
	Lent at;                        ///< The server, and who may enter.
	Options given;                  ///< What the spaces are handed.
	std::shared_ptr<Spaces> spaces; ///< They.
};

} // namespace affresco::spaces
