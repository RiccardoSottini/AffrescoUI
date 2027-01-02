#pragma once

/// @file
/// A server watched: what its runtime says of a call (Observer) as the traces, measurements and log lines of
/// affresco::telemetry (RFC 0009 section 14). Nothing in a program asks for it.

#include <affresco/server/Environment.hpp>
#include <affresco/server/Program.hpp>
#include <affresco/telemetry/Telemetry.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace affresco::server {

/// A program's names as telemetry wants them. @param program The program.
/// @return Them: its commit is `-` for a program with none.
[[nodiscard]] telemetry::ProgramNames telemetryNames(const Program& program);
/// A program's names, for telemetry: its definitions with their sentences, its roles and its private fields.
/// @param program The program. @return They.
/// @throws DocumentError If a name isn't one telemetry takes.
[[nodiscard]] std::shared_ptr<const telemetry::Vocabulary> vocabularyOf(const Program& program);

/// Watches the calls of one server, on the thread that calls it.
class Watched final : public Observer {
public:
	/// Watches nothing until serve(). @param telemetry Where everything goes; outlives this.
	explicit Watched(telemetry::Telemetry& telemetry);
	~Watched() override;
	Watched(const Watched&) = delete;
	Watched& operator=(const Watched&) = delete;
	Watched(Watched&&) = delete;
	Watched& operator=(Watched&&) = delete;

	/// Says which program is served from now on. Between two calls. @param program It.
	void serve(const Program& program);
	/// Says which program is served, counted with those of another server of the same program: what does its work on
	/// another thread. Between two calls. @param program It. @param served What the other's served() is.
	void serve(const Program& program, std::shared_ptr<telemetry::Program> served);
	/// The program as telemetry serves it. @return It.
	[[nodiscard]] const std::shared_ptr<telemetry::Program>& served() const noexcept { return served_; }
	/// Has something told when messages were left: what wakes the workers. @param queued It.
	void whenQueued(std::function<void()> queued) { whenQueued_.push_back(std::move(queued)); }

	std::string began(const Span& span) override;
	void ended(const Span& span) override;
	void noted(const std::string& what, const std::string& outcome, const json& numbers) override;
	void watching(const std::string& name, std::size_t count) override;
	void logged(const std::string& level, const std::string& message, const json& fields,
	            const std::string& trace) override;
	void queued() override;

private:
	struct Open; ///< What has begun and hasn't ended (Watched.cpp).

	/// A definition by what the runtime calls it. @param what `rule ownTable`. @param kind Gets the kind of span.
	/// @return It, or none.
	telemetry::Definition find(const std::string& what, telemetry::Kind& kind) const;

	telemetry::Telemetry& telemetry_;                         ///< See the constructor.
	std::shared_ptr<const telemetry::Vocabulary> vocabulary_; ///< The names of the program served.
	std::shared_ptr<telemetry::Program> served_;              ///< See served().
	bool own_ = false;                                        ///< Whether it was served here, and is retired here.
	std::unique_ptr<telemetry::Call> call_;                   ///< The call that runs, or null between two.
	std::vector<Open> open_;                                  ///< The call, and the spans inside it.
	std::vector<std::function<void()>> whenQueued_;           ///< See whenQueued().
};

} // namespace affresco::server
