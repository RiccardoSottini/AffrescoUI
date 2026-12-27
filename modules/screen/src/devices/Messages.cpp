/// @file
/// devices: long messages in parts, the budgets of what a device sends, and records in messages (Messages.hpp).

#include "Messages.hpp"

#include <algorithm>
#include <random>
#include <utility>

namespace affresco::devices {

namespace {

/// Where to cut a text so that no character is split.
/// @param text The text, UTF-8.
/// @param at Where it would be cut.
/// @return There, or up to three bytes before.
std::size_t cutBefore(std::string_view text, std::size_t at) {
	if(at >= text.size()) return text.size();
	std::size_t cut = at;
	while(cut > at - 3 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) --cut;
	return cut;
}

} // namespace

void sendMessage(Channel& channel, const json& message) {
	const std::string text = message.dump(-1, ' ', false, json::error_handler_t::replace);
	if(text.size() <= FlowLimits::partBytes) {
		channel.send(text);
		return;
	}
	for(std::size_t start = 0; start < text.size();) {
		const std::size_t end = cutBefore(text, start + FlowLimits::partBytes);
		const json part = {{"type", "part"}, {"last", end == text.size()}, {"text", text.substr(start, end - start)}};
		channel.send(part.dump());
		start = end;
	}
}

bool can(const json& message, const char* what) {
	const json& said = member(message, "can");
	return said.is_array() && std::ranges::find(said, json(what)) != said.end();
}

std::size_t longestFrom(std::string_view beginning) {
	static constexpr std::string_view start = R"({"type":")";
	if(!beginning.starts_with(start)) return HomeLimits::smallBytes;
	const std::string_view rest = beginning.substr(start.size());
	const std::string_view type = rest.substr(0, rest.find('"'));
	if(type == "write" || type == "change") return HomeLimits::messageBytes;
	if(type == "continue") return ContinueLimits::messageBytes;
	if(type == "part") return FlowLimits::partBytes * 8U; // its text, escaped
	return type == "ask" ? 6U * HomeLimits::askBytes + 4U * HomeLimits::askDetails : HomeLimits::smallBytes;
}

std::size_t Assembler::longest(std::string_view text) const {
	return longest_ ? longest_(text) : std::max(most_, FlowLimits::partBytes * 8U);
}

json Assembler::read(const std::string& text) const {
	if(text.size() > longest(text)) throw DocumentError("a message longer than a device may send");
	json message = parseUntrusted(text);
	if(!message.is_object()) throw DocumentError("a message that isn't an object");
	// A key said twice: the last counts, and its kind may be another than the one the text begins with
	const std::string beginning = R"({"type":")" + textOf(message, "type") + '"';
	if(longest_ && text.size() > longest(beginning)) throw DocumentError("a message longer than a device may send");
	return message;
}

std::optional<json> Assembler::take(const std::string& text) {
	const auto refuse = [this](const char* why) {
		joined_.clear();
		throw DocumentError(why);
	};
	json message = read(text);
	if(textOf(message, "type") != "part") {
		if(!joined_.empty()) refuse("a message inside another's parts");
		if(text.size() > most_) refuse("a message longer than a device may send");
		return message;
	}
	joined_ += textOf(message, "text");
	if(joined_.size() > std::min(most_, longest(joined_))) refuse("a message longer than a device may send");
	if(member(message, "last") != true) return std::nullopt;
	message = read(std::exchange(joined_, {}));
	if(textOf(message, "type") == "part") refuse("a message that isn't an object");
	return message;
}

bool Allowance::spend(double amount, double now) noexcept {
	if(used_ && now > at_) left_ = std::min(most_, left_ + (now - at_) * perSecond_);
	at_ = now;
	used_ = true;
	if(left_ < amount) return false;
	left_ -= amount;
	return true;
}

json toMessage(const data::PlacedRecord& record) {
	return {{"id", record.record.id},
	        {"created", record.record.created},
	        {"updated", record.record.updated},
	        {"at", record.sequence},
	        {"fields", record.record.fields}};
}

data::PlacedRecord recordIn(const json& value) {
	const json& created = member(value, "created");
	const json& updated = member(value, "updated");
	const json& fields = member(value, "fields");
	const std::uint64_t at = numberOf(value, "at");
	if(!created.is_number_integer() || !updated.is_number_integer() || !fields.is_object() || at == 0)
		throw DocumentError("a record that isn't one");
	return {static_cast<std::int64_t>(at),
	        {textOf(value, "id"), created.get<std::int64_t>(), updated.get<std::int64_t>(), fields}};
}

const json& member(const json& value, const char* key) {
	static const json none;
	if(!value.is_object()) return none;
	const auto found = value.find(key);
	return found == value.end() ? none : *found;
}

std::string textOf(const json& value, const char* key) {
	const json& text = member(value, key);
	return text.is_string() ? text.get<std::string>() : std::string();
}

std::uint64_t numberOf(const json& value, const char* key) {
	const json& number = member(value, key);
	return number.is_number_unsigned() || (number.is_number_integer() && number.get<std::int64_t>() >= 0)
	           ? number.get<std::uint64_t>()
			   : 0U;
}

std::string randomName() {
	static constexpr std::string_view letters = "abcdefghijklmnopqrstuvwxyz234567";
	std::random_device random; // the system's own source
	std::string name;
	for(int i = 0; i < 32; ++i) name += letters[random() % letters.size()];
	return name;
}

} // namespace affresco::devices
