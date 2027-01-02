#pragma once

/// @file
/// The products a resource can be, what each promises, and the adapters that know a provider's. A product is named by
/// the protocol it is reached by (`postgres`, `s3`), and `:product` says whose it is.

#include <affresco/core/Json.hpp>
#include <affresco/server/Program.hpp>

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace affresco::infrastructure {

/// Something a resource can be.
struct Product {
	/// Whether it takes a value right after its word: `(folder "photos")`.
	enum class Takes : std::uint8_t {
		Nothing, ///< It takes none.
		Maybe,   ///< It may.
		Text     ///< It must.
	};
	std::string_view word;                   ///< How it is written: `sqlite`.
	std::string_view sentence;               ///< What it is, for a person: "a SQLite file".
	std::span<const std::string_view> kinds; ///< The kinds of resource it can be.
	std::span<const std::string_view> keys;  ///< The options it takes.
	Takes takes = Takes::Nothing;            ///< See Takes.
	bool builtIn = false;                    ///< Whether this build of the engine can run on it.
	/// Why it can't keep a promise as it is set, in words that follow "it", or "" if it can.
	/// Given the promise (`orderBy`) and the product's options.
	std::string_view (*broken)(std::string_view promise, const json& is) = nullptr;
};

class Infrastructure;

/// Something a provider's own tool makes: a queue, a role, a container.
struct Thing {
	std::string address;            ///< How the tool names it: `aws_sqs_queue.tickets`.
	std::string from;               ///< The part of the document it is there for: `/resources/tickets`.
	json body = json::object();     ///< Its arguments, as the tool reads them.
	std::vector<std::string> fixed; ///< The arguments that can't change without making it anew.
	bool keepsRecords = false;      ///< Whether taking it away would lose what people wrote.
};

/// What knows a provider: its products by name, and the files its own tools apply.
class Adapter {
public:
	Adapter() = default;
	virtual ~Adapter() = default;
	Adapter(const Adapter&) = delete;
	Adapter& operator=(const Adapter&) = delete;
	Adapter(Adapter&&) = delete;
	Adapter& operator=(Adapter&&) = delete;

	/// How `:provider` names it. @return It.
	[[nodiscard]] virtual std::string_view name() const noexcept = 0;
	/// The products only it has. @return Them.
	[[nodiscard]] virtual std::span<const Product> products() const noexcept = 0;
	/// Its names for a product reached by a protocol, or for a runtime, a store of secrets, a balancer.
	/// @param word The product's word: `postgres`, `containers`, `store`, `http`. @return Them.
	[[nodiscard]] virtual std::span<const std::string_view> named(std::string_view word) const noexcept = 0;
	/// Whether a text names one of its regions, as far as its form says. @param region The text. @return Whether.
	[[nodiscard]] virtual bool isRegion(std::string_view region) const = 0;
	/// What its tool would make of an infrastructure. @param infrastructure It. @param program Its server.
	/// @return The things, in the order written; the same for the same two.
	[[nodiscard]] virtual std::vector<Thing> things(const Infrastructure& infrastructure,
	                                                const server::Program& program) const = 0;
	/// The files its tool applies. No key of the provider's and no secret's value is in them.
	/// @param infrastructure The infrastructure. @param program Its server.
	/// @param aside The addresses of things that keep records and are there no more: left alone, not destroyed.
	/// @return Their texts, by name.
	[[nodiscard]] virtual std::map<std::string, std::string> files(const Infrastructure& infrastructure,
	                                                               const server::Program& program,
	                                                               const std::vector<std::string>& aside) const = 0;
	/// How a person applies them, a line each. @return The lines.
	[[nodiscard]] virtual std::string_view applying() const noexcept = 0;
};

/// The adapter for a provider. @param provider Its name. @return It, or nullptr.
[[nodiscard]] const Adapter* adapterFor(std::string_view provider) noexcept;
/// What writes an infrastructure's files: its provider's adapter, or containers for one with no provider that
/// containers can hold. @param infrastructure The infrastructure. @return It, or nullptr: nothing is made for it.
[[nodiscard]] const Adapter* writerFor(const Infrastructure& infrastructure);
/// The adapters there are, for an error. @return Their names, joined by commas.
[[nodiscard]] std::string adaptersThere();

/// A product. @param word How it is written. @param adapter The provider's adapter, or nullptr. @return It, or nullptr.
[[nodiscard]] const Product* productFor(std::string_view word, const Adapter* adapter) noexcept;
/// The products this build of the engine can run on, for an error. @param kind A kind of resource: `store`.
/// @return Their words, joined by commas.
[[nodiscard]] std::string builtInFor(std::string_view kind);

} // namespace affresco::infrastructure
