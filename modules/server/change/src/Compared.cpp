/// @file
/// Comparing conditions over every value they can tell apart (Compared.hpp).

#include "Compared.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace affresco::change {

namespace {

using server::Condition;
using server::Expression;
using server::Operand;
/// What a condition does.
using Op = server::Condition::Op;

/// An operand's name: `it.order.table`. @param operand It, not a constant. @return It.
std::string keyOf(const Operand& operand) {
	std::string key = operand.from == Operand::From::It ? "it" : operand.from == Operand::From::Was ? "was" : "viewer";
	for(const std::string& part : operand.path) key += "\x1f" + part;
	return key;
}

/// What is known of a value that conditions look at.
struct Looked {
	std::set<double> numbers;     ///< The numbers it is compared with.
	std::set<std::string> texts;  ///< The texts.
	std::set<std::string> lists;  ///< The lists and maps, written.
	std::set<std::string> others; ///< The values it is compared with.
	std::vector<json> values;     ///< What it may be, in the cases.
};

/// The values and the pieces of code that conditions look at, and what each may be.
class Cases {
public:
	/// Adds a condition. @param side It.
	void add(const Side& side) {
		if(side.condition) add(*side.condition, side);
	}
	/// Works out what each value may be, once every condition is there.
	void fill() {
		spread();
		for(auto& [key, looked] : looked_) valuesOf(looked, looked.others.size() + 1);
	}
	/// How many cases there are. @return The number, or std::nullopt for more than mostCases.
	[[nodiscard]] std::optional<std::size_t> count() const {
		std::size_t all = 1;
		for(const auto& [key, looked] : looked_) {
			all *= looked.values.size();
			if(all > mostCases) return std::nullopt;
		}
		for(std::size_t i = 0; i < codes_.size(); ++i) {
			all *= 2;
			if(all > mostCases) return std::nullopt;
		}
		return all;
	}
	/// Takes a case. @param choose Gives a number below another, for each value in turn.
	void take(const std::function<std::size_t(std::size_t)>& choose) {
		for(const auto& [key, looked] : looked_) chosen_[key] = &looked.values[choose(looked.values.size())];
		for(auto& [name, holds] : codes_) holds = choose(2) == 1;
	}
	/// Whether a condition holds in the case taken. @param side It. @return Whether.
	[[nodiscard]] bool passes(const Side& side) const {
		if(!side.condition) return true;
		const auto valueOf = [&](const Operand& operand) -> const json& { return *chosen_.at(keyOf(operand)); };
		const auto run = [&](const Expression& code) { return codes_.at((*side.nameOf)(code.text)); };
		return server::holdsWith(*side.condition, valueOf, run, codes_.at(deleted)).value_or(false);
	}

private:
	static constexpr const char* deleted = "(deleted? it)"; ///< Whether the record is taken out, as a piece of code.

	/// Adds a condition's parts. @param condition It. @param side Whose it is.
	void add(const Condition& condition, const Side& side) {
		for(const Condition& part : condition.parts) add(part, side);
		if(condition.op == Op::Code) codes_[(*side.nameOf)(condition.code.text)] = false;
		const bool alone = condition.op == Op::Truthy || condition.op == Op::Nil;
		const bool two = condition.op == Op::Equal || condition.op == Op::Less || condition.op == Op::LessEqual ||
		                 condition.op == Op::Greater || condition.op == Op::GreaterEqual;
		if(alone || two) look(condition.left);
		if(!two) return;
		look(condition.right);
		meet(condition.left, condition.right);
		meet(condition.right, condition.left);
	}
	/// Notes a value that is looked at. @param operand It.
	void look(const Operand& operand) {
		if(operand.from != Operand::From::Value) looked_.try_emplace(keyOf(operand));
	}
	/// Notes what a value is compared with. @param operand It. @param with The other side.
	void meet(const Operand& operand, const Operand& with) {
		if(operand.from == Operand::From::Value) return;
		Looked& looked = looked_[keyOf(operand)];
		if(with.from != Operand::From::Value) looked.others.insert(keyOf(with));
		else if(with.value.is_number()) looked.numbers.insert(with.value.get<double>());
		else if(with.value.is_string()) looked.texts.insert(with.value.get<std::string>());
		else looked.lists.insert(with.value.dump());
	}
	/// Gives values compared with each other the same constants, and the same number of values between them.
	void spread() {
		for(bool grew = true; grew;) {
			grew = false;
			for(auto& [key, looked] : looked_) {
				for(const std::string& name : std::set<std::string>(looked.others)) {
					Looked& other = looked_.at(name);
					const auto size = [&] {
						return other.numbers.size() + other.texts.size() + other.lists.size() + other.others.size();
					};
					const std::size_t was = size();
					other.lists.insert(looked.lists.begin(), looked.lists.end());
					other.numbers.insert(looked.numbers.begin(), looked.numbers.end());
					other.texts.insert(looked.texts.begin(), looked.texts.end());
					other.others.insert(looked.others.begin(), looked.others.end());
					grew = grew || size() != was;
				}
			}
		}
	}
	/// Lists what a value may be. @param looked It. @param between How many values each gap gets: one for each value
	/// it is compared with, so that they can all differ there.
	static void valuesOf(Looked& looked, std::size_t between) {
		looked.values = {json(), json(true), json(false)};
		if(looked.others.empty() && looked.numbers.empty() && looked.texts.empty() && looked.lists.empty())
			return; // only asked whether it is there
		for(const std::string& list : looked.lists) looked.values.push_back(json::parse(list));
		for(std::size_t i = 0; i < between; ++i) looked.values.push_back(json::array({"\1", i}));
		const std::vector<double> numbers(looked.numbers.begin(), looked.numbers.end());
		const auto within = [&](double low, double high) {
			for(std::size_t i = 1; i <= between; ++i)
				looked.values.emplace_back(low +
				                           (high - low) * static_cast<double>(i) / static_cast<double>(between + 1));
		};
		const double least = numbers.empty() ? 0 : numbers.front();
		const double most = numbers.empty() ? 0 : numbers.back();
		within(least - static_cast<double>(between) - 1, least);
		for(std::size_t i = 0; i < numbers.size(); ++i) {
			looked.values.emplace_back(numbers[i]);
			if(i + 1 < numbers.size()) within(numbers[i], numbers[i + 1]);
		}
		within(most, most + static_cast<double>(between) + 1);
		// Texts sort by their bytes: what follows one at once is it with a zero byte after it
		looked.values.emplace_back("");
		for(const std::string& text : looked.texts) looked.values.emplace_back(text);
		looked.texts.insert("");
		for(const std::string& text : looked.texts)
			for(std::size_t i = 1; i <= between; ++i) looked.values.emplace_back(text + std::string(i, '\0'));
	}

