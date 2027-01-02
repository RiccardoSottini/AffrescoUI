#pragma once

/// @file
/// format::Motion: what moves by itself on a screen: "every" timers and colour transitions.

#include "Record.hpp"

#include "affresco/render/Color.hpp"
#include "affresco/render/Panel.hpp"

namespace affresco::format {

struct ViewEngine;

/// The timers a panel's record keeps, set on the window: its "every", and its colours on their way to another.
///
/// Invariant: a timer is known to its panel's record until it runs or is cancelled, so cancel() leaves nothing that
/// points at the panel. Callers: the properties subsystem, and the reconciler as a panel goes. Main thread only.
class Motion {
public:
	/// The motion of an engine's panels.
	/// @param engine The runtime; outlives this object.
	explicit Motion(ViewEngine& engine) : engine_(engine) {}

	/// Starts, restarts or stops a panel's "every" timer, when its period changed.
	/// @param panel The panel.
	/// @param record Its record.
	/// @param everyMs The period now, or 0 for none.
	void every(Panel& panel, Record& record, double everyMs);
	/// Sets a colour, animating it if the record has a transition for it.
	/// @param panel The panel.
	/// @param record Its record.
	/// @param property "color", "textColor" or "borderColor": a string literal, since running transitions keep it.
	/// @param shown The colour shown before this update.
	/// @param target The new colour.
	void transitionColor(Panel& panel, Record& record, const char* property, Color shown, Color target);
	/// Cancels a record's timers: its "every" and its transitions (its panel is going away).
	/// @param record The record.
	void cancel(Record& record) const;
	/// Cancels the timers of every record (~Runtime).
	void cancelAll();

private:
	ViewEngine& engine_; ///< The runtime.
};

} // namespace affresco::format
