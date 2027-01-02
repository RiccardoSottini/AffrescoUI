/// @file
/// Whether a rule about measurements holds (Judging.hpp).

#include "affresco/infrastructure/Judging.hpp"

#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

namespace {

/// A rule's test, with what reads its measurements. What is true is 1, what isn't 0.
class Judge {
public:
	/// Holds what it reads with. @param measuring It.
	explicit Judge(const Measuring& measuring) : measuring_(measuring) {}
	/// What a part of a test comes to. @param test It, which was checked: it isn't deep. @return It, or std::nullopt.
	// NOLINTNEXTLINE(misc-no-recursion): bounded by the check
	[[nodiscard]] std::optional<double> value(const json& test) const {
		if(test.is_number()) return test.get<double>();
		if(test.is_object()) return measuring_("read", test.at("read").get<std::string>());
		const std::string word = test.at(0).get<std::string>();
		if(word == "waiting" || word == "oldest") return measuring_(word, test.at(1).at("read").get<std::string>());
		if(word == "and" || word == "or") return either(test, word == "or");
		std::vector<double> parts;
		for(std::size_t i = 1; i < test.size(); ++i) {
			const std::optional<double> part = value(test[i]);
			if(!part) return std::nullopt;
			parts.push_back(*part);
		}
		if(word == "not") return parts[0] == 0 ? 1 : 0;
		if(const std::optional<bool> yes = compared(word, parts)) return *yes ? 1 : 0;
		return reckoned(word, parts);
	}

private:
	/// A list of which one is enough to decide. @param test It. @param enough What decides it: true for `or`.
	/// @return It; std::nullopt when nothing decides it and a part isn't known.
	// NOLINTNEXTLINE(misc-no-recursion): as value()
	[[nodiscard]] std::optional<double> either(const json& test, bool enough) const {
		bool isKnown = true;
		for(std::size_t i = 1; i < test.size(); ++i) {
			const std::optional<double> part = value(test[i]);
			if(part && (*part != 0) == enough) return enough ? 1 : 0;
			isKnown = isKnown && part;
		}
		if(!isKnown) return std::nullopt;
		return enough ? 0 : 1;
	}
	/// A comparison. @param word It. @param parts Its two parts. @return Whether it holds; std::nullopt if it isn't
	/// one.
	[[nodiscard]] static std::optional<bool> compared(std::string_view word, const std::vector<double>& parts) {
		if(word == "<") return parts[0] < parts[1];
		if(word == "<=") return parts[0] <= parts[1];
		if(word == ">") return parts[0] > parts[1];
		if(word == ">=") return parts[0] >= parts[1];
		if(word == "=") return parts[0] == parts[1];
		if(word == "not=") return parts[0] != parts[1];
		return std::nullopt;
	}
	/// A sum. @param word `+`, `-`, `*` or `/`. @param parts Its parts. @return It; std::nullopt if it is no number.
	[[nodiscard]] static std::optional<double> reckoned(std::string_view word, const std::vector<double>& parts) {
		double made = parts[0];
		if(word == "-" && parts.size() == 1) return -made;
		for(std::size_t i = 1; i < parts.size(); ++i) {
			if(word == "+") made += parts[i];
			else if(word == "-") made -= parts[i];
			else if(word == "*") made *= parts[i];
			else made /= parts[i];
		}
		return std::isfinite(made) ? std::optional(made) : std::nullopt;
	}

	const Measuring& measuring_; ///< Reads what a test names.
};

} // namespace

std::optional<bool> holds(const Expectation& rule, const Measuring& measuring) {
	const std::optional<double> value = Judge(measuring).value(rule.always);
	if(!value) return std::nullopt;
	return (*value != 0) != rule.never;
}

} // namespace affresco::infrastructure