	std::map<std::string, Looked> looked_;                ///< The values looked at, by name.
	std::map<std::string, bool> codes_{{deleted, false}}; ///< The pieces of code, by name, and what each says now.
	std::map<std::string, const json*> chosen_;           ///< The case taken.
};

/// Whether two sides name a piece of code only one of them has. @param before The old. @param after The new.
/// @return Whether some code isn't the same.
bool codeDiffers(const std::vector<Side>& before, const std::vector<Side>& after) {
	const auto names = [](const std::vector<Side>& sides) {
		std::set<std::string> found;
		const std::function<void(const Condition&, const Side&)> look = [&](const Condition& condition,
		                                                                    const Side& side) {
			for(const Condition& part : condition.parts) look(part, side);
			if(condition.op == Op::Code) found.insert((*side.nameOf)(condition.code.text));
		};
		for(const Side& side : sides)
			if(side.condition) look(*side.condition, side);
		return found;
	};
	return names(before) != names(after);
}

/// A side of a comparison, written. @param operand It. @return It.
std::string written(const Operand& operand) {
	return operand.from == Operand::From::Value ? "=" + operand.value.dump() : keyOf(operand);
}

} // namespace

std::string written(const Side& side) {
	if(!side.condition) return "always";
	const std::function<std::string(const Condition&)> write = [&](const Condition& condition) {
		std::string text = "(" + std::to_string(static_cast<int>(condition.op));
		for(const Condition& part : condition.parts) text += " " + write(part);
		if(condition.op == Op::Code) return text + " " + (*side.nameOf)(condition.code.text) + ")";
		return text + " " + written(condition.left) + " " + written(condition.right) + ")";
	};
	return write(*side.condition);
}

Compared letsMore(const std::vector<Side>& before, const std::vector<Side>& after, std::uint64_t seed) {
	Compared found;
	std::set<std::string> old;
	for(const Side& side : before) old.insert(written(side));
	std::vector<Side> left; // the new ones that aren't there already
	std::ranges::copy_if(after, std::back_inserter(left),
	                     [&](const Side& side) { return !old.contains(written(side)); });
	if(left.empty() || std::ranges::any_of(before, [](const Side& side) { return !side.condition; })) return found;

	found.code = codeDiffers(before, left);
	Cases cases;
	for(const Side& side : before) cases.add(side);
	for(const Side& side : left) cases.add(side);
	cases.fill();
	const auto passes = [&](const Side& side) { return cases.passes(side); };
	const auto look = [&](const std::function<std::size_t(std::size_t)>& choose) {
		cases.take(choose);
		++found.tried;
		found.more = std::ranges::any_of(left, passes) && std::ranges::none_of(before, passes);
	};
	if(const std::optional<std::size_t> all = cases.count()) {
		for(std::size_t i = 0; i < *all && !found.more; ++i) {
			std::size_t rest = i;
			look([&](std::size_t most) { return std::exchange(rest, rest / most) % most; });
		}
		return found;
	}
	found.decided = false;
	std::uint64_t state = seed;
	for(std::size_t i = 0; i < sampledCases && !found.more; ++i)
		look([&](std::size_t most) { // splitmix64: the same everywhere
			std::uint64_t mixed = (state += 0x9e3779b97f4a7c15U);
			mixed = (mixed ^ (mixed >> 30U)) * 0xbf58476d1ce4e5b9U;
			mixed = (mixed ^ (mixed >> 27U)) * 0x94d049bb133111ebU;
			return static_cast<std::size_t>((mixed ^ (mixed >> 31U)) % most);
		});
	return found;
}

} // namespace affresco::change
