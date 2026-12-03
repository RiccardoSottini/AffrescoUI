/// @file
/// @brief The files a model's revision brings (Assets.hpp).

#include "Assets.hpp"

#include "Answers.hpp"
#include "affresco/intelligence/Agent.hpp"
#include "affresco/intelligence/ScreenQueries.hpp"

#include <algorithm>
#include <format>

namespace affresco::intelligence {

using affresco::json;

namespace {

/// @brief Why a revision's list of assets or of run steps can't be sent, if it can't: a list of objects, at most
/// maxAssets.
/// @param input The model's revision.
/// @param key "assets" or "run".
/// @return The reason, or nullopt (also when it has no such list).
std::optional<std::string> listProblem(const json& input, const char* key) {
	if(!input.contains(key)) return std::nullopt;
	const json& list = input[key];
	if(!list.is_array()) return std::format("{} is a list", key);
	if(list.size() > maxAssets) return std::format("at most {} {} in one revision", maxAssets, key);
	for(const json& item : list)
		if(!item.is_object()) return std::format("each of {} is an object", key);
	return std::nullopt;
}

/// @brief Why one asset of a revision can't be sent, if it can't: named, written as text (at most maxTextAsset
/// bytes) or linking a file the person attached, never bytes of its own.
/// @param asset The asset, an object (listProblem()).
/// @param attached The attachments the person gave.
/// @return The reason, or nullopt.
std::optional<std::string> oneAssetProblem(const json& asset, const json& attached) {
	if(!asset.contains("name") || !asset["name"].is_string()) return "an asset needs a name";
	const std::string name = asset["name"].get<std::string>();
	if(asset.contains("data")) return "asset " + name + ": write a text asset or link an attachment, not bytes";
	const bool text = asset.contains("text");
	const bool linked = asset.contains("attachment");
	if(text == linked) return "asset " + name + ": give it either text or an attachment";
	if(text && (!asset["text"].is_string() || asset["text"].get_ref<const std::string&>().size() > maxTextAsset))
		return std::format("asset {}: its text is a string of at most {} KiB", name, maxTextAsset / 1024);
	if(linked && (!asset["attachment"].is_string() || !attachedHas(attached, asset["attachment"].get<std::string>())))
		return "asset " + name + ": the attachment isn't one the person attached";
	return std::nullopt;
}

/// @brief What is kept of one attachment: its texts (id, name, type), cut to 200 bytes, and its numbers (size,
/// duration, width, height).
/// @param item The attachment, an object.
/// @return It.
json keptOf(const json& item) {
	json kept = json::object();
	for(const char* key : {"id", "name", "type"})
		if(item.contains(key) && item[key].is_string()) kept[key] = cut(item[key].get<std::string>(), 200);
	for(const char* key : {"size", "duration", "width", "height"})
		if(item.contains(key) && item[key].is_number()) kept[key] = item[key];
	return kept;
}

} // namespace

bool attachedHas(const json& list, const std::string& id) {
	return list.is_array() && std::ranges::any_of(list, [&id](const json& attachment) {
		       return attachment.is_object() && attachment.value("id", "") == id;
	       });
}

std::optional<std::string> assetProblem(const json& input, const json& attached) {
	for(const char* key : {"assets", "run"})
		if(std::optional<std::string> problem = listProblem(input, key)) return problem;
	if(!input.contains("assets")) return std::nullopt;
	for(const json& asset : input["assets"])
		if(std::optional<std::string> problem = oneAssetProblem(asset, attached)) return problem;
	return std::nullopt;
}

json attachmentsOf(const json& in) {
	json out = json::array();
	if(!in.is_array()) return out;
	for(const json& item : in) {
		if(out.size() >= ProviderAgent::maxAttachments) break;
		if(!item.is_object() || !item.contains("id") || !item["id"].is_string()) continue;
		out.push_back(keptOf(item));
	}
	return out;
}

std::string attachmentLines(const json& list) {
	std::string out;
	for(const json& item : list) out += "- " + compact(item) + "\n";
	return out;
}

} // namespace affresco::intelligence
