/// @file
/// @brief Fuzzes translations and the locale's formats (format's Strings.hpp and Locale.hpp): a revision can give a
/// document any "strings" section and `t()` any parameters, and an expression can give the locale's formats any text
/// and number of the document's.
///
/// The input is a "strings" section (JSON), then a NUL, then the parameters (JSON). The section is checked as a
/// document's is; when it passes, every message is checked again and formatted with the parameters in every locale
/// of the subset, and every key is translated in each. Then the parameters' texts and numbers go through the
/// locale's formats as patterns, styles, codes, units and values. Whatever the input, each step gives a text or
/// throws DocumentError: nothing else is thrown, crashes or hangs.

#include "Fuzz.hpp"

#include "Locale.hpp"
#include "Strings.hpp"
#include "Value.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using affresco::json;
namespace format = affresco::format;
namespace locale = affresco::format::detail;

constexpr std::size_t messagesFormatted = 16; ///< Messages formatted per input, so one input stays quick.
constexpr std::size_t valuesUsed = 8;         ///< Texts, and numbers, of the parameters used per input.

/// @brief The texts and the numbers among the parameters' values, a few of each.
struct Arguments {
	std::vector<std::string> texts; ///< Texts, as patterns, styles, codes and units.
	std::vector<double> numbers;    ///< Numbers, as values, times and amounts.
};

/// @brief Takes the texts and numbers of the parameters' values (an object's, or a list's).
/// @param parameters The parameters.
/// @return A few of each.
Arguments argumentsOf(const json& parameters) {
	Arguments arguments;
	if(!parameters.is_structured()) return arguments;
	for(const json& value : parameters) {
		if(value.is_string() && arguments.texts.size() < valuesUsed)
			arguments.texts.push_back(value.get<std::string>());
		if(value.is_number() && arguments.numbers.size() < valuesUsed) arguments.numbers.push_back(value.get<double>());
	}
	return arguments;
}

/// @brief Checks the section as a document's is, and formats and translates its messages in every locale.
/// @param section The "strings" section.
/// @param parameters The parameters of every message.
void formatStrings(const json& section, const json& parameters) {
	try {
		format::checkStrings(section, "strings");
	} catch(const affresco::DocumentError&) {
		return; // refused, as the document would be
	}
	const json document = {{"strings", section}};
	format::Strings strings;
	strings.read(document);
	const format::Value values = format::Value::fromJson(parameters);
	std::vector<std::pair<std::string, std::string>> messages; // key, message
	for(const auto& [name, table] : section.items())
		if(table.is_object())
			for(const auto& [key, message] : table.items())
				if(message.is_string() && messages.size() < messagesFormatted) messages.emplace_back(key, message);
	for(const auto& [key, message] : messages) {
		std::vector<std::string> read;
		if(!format::checkMessage(message, read).empty())
			affresco::fuzz::broken("a message the section passed is valid");
		(void)format::checkTranslation(section, json::array({{{"$value", key}}, {{"$object", parameters}}}));
		(void)format::checkTranslation(section, json::array({{{"$value", key}}}));
	}
	for(const locale::LocaleData& data : locale::localeData()) {
		strings.select(data.tag);
		for(const auto& [key, message] : messages) {
			(void)format::formatMessage(message, values, data);
			(void)strings.translate(key, values);
		}
	}
}

/// @brief Runs the parameters' texts and numbers through one locale's formats.
/// @param data The locale.
/// @param arguments The texts and numbers.
void formatValues(const locale::LocaleData& data, const Arguments& arguments) {
	const std::array<double, 3> fixed = {0.0, -1.5, 1.6e12};
	std::vector<double> numbers(fixed.begin(), fixed.end());
	numbers.insert(numbers.end(), arguments.numbers.begin(), arguments.numbers.end());
	for(const double number : numbers) {
		for(int decimals = 0; decimals <= 20; decimals += 10) {
			(void)locale::formatNumber(data, number, decimals, std::max(decimals, 3));
			(void)locale::formatPercent(data, number, decimals);
		}
		for(const std::string& text : arguments.texts) {
			(void)locale::formatDate(data, number, text, true);
			(void)locale::formatTime(data, number, text, true);
			(void)locale::formatCurrency(data, number, text);
			std::string relative;
			(void)locale::formatRelative(data, number, text, relative);
		}
	}
	(void)locale::formatList(data, arguments.texts, false);
	(void)locale::formatList(data, arguments.texts, true);
}

/// @brief The sign of a comparison.
/// @param order Negative, zero or positive.
/// @return -1, 0 or 1.
int signOf(int order) noexcept { return (order > 0) - (order < 0); }

/// @brief Runs the parameters' texts through what doesn't depend on the locale.
/// @param arguments The texts.
void compareTexts(const Arguments& arguments) {
	for(const std::string& text : arguments.texts) {
		(void)locale::changeCase(text, true);
		(void)locale::changeCase(text, false);
		(void)locale::normalizeTag(text);
		(void)locale::findLocale(text);
		for(const std::string& other : arguments.texts)
			if(signOf(locale::compareText(text, other)) != -signOf(locale::compareText(other, text)))
				affresco::fuzz::broken("comparing two texts both ways gives opposite orders");
	}
}

} // namespace

/// @brief Silences the log before the first input.
/// @return 0.
extern "C" int LLVMFuzzerInitialize(int* /*argc*/, char*** /*argv*/) {
	affresco::fuzz::silenceLog();
	return 0;
}

/// @brief libFuzzer's entry point: checks the input's "strings" section and formats each message with its parameters.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	const std::string_view input = affresco::fuzz::text(data, size);
	const std::size_t split = std::min(input.find('\0'), input.size());
	const json section = affresco::fuzz::untrusted(input.substr(0, split));
	json parameters = split < input.size() ? affresco::fuzz::untrusted(input.substr(split + 1)) : json(nullptr);
	if(parameters.is_discarded()) parameters = nullptr;
	try {
		if(!section.is_discarded()) formatStrings(section, parameters);
		const Arguments arguments = argumentsOf(parameters);
		for(const locale::LocaleData& each : locale::localeData()) formatValues(each, arguments);
		compareTexts(arguments);
	} catch(const affresco::DocumentError&) { // NOLINT(bugprone-empty-catch): a refusal that names its place
	}
	return 0;
}
