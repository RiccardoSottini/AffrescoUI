#pragma once

/// @file
/// @brief The scopes a running program keeps while it runs (Programs::Seeing, Reading, Linked, Entered): each sets
/// something as long as it lives and puts it back whatever ends it. Only the programs' own sources include it.

#include "Programs.hpp"

#include <cstddef>
#include <memory>
#include <unordered_map>
#include <utility>

namespace affresco::format {

/// @brief Sets what running code sees of where it is called from, as long as it lives. A hook or advice by a stranger
/// sees nothing of it: the variables and the event around it are what it wasn't given.
class Programs::Seeing {
public:
	/// @brief Sets it.
	/// @param programs The programs.
	/// @param frame What it sees.
	Seeing(Programs& programs, Frame* frame) noexcept
	    : programs_(programs), outer_(std::exchange(programs.frame_, frame)) {}
	/// @brief Puts back what it was.
	~Seeing() { programs_.frame_ = outer_; }
	Seeing(const Seeing&) = delete;
	Seeing& operator=(const Seeing&) = delete;
	Seeing(Seeing&&) = delete;
	Seeing& operator=(Seeing&&) = delete;

private:
	Programs& programs_; ///< The programs.
	Frame* outer_;       ///< What it was.
};

/// @brief A value read for the screen, as long as it lasts (Programs::read()): only what reads runs, and the state
/// stays as it is, so what it reads is viewed where it lies.
class Programs::Reading {
public:
	/// @brief Starts it.
	/// @param programs The programs.
	explicit Reading(Programs& programs) noexcept;
	/// @brief Ends it.
	~Reading();
	Reading(const Reading&) = delete;
	Reading& operator=(const Reading&) = delete;
	Reading(Reading&&) = delete;
	Reading& operator=(Reading&&) = delete;

private:
	Programs& programs_;                                 ///< The programs.
	std::unordered_map<const json*, std::size_t> outer_; ///< What the read around it charged, if any.
};

/// @brief Links a running interpreter's budget to the event's while it lives: the event's going in, and back when it
/// ends, whatever ends it.
class Programs::Linked {
public:
	/// @brief Gives the interpreter what the event may still do.
	/// @param programs The programs.
	/// @param interpreter The interpreter.
	Linked(const Programs& programs, lisp::Interpreter& interpreter)
	    : work_(programs.work()), interpreter_(interpreter) {
		interpreter_.setBudget({work_.operations, work_.bytes});
	}
	/// @brief Gives the event what is left.
	~Linked() {
		const lisp::Budget left = interpreter_.budget();
		work_.operations = left.operations;
		work_.bytes = left.bytes;
	}
	Linked(const Linked&) = delete;
	Linked& operator=(const Linked&) = delete;
	Linked(Linked&&) = delete;
	Linked& operator=(Linked&&) = delete;

private:
	WorkBudget& work_;               ///< The event's.
	lisp::Interpreter& interpreter_; ///< The interpreter's.
};

/// @brief A call of a function, as long as it lasts: it holds its interpreter, whatever happens to the program
/// meanwhile, what it allocates goes when it ends, and what it spends is the event's.
class Programs::Entered {
public:
	/// @brief Enters.
	/// @param programs The programs.
	/// @param frame What it is called from.
	explicit Entered(Programs& programs, Frame frame)
	    : programs_(programs), interpreter_(programs.live_), frame_(frame), outer_(programs.enter(&frame_)),
	      transient_(*interpreter_), linked_(programs, *interpreter_) {}
	/// @brief Leaves.
	~Entered() { programs_.frame_ = outer_; }
	Entered(const Entered&) = delete;
	Entered& operator=(const Entered&) = delete;
	Entered(Entered&&) = delete;
	Entered& operator=(Entered&&) = delete;

	/// @brief The interpreter. @return It.
	[[nodiscard]] lisp::Interpreter& interpreter() const noexcept { return *interpreter_; }

private:
	Programs& programs_;                             ///< The programs.
	std::shared_ptr<lisp::Interpreter> interpreter_; ///< Running code keeps its version.
	Frame frame_;                                    ///< What it is called from.
	Frame* outer_;                                   ///< The call around it.
	lisp::Interpreter::Transient transient_;         ///< What it allocates.
	Linked linked_;                                  ///< What it spends.
};

} // namespace affresco::format
