/// @file
/// Each of the server's resources, against the product it is here (Builder.hpp, RFC 0009 section 12.1).

#include "Builder.hpp"

#include "Database.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace affresco::infrastructure {

namespace {

/// The promises a product may be unable to keep; what else a resource asks for (`:maxMb`) the engine holds itself.
constexpr std::array<std::string_view, 4> promises = {"orderBy", "dedupe", "delay", "keep"};

/// A promise in words. @param promise It. @param asked What the server says of it. @return "keep each table's in
/// order".
std::string inWords(std::string_view promise, const json& asked) {
	const std::string said = asked.is_string() ? asked.get<std::string>() : asked.dump();
	if(promise == "orderBy") return "each " + said + "'s messages come in order (:orderBy " + said + ")";
	if(promise == "dedupe") return "a repeat is dropped (:dedupe " + said + ")";
	if(promise == "delay") return "a message can be held back (:delay " + said + ")";
	return "what was sent is kept for a listener that starts again (:keep " + said + ")";
}

} // namespace

void Builder::checkResources() {
	for(const server::Definition* asked : program_.all("defresource"))
		if(!out_.resource(asked->name))
			find(*top_, "it leaves out " + asked->name + ", a " + asked->options.value("is", "resource") +
			                " the server uses: " + asked->about);
	for(const Resource& resource : out_.resources_) {
		const Written* at = written("defresource", resource.name);
		if(!at) continue; // the telemetry nobody said
		collect([&] { checkResource(*at, resource); }, at);
	}
}

void Builder::checkResource(const Written& written, const Resource& resource) {
	if(resource.kind.empty()) return find(written, "the server uses no resource called " + resource.name, false);
	const Product* product = productFor(resource.product, adapter_);
	if(!product)
		return find(written, "there is no product called " + resource.product +
		                         (adapter_ ? "" : ", without a :provider that has it"));
	if(!std::ranges::contains(product->kinds, std::string_view(resource.kind)))
		return find(written, resource.name + " is a " + resource.kind + " to the server, and " +
		                         std::string(product->sentence) + " can't be one");
	checkOptions(written, *product, resource.is);
	checkPromises(written, resource, *product);
	const bool measured = resource.kind == "telemetry";
	if(!measured && (written.options.contains("sample") || written.options.contains("keep")))
		find(written, ":sample and :keep are telemetry's");
	if(resource.sample > 1) find(written, ":sample is a share of the traces, from 0 to 1");
}

void Builder::checkOptions(const Written& written, const Product& product, const json& is) {
	for(const auto& [key, value] : is.items()) {
		if(key == "type" || key == "value") continue;
		if(!std::ranges::contains(product.keys, std::string_view(key)))
			find(written, "\"" + std::string(product.word) + "\" has no key :" + key);
	}
	const bool says = is.contains("value");
	if(says && product.takes == Product::Takes::Nothing)
		find(written, "\"" + std::string(product.word) + "\" takes no value of its own");
	if(!says && product.takes == Product::Takes::Text)
		find(written,
		     "\"" + std::string(product.word) + "\" needs its path: (" + std::string(product.word) + " \"...\")");
	if(says && !is["value"].is_string()) find(written, "\"" + std::string(product.word) + "\" takes a text");
	checkProductName(written, is);
	if(const std::string_view why = product.word == "postgres" ? wrongDatabase(is) : ""; !why.empty())
		find(written, std::string(why));
	if(std::ranges::contains(product.keys, std::string_view("in"))) checkPlace(written, product, is);
}

void Builder::checkPlace(const Written& written, const Product& product, const json& is) {
	const std::string in = is.value("in", "");
	const Resource* store = out_.resource(in);
	if(in.empty()) find(written, "it needs :in, the store it is part of: (" + std::string(product.word) + " :in main)");
	else if(!store || store->kind != "store") find(written, ":in " + in + ": there is no store called " + in);
}

void Builder::checkProductName(const Written& written, const json& is) {
	const auto said = is.find("product");
	if(said == is.end()) return;
	const std::string word = is["type"];
	const std::string name = said->is_string() ? said->get<std::string>() : said->dump();
	if(!adapter_) return find(written, ":product " + name + " is a provider's, and there is no :provider");
	const std::span<const std::string_view> known = adapter_->named(word);
	if(std::ranges::contains(known, std::string_view(name))) return;
	std::string all;
	for(const std::string_view one : known) all += (all.empty() ? "" : " or ") + std::string(one);
	find(written, std::string(adapter_->name()) + " has no \"" + word + "\" called " + name +
	                  (all.empty() ? "" : ": it is " + all));
}

void Builder::checkPromises(const Written& written, const Resource& resource, const Product& product) {
	for(const std::string_view promise : promises) {
		const auto asked = resource.asks.find(std::string(promise));
		if(asked == resource.asks.end() || !product.broken) continue;
		if(const std::string_view why = product.broken(promise, resource.is); !why.empty())
			find(written, "the server asks of " + resource.name + " that " + inWords(promise, *asked) + ", and it " +
			                  std::string(why));
	}
}

} // namespace affresco::infrastructure
