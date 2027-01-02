#pragma once

/// @file
/// format::ViewEngine: a document shown in a window: the engine that runs it (Engine), and what builds and draws it.
///
/// Its subsystems, beside the document's:
/// - Looks: the fonts, the images, the shadows, the pace of a morph;
/// - Builder: a node's children after "use", "repeat", "when", "let", "with", "check" and styles, from the nodes its
///   CompiledCache compiles;
/// - Reconciler: the records of the panels built, keeping them in line with the document; its ChildList builds each
///   panel's children;
/// - UpdateFrame: what every update does around the walk over the panels;
/// - Properties: a node's evaluated values on its panel;
/// - Events: input on the panels and the window, as handlers;
/// - Motion: "every", and colours that move to another;
/// - LensLayer: the collections the person shows through lenses, their own view, never the document's;
/// - FormLayer: the form of the app shown (the "forms" section), chosen in each update, and the switch;
/// - and the catalog (Catalog.hpp), built from the registries.
/// Node types (TypeRegistry) register from their own files, as steps and sections do.

#include "AudioPlayers.hpp"
#include "Builder.hpp"
#include "Engine.hpp"
#include "Events.hpp"
#include "FormLayer.hpp"
#include "Handover.hpp"
#include "LensLayer.hpp"
#include "Listening.hpp"
#include "Looks.hpp"
#include "Motion.hpp"
#include "Picks.hpp"
#include "PortalRoots.hpp"
#include "Properties.hpp"
#include "Reconciler.hpp"
#include "SecondWindows.hpp"
#include "TerminalSessions.hpp"
#include "TypeRegistry.hpp"
#include "UpdateFrame.hpp"
#include "Verify.hpp"

#include "affresco/format/Runtime.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace affresco::format {

/// The state of a runtime with an interface. Its subsystems are built after the document's and go before them. Main
/// thread only.
struct ViewEngine final : Engine {
	/// Sets the runtime up: registers the built-in types.
	/// @param shown The public object, for its signals.
	/// @param vcs The document and state; outlive the engine.
	/// @param baseDirectory Where font paths are resolved from.
	ViewEngine(Runtime& shown, VersionControl& vcs, std::filesystem::path baseDirectory);

	ViewEngine(const ViewEngine&) = delete;
	ViewEngine& operator=(const ViewEngine&) = delete;
	ViewEngine(ViewEngine&&) = delete;
	ViewEngine& operator=(ViewEngine&&) = delete;
	/// Detaches its image documents and ends its terminals' programs.
	~ViewEngine() override;

	Runtime& runtime;         ///< For the signals only an interface fires.
	Window* window = nullptr; ///< Set by Runtime::build(); the loop, too.

	TypeRegistry types;              ///< Node types: built in, then the application's.
	bool placeholderTypes = false;   ///< Unknown types become plain panels.
	bool fileDialogsAllowed = true;  ///< See Runtime::allowFileDialogs().
	bool otherWindowsAllowed = true; ///< See Runtime::allowOtherWindows().
	/// The windows the app's portals are in (Runtime::openPortal()): besides the main window, the only ones whose
	/// presses count as the person's for this app's handlers (personPressing()). Empty while no portal is open. The
	/// windows belong to the host, which takes each one out before it goes.
	std::vector<Window*> portalWindows;
	std::string portalError;      ///< Why the latest Runtime::openPortal() opened nothing (Runtime::portalError()).
	json menuBar = json::array(); ///< The native menu bar last shown (showMenuBar()).
	json icon;                    ///< The "window.icon" last shown (showIcon() in UpdateFrame.cpp), or null.
	ImageCache::Request iconFile; ///< Its file, while it is decoded.
	Panel unattached;             ///< The panel of steps run without a window (Runtime::runOnce()).
	/// The files the OS last dropped on the window: what an "attach" step's "from" may name (AttachSteps.cpp).
	std::vector<std::string> droppedFiles;

	Looks looks{*this};         ///< Fonts, images, shadows.
	Handover handover{*this};   ///< What the person is at, for another device of theirs to go on with.
	LensLayer lenses{*this};    ///< The collections the person shows through lenses.
	FormLayer forms{*this};     ///< The form shown in place of the root.
	Builder builder;            ///< Expands children.
	Motion motion{*this};       ///< "every", and colours that move.
	Properties properties;      ///< Values on panels.
	Reconciler reconciler;      ///< Records; updates.
	UpdateFrame frame{*this};   ///< What every update does around the walk over the panels.
	Verify verify{*this};       ///< Verify mode: each partial update checked against a full pass.
	Events events;              ///< Input.
	PortalRoots portals{*this}; ///< The portals open (Runtime::openPortal()).
	/// The terminals `terminal` nodes show and the terminal steps run lines in; shared with the views, which may
	/// outlive the engine (its destructor stops their programs and their calls).
	std::shared_ptr<TerminalSessions> terminals = std::make_shared<TerminalSessions>(serviceCalls);
	Listening listening{*this}; ///< The microphone, for "listen" steps, and the `listening` variable.
	Picks picks;                ///< What the person pointed at ("pick") and has neither removed nor sent.
	/// Which file holds an entry of a JSON document (Runtime::setFileOf()); empty: the files aren't known.
	std::function<FileOf(std::string_view pointer)> fileOf;
	/// Opens a web address the person said yes to (Runtime::setWebOpener()); empty: this host opens none.
	std::function<bool(const std::string& url)> openWebAddress;
	std::uint64_t webQuestion = 0;     ///< The openUrl question shown (Window::confirm()'s id), or 0.
	AudioPlayers audio{*this};         ///< The declared sounds, played by "audio" steps.
	SecondWindows otherWindows{*this}; ///< The "windows" section's windows, and the `windows` variable.

