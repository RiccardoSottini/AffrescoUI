#pragma once

/// @file
/// format::Listening: the "listen" step's work: what the person says becomes text in the state, at the caret of the
/// field bound to it, through the recogniser the host gives (Runtime::setSpeech()).

#include "affresco/core/Json.hpp"
#include "affresco/core/Speech.hpp"
#include "affresco/render/Window.hpp"

#include "Expression.hpp"
#include "HeldPlace.hpp"
#include "MarkedParts.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace affresco {
class TextEditor;
} // namespace affresco

namespace affresco::format {

struct ViewEngine;

/// What a "listen" step asks for.
struct ListenRequest {
	json::json_pointer into = json::json_pointer(""); ///< Where the words go in the state.
	std::string path;     ///< The same as the document writes it ("state.draft"), for the `listening` variable.
	std::string language; ///< The language spoken; empty for the screen's locale.
	std::string where;    ///< The step, for errors.
	std::shared_ptr<Scope> outcome;  ///< The variables the handlers see: `result` or `error` is set in it.
	std::function<void()> done;      ///< "onDone".
	std::function<void()> cancelled; ///< "onCancel".
	std::function<void()> failed;    ///< "onError".
};

/// One screen's listening: at most one session at a time, from the person's own press to the last word.
///
/// The words heard so far are written "into" the state as they come, where the caret of the text editor bound to it
/// is (or at the end), and replace each other until the last. It writes nothing else, and never again once the person
/// changed the text: they corrected it or sent it, so the listening ends there. Invariants: the microphone is on only
/// while the window's mark is up (Window::showListening()): the mark goes once the session says that the microphone is
/// off, and a session that doesn't say so in time is destroyed. The words only ever go to the record they were asked
/// for (HeldPlace). A session ends by itself after silence, after maxSeconds, when the field it writes to goes away,
/// and when the window loses the focus, asks a question or closes; nothing is kept of it but the text in the state.
/// Callers: the "listen" step, the `listening` variable and ~Runtime. Main thread only.
class Listening {
public:
	static constexpr double startingSeconds = 60.0;  ///< How long the microphone is waited for: the system may ask.
	static constexpr double maxSeconds = 60.0;       ///< The longest it listens.
	static constexpr double quietSeconds = 3.0;      ///< Silence that ends it, once something was heard.
	static constexpr double nothingSeconds = 8.0;    ///< Silence that ends it when nothing was heard.
	static constexpr double sameWordsSeconds = 6.0;  ///< No new word for this long ends it, however loud the room is.
	static constexpr double noWordsSeconds = 20.0;   ///< Sound without a word for this long ends it: a fan, a street.
	static constexpr double offSeconds = 1.0;        ///< How long the microphone has to go off once it is asked to.
	static constexpr double finishingSeconds = 30.0; ///< How long the last words are waited for.
	static constexpr std::size_t maxWords = 16384;   ///< The most text one listening writes, in bytes.

	/// Makes it, with no recogniser.
	/// @param engine The runtime; outlives this object.
	explicit Listening(ViewEngine& engine) : engine_(engine) {}
	Listening(const Listening&) = delete;
	Listening& operator=(const Listening&) = delete;
	Listening(Listening&&) = delete;
	Listening& operator=(Listening&&) = delete;
	~Listening() = default;

	/// Sets what recognises speech; a listening under way ends without its handlers.
	/// @param recogniser It, or nullptr for none.
	void setRecogniser(std::shared_ptr<speech::Recogniser> recogniser);
	/// Whether a listening is under way: starting, listening or waiting for the last words.
	/// @return true if it is.
	[[nodiscard]] bool active() const noexcept { return phase_ != Phase::Off; }

	/// Starts listening. What prevents it runs "onError" once the event is over.
	/// @param request What it asks for.
	/// @param window The window the person pressed in: it shows the mark.
	void start(ListenRequest request, Window& window);
	/// Turns the microphone off and waits for the last words, which are then written; nothing if it is off. The mark
	/// goes once the microphone is off.
	void stop();
	/// Turns the microphone off, puts the text back as it was before the words (unless the person changed it since),
	/// and runs "onCancel"; nothing if it is off.
	void cancel();
	/// Ends without a word or a handler: the runtime goes away.
	void shutDown() noexcept;

	/// The `listening` variable: `{state, level, into, available, reason, message}`.
	/// @return It.
	[[nodiscard]] json variable() const;

private:
	/// Where a listening is.
	enum class Phase {
		Off,       ///< The microphone is off.
		Starting,  ///< Asked for: the system may be asking the person.
		On,        ///< The microphone is on.
		Finishing, ///< It is off again, the last words not come yet.
	};
	/// The text the words go into, split where they go.
	struct Place {
		std::string before; ///< What comes before the words.
		std::string after;  ///< What comes after them.
		MarkedParts marked; ///< The parts of the text there before that another device wrote (DeviceMarks).
	};

