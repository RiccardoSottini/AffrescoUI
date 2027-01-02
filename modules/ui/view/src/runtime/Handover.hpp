#pragma once

/// @file
/// format::Handover: what the person is in the middle of in this runtime, for another device of theirs to go on with:
/// the field with the focus, how far the lists are scrolled, and which places of the state stay behind (a password).

#include "affresco/core/Json.hpp"
#include "affresco/format/Portals.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace affresco {
class Panel;
} // namespace affresco

namespace affresco::format {

struct ViewEngine;
struct Record;

/// Says what the person is at, and brings a runtime there.
///
/// A password never leaves: a secret field's text isn't told, nor is a place of the state one is bound to, one that
/// holds what was typed in one, or one with a member of that name when the field's place can't be told ahead.
/// Invariants: main thread only; costs nothing but a note for each character typed in a secret field.
class Handover {
public:
	static constexpr std::size_t maxScrolls = 32;                       ///< Scrolled panels told of, and taken.
	static constexpr std::size_t maxTextBytes = std::size_t{256} << 10; ///< The longest text of a field.

	/// Nothing noted yet.
	/// @param engine The runtime; outlives this object.
	explicit Handover(ViewEngine& engine) noexcept : engine_(engine) {}

	/* Telling */

	/// The field with the focus.
	/// @return `{"id": "#id", "item"?, "text"?, "caret"?: [line, column]}`, "item" being its row's identity and "text"
	/// what an input shows, unless it is secret or too long; null when nothing that can be named has the focus.
	[[nodiscard]] json focus() const;
	/// How far the panels with an id are scrolled.
	/// @return `[["#id", x, y, item?]]`.
	[[nodiscard]] json scrolls() const;
	/// The state places that stay on this device whatever they hold: secret fields' own, and what the sounds say of
	/// themselves ("into").
	/// @return JSON Pointers.
	[[nodiscard]] std::vector<std::string> keptPlaces() const;
	/// Tells the values that hold what was typed in a secret field, or may.
	/// @return The test, for as long as this lives and the document stays.
	[[nodiscard]] std::function<bool(const json& value)> secretTest() const;
	/// The person typed in a secret field.
	/// @param record The field's.
	/// @param text All it holds now.
	/// @param place Where in the state it was written, "" for nowhere.
	void typedSecret(const Record& record, const json& text, std::string_view place);

	/* Going on */

	/// Puts the focus, an unbound field's text and the scroll positions where they were elsewhere, once what the state
	/// changed shows. What isn't here is skipped, and so is a text the field wouldn't take, or one for a secret field.
	/// @param focus As focus() gives it, from the other end: anything.
	/// @param scrolls As scrolls() gives them, from the other end: anything.
	/// @param device Whether a device sent them, so that the text is marked as its words (DeviceMarks).
	void goOn(json focus, json scrolls, bool device);

	/* Parts */

	/// The id of the panel at an address.
	/// @param spec The part, untrusted.
	/// @return It; std::nullopt when the screen has none now.
	[[nodiscard]] std::optional<std::string> idOf(const PortalSpec& spec) const;

private:
	/// What the document says of its secret fields.
	struct Secrets {
		std::vector<std::string> places;          ///< Those they are bound to.
		std::set<std::string, std::less<>> names; ///< The last names of those that can't be told ahead.
	};
	/// Reads the document for secret fields.
	/// @return What it says.
	[[nodiscard]] Secrets written() const;
	/// secretTest(), of one value.
	/// @param value The value.
	/// @param names Secrets::names.
	/// @return It.
	[[nodiscard]] bool holds(const json& value, const std::set<std::string, std::less<>>& names) const;
	/// Whether a part is on screen for the person to type in: a field beside a part shown alone isn't.
	/// @param panel The part.
	/// @return Whether it is.
	[[nodiscard]] bool isInSight(const Panel& panel) const;
	/// Focuses a field, and gives it its text and caret.
	/// @param focus See goOn().
	/// @param device See goOn().
	void focusOn(const json& focus, bool device);
	/// Gives a field that isn't bound a text.
	/// @param panel The field.
	/// @param record Its record.
	/// @param text The text.
	/// @param device See goOn().
	void give(Panel& panel, Record& record, const std::string& text, bool device);
	/// Scrolls a panel.
	/// @param scroll One of goOn()'s.
	void scrollTo(const json& scroll) const;

	ViewEngine& engine_;                             ///< The runtime.
	std::set<std::string, std::less<>> secret_;      ///< Places secret fields wrote.
	std::map<std::string, std::size_t> secretTexts_; ///< The hash of what each secret field last held, by its path.
	bool all_ = false; ///< More was typed in secret fields than is remembered: every value may hold some.
};

} // namespace affresco::format
