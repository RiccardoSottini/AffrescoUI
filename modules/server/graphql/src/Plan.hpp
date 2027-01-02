#pragma once

/// @file
/// What an operation takes, worked out: its fragments put in, its fields of one name put together, its variables given
/// and its skipped parts left out. The answer is written by going through it.

#include "affresco/graphql/Document.hpp"
#include "affresco/graphql/Schema.hpp"

#include <affresco/core/Json.hpp>

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace affresco::graphql {

/// One field to answer.
struct Step {
	std::string key;                      ///< What it is answered under.
	const Field* field = nullptr;         ///< Which.
	json arguments = json::object();      ///< Its arguments as the server takes them, by their names on the server.
	std::vector<Step> steps{};            ///< What is taken inside it, when that is an object.
	std::vector<const Selection*> from{}; ///< Where the document asks for it.
	Location at{};                        ///< The first of those places.
};

/// An answer that is larger than one may be.
class TooMuch : public std::runtime_error {
public:
	TooMuch() : std::runtime_error("This asks for more than one answer may hold: ask for less.") {}
};

/// Counts what an answer holds.
class Budget {
public:
	/// Counts a value. @param bytes Those of its text. @throws TooMuch If the answer is too large with it.
	void spend(std::size_t bytes = 0) {
		bytes_ += bytes;
		if(++values_ > Limits::answerValues || bytes_ > Limits::answerBytes) throw TooMuch();
	}

private:
	std::size_t values_ = 0; ///< Values so far.
	std::size_t bytes_ = 0;  ///< Bytes of their texts.
};

} // namespace affresco::graphql
