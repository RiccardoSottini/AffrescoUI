#pragma once

/// @file
/// The example with a fault planted in it, and what its evidence is asked with.

#include "Osteria.hpp"

#include <affresco/evidence/Evidence.hpp>
#include <affresco/server/Cases.hpp>

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace affresco::server::test {

/// The example's folder. @return It.
inline std::string osteriaFolder() { return std::string(AFFRESCOUI_EXAMPLES) + "/osteria"; }

/// The example's program, some definitions written anew. @param written Texts by `area/file/name`; "" takes one out.
/// @return It.
inline std::shared_ptr<const Program> changed(const std::map<std::string, std::string>& written) {
	json document = readServer(osteriaFolder() + "/server/index.server.lisp");
	for(const auto& [at, text] : written) {
		const json::json_pointer place("/program/" + at);
		if(text.empty()) document.at(place.parent_pointer()).erase(place.back());
		else document[place] = text;
	}
	try {
		return std::make_shared<const Program>(document, "c2");
	} catch(const ProgramError& error) {
		for(const Finding& finding : error.findings()) MESSAGE(finding.text());
		throw;
	}
}

/// The example, an order summed at the prices of now: changing a price then breaks the total of an open order, and no
/// written case sees it. @return It.
inline std::shared_ptr<const Program> atTodaysPrices() {
	return changed({{"orders/service.lisp/sum-of-lines",
	                 "(defn sum-of-lines \"What lines come to.\" [order]\n"
	                 "  (reduce + (map #(* (:count %) (:price (record \"dishes\" (:dish %)))) (:lines order))))"}});
}

/// What is asked of a program, with the example's cases and answers. @param after The program. @param before The
/// program it changes, or nullptr. @return The question.
inline evidence::Question questionOf(std::shared_ptr<const Program> after,
                                     std::shared_ptr<const Program> before = nullptr) {
	evidence::Question question;
	question.before = std::move(before);
	question.after = std::move(after);
	for(const char* area : {"menu", "orders", "kitchen", "payments"})
		for(Case& one : readCases(osteriaFolder() + "/server/" + area + "/access.cases.lisp"))
			question.cases.push_back(std::move(one));
	question.workCases = readCases(osteriaFolder() + "/server/payments/work.cases.lisp");
	for(const char* connection : {"payments", "printer"})
		question.answers.push_back(osteriaFolder() + "/infrastructure/cases/" + connection + ".answers.lisp");
	question.budget = {.ms = 60000, .calls = 1500}; // the calls bound it, so that it is the same on a slow machine
	return question;
}

/// One piece of a question. @param question It. @param name The piece. @return It.
inline evidence::Piece pieceOf(evidence::Question question, const std::string& name) {
	question.only = {name};
	const std::vector<evidence::Piece> pieces = gather(question);
	REQUIRE(pieces.size() == 1);
	CHECK(pieces.front().name == name);
	return pieces.front();
}

/// The part of a piece about one thing. @param piece The piece. @param name The part's name. @return It.
inline evidence::Part partOf(const evidence::Piece& piece, const std::string& name) {
	for(const evidence::Part& part : piece.parts)
		if(part.name == name) return part;
	FAIL("no part " << name);
	return {};
}

} // namespace affresco::server::test