	/// What the session tells.
	/// @return Its handlers.
	[[nodiscard]] speech::Handlers handlers();
	/// The window ended the listening.
	/// @param why Why.
	void windowEnded(ListeningEnd why);
	/// Ends it when it lasted long enough, when nothing is said any more, when the person changed the text, or when
	/// its place or its field went away; else looks again in a moment.
	void tick();
	/// Ends it if its place is gone or the person changed the text: the words are theirs, or nobody's.
	/// @return true if it ended.
	bool endIfTaken();
	/// Ends it for a phase that lasted too long.
	/// @return true if it ended.
	bool endIfLate();
	/// Whether the field it writes to was shown, and isn't any more: seen twice in a row, since a field may be missing
	/// for a moment while its row moves.
	/// @return true if it is gone.
	[[nodiscard]] bool fieldGone();
	/// The language to recognise: the one asked for, or the screen's; one without a region takes the computer's own
	/// ("en" on a computer set to "en-GB"), since engines tell regions apart.
	/// @return Its tag.
	[[nodiscard]] std::string spokenLanguage() const;
	/// Whether it has gone on long enough, by the clock and by what was heard.
	/// @return true if it should stop.
	[[nodiscard]] bool overdue() const;
	/// Writes the words heard so far in place of those before.
	/// @param words The words, as the engine gave them.
	/// @return false if the person changed the text since: nothing was written.
	bool write(const std::string& words);
	/// Where the words go now.
	/// @return It, or nullopt if it is off or the place is gone.
	[[nodiscard]] std::optional<json::json_pointer> target() const;
	/// The text now at the place the words go.
	/// @return It; "" for none, or for what isn't a text.
	[[nodiscard]] std::string current() const;
	/// The parts of that text that another device wrote.
	/// @return They; none of an empty one.
	[[nodiscard]] MarkedParts marked() const;
	/// Puts a text in the state, and asks for an update.
	/// @param text The text.
	/// @param marked Its parts that another device wrote.
	void put(const std::string& text, const MarkedParts& marked);
	/// The text editor bound to the place the words go: the focused one, else the first shown.
	/// @return It, or nullptr.
	[[nodiscard]] TextEditor* editor() const;
	/// Whether the person changed the text since the words were last written. Before the first words they may type; in
	/// a list whose records have no ids, another text is another record's then.
	/// @return true if they did.
	[[nodiscard]] bool changed() const { return (place_ || (held_ && !held_->certain())) && current() != written_; }
	/// Ends the listening: the microphone and the mark go off.
	/// @param handler What runs then, or nullptr for nothing.
	/// @param vars What it sees beside the step's own variables.
	void end(std::function<void()> ListenRequest::* handler, json vars);
	/// Ends it for a problem: "onError", or a report if the step has none.
	/// @param problem The problem.
	void fail(const speech::Problem& problem);
	/// Moves to another phase, and has what reads the variable updated.
	/// @param phase The phase.
	void enter(Phase phase);
	/// Has what reads the `listening` variable updated.
	void variableChanged();
	/// Takes the window's mark away.
	void hideMark() noexcept;

	ViewEngine& engine_;                             ///< The runtime.
	std::shared_ptr<speech::Recogniser> recogniser_; ///< What recognises, or nullptr.
	std::unique_ptr<speech::Session> session_;       ///< The session, while there is one.
	ListenRequest request_;                          ///< What was asked; empty while it is off.
	Phase phase_ = Phase::Off;                       ///< See Phase.
	Window* window_ = nullptr;                       ///< The window with the mark, or nullptr.
	std::uint64_t mark_ = 0;                         ///< The mark's id, or 0.
	std::uint64_t timer_ = 0;                        ///< The next tick(), or 0.
	std::optional<HeldPlace> held_;                  ///< The place in the state; none while it is off.
	std::optional<Place> place_;                     ///< Where the words go in the text, once some were written.
	std::string written_;                            ///< The whole text as last written, or as it was at the start.
	bool fieldSeen_ = false;                         ///< An editor bound to the place was shown.
	int fieldMissed_ = 0;                            ///< How many ticks in a row none was, after that.
	std::string words_;                              ///< The words in it.
	float level_ = 0.0f;                             ///< How loud it is, in steps of a twentieth.
	bool heard_ = false;                             ///< Something was said, or the microphone was loud.
	double since_ = 0.0;                             ///< When the phase began, in the window's seconds.
	double lastLoud_ = 0.0;                          ///< When the microphone was last loud.
	double lastWords_ = 0.0;                         ///< When the words last changed.
};

} // namespace affresco::format