	/// The window the person's own press is being delivered in (personPressing()): what a press starts there, such as
	/// the microphone's mark, shows there.
	/// @return The main window or a portal's, or nullptr if there is no such press.
	[[nodiscard]] Window* pressedWindow() const;
	/// Whether a query answers true for the main window or one of the portal windows.
	/// @param query What to ask each window, such as &Window::routingOwnPress.
	/// @return Whether one of them answers true.
	[[nodiscard]] bool anyInputWindow(bool (Window::*query)() const noexcept) const;
	/// The panel a sender is.
	/// @param sender The sender.
	/// @return It, or unattached for one that is no panel.
	[[nodiscard]] Panel& panelOf(Sender& sender) noexcept;

	/* What Engine asks of an interface (see there) */

	void requestStateUpdate() override { reconciler.requestStateUpdate(); }
	void requestReconcile(std::string_view reason = "requested") override { reconciler.requestReconcile(reason); }
	void updateNow() override { reconciler.updateNow(); }
	void showAll(std::string_view reason) override { reconciler.reconcile(reason); }
	[[nodiscard]] UpdateCounters& counters() noexcept override { return reconciler.counters(); }
	[[nodiscard]] bool verifying() const noexcept override { return verify.on(); }
	[[nodiscard]] Sender& rootSender() noexcept override;
	[[nodiscard]] bool standing(const Sender* sender) const noexcept override;
	[[nodiscard]] SharedScope localsOf(const Sender& sender) const override;
	[[nodiscard]] bool personPressing() const override { return anyInputWindow(&Window::routingOwnPress); }
	[[nodiscard]] bool personRouting() const override { return anyInputWindow(&Window::routingInput); }
	[[nodiscard]] bool personStarted() const override;
	std::uint64_t confirm(const Question& question, std::function<void(bool yes)> answered) override;
	void dismissQuestion(std::uint64_t id) override;
	[[nodiscard]] json nodeGeometry(std::string_view id) const override;
	[[nodiscard]] json windowValue() const override;
	[[nodiscard]] json formShown() const override { return forms.shown(); }
	[[nodiscard]] json contextValue() override;
	[[nodiscard]] std::vector<std::pair<std::string, const json*>> nodeKeys() override;
	[[nodiscard]] bool lensesActive() const noexcept override { return lenses.active(); }
	[[nodiscard]] json lensItems(std::string_view address, std::string_view part, const Scope& locals,
	                             const std::string& where) override {
		return lenses.items(address, part, locals, where);
	}
	void writeLens(Sender& sender, const Scope& locals, const std::string& where) override {
		lenses.write(panelOf(sender), locals, where);
	}
	[[nodiscard]] bool reducedMotion() const override { return !window || window->reducedMotion(); }
	void writtenRightToLeft(bool rightToLeft) override;
	[[nodiscard]] std::function<void()> readLooks(const json& read, const NumberTable& numbers) override {
		return looks.read(read, numbers);
	}
	[[nodiscard]] bool fileAllowed(const std::filesystem::path& file) const override;
	[[nodiscard]] const json* pickRecord(std::string_view id) const override { return picks.find(id); }
	[[nodiscard]] json pickRecords(std::span<const std::string> ids) const override { return picks.records(ids); }
	void forgetPicks(std::span<const std::string> ids) override;
	[[nodiscard]] json landedOn(const json& sketch, std::span<const std::string> touches) override;

protected:
	void versionBegins() override { frame.requestMorph(MorphCause::Revision); }
	void versionRead(const DocumentChange* change) override;
	void sectionsRead(bool sounds, bool windows) override;
	[[nodiscard]] std::string_view beyondLists() const override;
	void markLists() override;
};

/// The engine of a step only an interface runs.
/// @param s The step.
/// @return It.
/// @throws DocumentError Naming the step, if nothing shows the document.
[[nodiscard]] ViewEngine& viewOf(const Running& s);

} // namespace affresco::format
