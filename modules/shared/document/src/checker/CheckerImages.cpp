/// @file
/// The checker's look at the images a screen edits: the state paths the "images" section publishes to, and the
/// "image" step's operation, its arguments and the image it names.

#include "CheckerImpl.hpp"
#include "InterfaceParts.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

namespace affresco::format::checker {

namespace {

/// The names of the image operations.
/// @param operations They.
/// @return Them, in the reference's order.
[[nodiscard]] std::vector<std::string> operationNames(const std::vector<ImageOperationWords>& operations) {
	std::vector<std::string> names;
	names.reserve(operations.size());
	for(const ImageOperationWords& operation : operations) names.emplace_back(operation.name);
	return names;
}

/// A value written as it is, not computed.
/// @param value The value.
/// @return Whether it is text without "{{".
[[nodiscard]] bool literalText(const json& value) { return value.is_string() && !isDynamic(value); }

} // namespace

// Each image's snapshot is published to its "into" path: the screen reads it there
void Checker::walkImages() {
	const json* images = section("images");
	if(images == nullptr) return;
	for(const auto& [name, image] : images->items())
		if(image.is_object() && image.contains("into") && literalText(image["into"]))
			write(image["into"], anything, Change::set, Scope(), std::format("images.{}.into", name));
}

void Checker::walkImageStep(const json& step, const std::string& place) {
	const json* images = section("images");
	if(images == nullptr || !images->is_object() || images->empty()) {
		report(place, "an \"image\" step needs an \"images\" section");
		return;
	}
	if(!step.contains("of") && images->size() != 1)
		report(place, "\"of\" names the image when a screen declares more than one");
	if(step.contains("of") && literalText(step["of"]))
		refer("image", "images", step["of"].get<std::string>(), "", place + ".of");
	const json& name = step["image"];
	// Computed: not known before it runs. No operations: no program without the interface runs one
	const bool known = literalText(name) && interfaceParts().imageOperations != nullptr;
	if(!known) return;
	static const std::vector<ImageOperationWords> operations = interfaceParts().imageOperations();
	const auto operation =
	    std::ranges::find(operations, name.get_ref<const std::string&>(), &ImageOperationWords::name);
	if(operation == operations.end()) {
		report(place + ".image", std::format("unknown image operation '{}'", name.get<std::string>()),
		       hint([&] { return hintFor(name.get<std::string>(), operationNames(operations), "", "expected:"); }));
		return;
	}
	const auto with = step.find("with");
	if(with == step.end() || !with->is_object()) return; // computed whole: its keys aren't known
	checkImageArguments(*with, *operation, place);
}

void Checker::checkImageArguments(const json& with, const ImageOperationWords& operation, const std::string& place) {
	if(const auto asset = with.find("asset"); asset != with.end() && literalText(*asset))
		refer("asset", "assets", asset->get<std::string>(), "", place + ".with.asset");
	for(const auto& [key, value] : with.items())
		if(std::ranges::find(operation.with, key) == operation.with.end())
			report(std::format("{}.with.{}", place, key), std::format("'{}' doesn't read '{}'", operation.name, key),
			       hint([&] {
				       const std::vector<std::string> keys(operation.with.begin(), operation.with.end());
				       return hintFor(key, keys, "", "it reads:");
			       }));
}

} // namespace affresco::format::checker
