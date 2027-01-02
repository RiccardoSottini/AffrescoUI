#pragma once

/// @file
/// Sender: what an event or an action comes from, whatever shows it.

#include <string>

namespace affresco {

/// What an event or an action comes from: a panel of the interface, or, where nothing is drawn, whoever started it.
/// The code that runs a document's steps carries it along and names it; only the interface asks it for more.
///
/// Compared by address. Main thread only.
class Sender {
public:
	Sender() = default;
	virtual ~Sender() = default;

	Sender(const Sender&) = delete;
	Sender& operator=(const Sender&) = delete;
	Sender(Sender&&) = delete;
	Sender& operator=(Sender&&) = delete;

	/// Its id in the document; empty if it has none.
	/// @return The id.
	[[nodiscard]] virtual std::string senderId() const { return {}; }
};

} // namespace affresco
