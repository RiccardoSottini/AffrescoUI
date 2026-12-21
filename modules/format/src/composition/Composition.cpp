/// @file
/// Composition: a document's enabled features merged into the screen the runtime builds, with RFC 0004's
/// checks (requirements, namespaces, conflicts) before each merge.

#include "Composition.hpp"
#include "CompositionValues.hpp"
#include "AdapterMapping.hpp"
#include "FeatureManifest.hpp"
#include "FeaturePrograms.hpp"
#include "NodeKeys.hpp"

#include "affresco/format/NodeIds.hpp"

#include <affresco/lisp/Document.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <set>
#include <utility>

namespace affresco::format {

namespace {

/// The sections a feature's declarations join under `<name>.<key>`.
constexpr auto prefixedSections = std::to_array<std::string_view>({"actions", "components", "styles", "settings"});

using composing::cachedBuild;
using composing::dropPoints;
using composing::idsIn;
using composing::keyStartingWith;
using composing::pointerKey;
using composing::pointsIn;
using composing::replaceExports;
using composing::resolveImports;
using composing::sameValue;
using composing::soleExpression;

/// Merges a document's features into its screen, one at a time, checking each first.
class Composer {
public:
	/// Starts from a document: the screen without the sections only composition reads.
	/// @param document The document.
	/// @param leftOut The features to leave out, as if the document didn't have them (a view of its layers hides them).
	Composer(const json& document, const std::set<std::string, std::less<>>& leftOut)
	    : document_(document), screen_(document) {
		screen_.erase("features");
		screen_.erase("exports");
		screen_.erase("imports");
		screen_.erase("points");
		// Points may sit in components too: an app's status bar is often one.
		for(const auto& [pointer, tree] : nodeTrees(screen_)) pointsIn(*tree, pointer, points_, problems_);
		// Composition runs before the document is checked (the checker reads the composed screen), so it reads only
		// the parts that pass their own checks: a revision can't stop the app with a malformed feature.
		keepValidFeatures();
		for(const std::string& name : leftOut) features_.erase(name);
		exports_ = validSection("exports", checkExportsSection);
		imports_ = validSection("imports", checkImportsSection);
		// Only a feature that merges needs them: otherwise the document's check alone reports a malformed section.
		const bool merges =
		    std::ranges::any_of(features_, [](const auto& entry) { return entry.second->value("enabled", false); });
		if(merges && !targetsAreObjects()) features_.clear();
		for(const std::string& id : nodeIds(screen_)) ids_.insert(id);
		if(const auto keys = screen_.find("keys"); keys != screen_.end() && keys->is_object())
			for(const auto& [key, handler] : keys->items()) keyOwners_.emplace(key, "the app");
	}

	/// Merges every enabled feature, then resolves the imports.
	/// @return The screen and the problems.
	Composition run() && {
		for(const std::string& name : mergeOrder()) {
			const json& record = *features_.at(name);
			const std::string place = "features." + name;
			if(record["provides"].contains("program")) {
				runProgram(name, record, place);
				continue;
			}
			const std::size_t before = problems_.size();
			AdaptedFeature adapted = adaptFeature(name, record, exports_); // its needs bound (AdapterMapping.hpp)
			problems_.insert(problems_.end(), adapted.problems.begin(), adapted.problems.end());
			checkRequirements(name, record, place);
			checkNamespace(name, adapted.provides, place + ".provides");
			checkConflicts(name, adapted.provides, place + ".provides");
			if(problems_.size() == before) merge(name, record, std::move(adapted));
		}
		resolve();
		for(const auto& [point, pointer] : points_) dropPoints(screen_[json::json_pointer(pointer)]);
		std::vector<std::string> merged;
		merged.reserve(merged_.size());
		for(const auto& [name, release] : merged_) merged.push_back(name);
		return {std::move(screen_), std::move(problems_), std::move(extensions_), std::move(merged)};
	}

private:
	/// Checks and merges a feature that holds a program: its build joins its JSON parts, then it is checked
	/// and merged as a JSON feature is, with its built members under their own names.
	/// @param name The feature.
	/// @param record Its record.
	/// @param place Its place.
	void runProgram(const std::string& name, const json& record, const std::string& place) {
		if(!lisp::hasProgram(document_)) {
			problem(place + ".provides.program", "this feature holds code, and this app is static: install its JSON "
			                                     "version");
			return;
		}
		const std::size_t before = problems_.size();
		const BuiltFeature& built = cachedBuild(name, record["provides"]);
		problems_.insert(problems_.end(), built.problems.begin(), built.problems.end());
		if(problems_.size() != before) return;
		for(std::string& each : programReachProblems(name, built, record.value("needs", json::object())))
			problems_.push_back(std::move(each));
		json joined = record;
		joined["provides"].erase("program");
		json full = json::object();
		joinBuilt(name, built.parts, joined["provides"], full, place + ".provides");
		AdaptedFeature adapted = adaptFeature(name, joined, exports_);
		problems_.insert(problems_.end(), adapted.problems.begin(), adapted.problems.end());
		checkRequirements(name, joined, place);
		checkNamespace(name, adapted.provides, place + ".provides");
		checkFullNames(full, place + ".provides.program");
		checkConflicts(name, adapted.provides, place + ".provides");
		std::vector<std::string> placed;
		const auto required = joined.find("requires"); // a record may have none
		if(required != joined.end() && required->is_object())
			for(const json& point : required->value("points", json::array())) placed.push_back(point.get<std::string>());
		// Named, not iterated as a temporary: items() keeps a reference to it, which a range-for doesn't extend
		const json views = adapted.provides.value("views", json::object());
		for(const auto& [point, nodes] : views.items()) placed.push_back(point);
		std::vector<FeatureExtension> accepted;
		for(std::string& each : programExtensionProblems(name, built, document_, placed, accepted))
			problems_.push_back(std::move(each));
		if(problems_.size() != before) return;
		if(merge(name, record, std::move(adapted), std::move(full)))
			extensions_.insert(extensions_.end(), accepted.begin(), accepted.end());
	}

	/// Joins a feature's built parts to its JSON parts: a member a JSON feature's merge names the same way joins
	/// them by its short name (`wordCount.toggle` as the action `toggle`), the others are kept under their full names
	/// (`state.wordCount`, the style `wordCount-badge`). A member both give must be the same.
	/// @param name The feature.
	/// @param parts The built parts.
	/// @param provides The JSON parts, joined.
	/// @param full Receives the members kept under their full names, by section.
	/// @param place The parts' place.
	void joinBuilt(const std::string& name, const json& parts, json& provides, json& full, const std::string& place) {
		const std::string dotted = name + ".";
		for(const auto& [section, members] : parts.items())
			for(const auto& [key, value] : members.items()) {
				const std::string at = std::format("{}.{}.{}", place, section, key);
				if(section == "state") joinMember(provides, "state", value, at);
				else if(section == "keys") joinMember(provides["keys"], key, value, at);
				else if(section == "views" || section == "menus")
					for(const auto& [item, node] : value.items())
						joinMember(provides[section][key], section == "menus" ? item.substr(dotted.size()) : item, node,
						           std::format("{}.{}", at, item));
				else if(section != "computed" && key.starts_with(dotted))
					joinMember(provides[section], key.substr(dotted.size()), value, at);
				else if(provides.contains(section) && !provides[section].empty() &&
				        (section == "computed" || provides[section].contains(key)))
					problem(at, "both the JSON parts and the program give it, differently");
				else full[section][key] = value;
			}
	}

	/// Joins one built member to the JSON parts: added if they don't have it, else it must be the same.
	/// @param into The JSON parts' section.
	/// @param key The member's key there.
	/// @param value The built member.
	/// @param at Its place.
	void joinMember(json& into, const std::string& key, const json& value, const std::string& at) {
		if(!into.is_object()) into = json::object();
		if(!into.contains(key)) into[key] = value;
		else if(!sameValue(into[key], value)) problem(at, "both the JSON parts and the program give it, differently");
	}

	/// Checks the members a feature's program gives under their full names: the app has none of them.
	/// @param full The members, by section.
	/// @param place Their place.
	void checkFullNames(const json& full, const std::string& place) {
		for(const auto& [section, members] : full.items())
			for(const auto& [key, value] : members.items())
				if((screen_.contains(section) && screen_[section].is_object() && screen_[section].contains(key)) ||
				   (section == "exports" && exports_.contains(key)))
					problem(std::format("{}.{}.{}", place, section, key),
					        std::format("the name is taken: the app's {} has '{}'", section, key));
	}

	/// Keeps the document's feature records that pass checkFeatureRecord(); each other one is a problem.
	void keepValidFeatures() {
		const auto features = document_.find("features");
		if(features == document_.end()) return;
		if(!features->is_object()) {
			problem("features", "expected an object");
			return;
		}
		for(const auto& [name, record] : features->items()) try {
				checkFeatureRecord(name, record, "features." + name);
				features_.emplace(name, &record);
			} catch(const DocumentError& error) {
				problems_.push_back(plainMessage(error));
			}
	}

	/// One of the document's sections composition reads, if it passes its check.
	/// @param section Its name.
	/// @param check Its check (FeatureManifest.hpp).
	/// @return It, or an empty object if it is missing or fails its check (a problem then).
	json validSection(const char* section, void (*check)(const json&, const std::string&)) {
		const auto found = document_.find(section);
		if(found == document_.end()) return json::object();
		try {
			check(*found, section);
			return *found;
		} catch(const DocumentError& error) {
			problems_.push_back(plainMessage(error));
			return json::object();
		}
	}

	/// Tells whether the app's sections features merge into are objects, its menus included.
	/// @return true if they are; otherwise a problem says which isn't.
	bool targetsAreObjects() {
		for(const std::string_view section : {"state", "computed", "keys", "menus"})
			if(!objectOrMissing(section)) return false;
		for(const std::string_view section : prefixedSections)
			if(!objectOrMissing(section)) return false;
		if(const auto menus = screen_.find("menus"); menus != screen_.end())
			for(const auto& [menu, items] : menus->items())
				if(!items.is_object()) {
					problem("menus." + menu, "expected an object, so no feature merges");
					return false;
				}
		return true;
	}

	/// Tells whether a section of the app is an object, or missing.
	/// @param section Its name.
	/// @return true if it is; otherwise a problem says so.
	bool objectOrMissing(std::string_view section) {
		const auto found = screen_.find(section);
		if(found == screen_.end() || found->is_object()) return true;
		problem(std::string(section), "expected an object, so no feature merges");
		return false;
	}

	/// The enabled features in the order they merge: by "order", then name, each after the ones it requires.
	/// A dependency that isn't enabled, or a cycle, is a problem and leaves its features out.
	/// @return Their names.
	std::vector<std::string> mergeOrder() {
		std::vector<std::pair<std::pair<long long, std::string>, std::vector<std::string>>> waiting;
		for(const auto& [name, record] : features_) {
			if(!record->value("enabled", false)) continue;
			std::vector<std::string> needs;
			if(const auto wanted = record->find("requires"); wanted != record->end() && wanted->contains("features"))
				for(const auto& [other, range] : (*wanted)["features"].items()) needs.push_back(other);
			waiting.emplace_back(std::pair{record->value("order", 0LL), name}, std::move(needs));
		}
		std::ranges::sort(waiting);
		std::vector<std::string> order;
		std::set<std::string, std::less<>> placed;
		for(bool progress = true; progress && !waiting.empty();) {
			progress = false;
			for(auto it = waiting.begin(); it != waiting.end(); ++it)
				if(std::ranges::all_of(it->second, [&](const std::string& other) {
					   return placed.contains(other) || !enabled(other);
				   })) {
					placed.insert(it->first.second);
					order.push_back(it->first.second);
					waiting.erase(it);
					progress = true;
					break;
				}
		}
		for(const auto& [key, needs] : waiting)
			problems_.push_back(std::format("features.{}.requires.features: a dependency cycle", key.second));
		return order;
	}

	/// Tells whether the document has a feature, enabled.
	/// @param name Its name.
	/// @return true if it does.
	bool enabled(const std::string& name) const {
		const auto found = features_.find(name);
		return found != features_.end() && found->second->value("enabled", false);
	}

	/// Adds a problem.
	/// @param place Its place.
	/// @param message What is wrong.
	void problem(const std::string& place, const std::string& message) { problems_.push_back(place + ": " + message); }

	/// Checks what a feature requires (check 2): points, exports, services, connections, features, format.
	/// @param name The feature.
	/// @param record Its record.
	/// @param place Its place.
	void checkRequirements(const std::string& name, const json& record, const std::string& place) {
		(void)name;
		const json needs = record.value("requires", json::object());
		const std::string at = place + ".requires";
		if(needs.contains("format") && needs["format"] != document_.value("version", json()))
			problem(at + ".format", std::format("needs format {}", needs["format"].dump()));
		for(const auto& point : needs.value("points", json::array())) checkPoint(point.get<std::string>(), at + ".points");
		for(const json entries = needs.value("exports", json::object());
		    const auto& [exported, wanted] : entries.items()) {
			if(!exports_.contains(exported))
				problem(concatenate(at, ".exports.", exported), "the app doesn't export it");
			else if(exports_[exported].value("type", json()) != wanted["type"])
				problem(concatenate(at, ".exports.", exported),
				        std::format("needs a {}, the app exports a {}", wanted["type"].dump(),
				                    exports_[exported].value("type", json()).dump()));
		}
		for(const char* section : {"services", "connections"})
			for(const json entries = needs.value(section, json::object());
			    const auto& [declared, methods] : entries.items())
				if(!document_.contains(section) || !document_[section].contains(declared))
					problem(std::format("{}.{}.{}", at, section, declared),
					        std::format("the app declares no {} '{}' (a host must grant it: a revision can't)",
					                    std::string_view(section).substr(0, std::string_view(section).size() - 1),
					                    declared));
		for(const json entries = needs.value("features", json::object());
		    const auto& [other, range] : entries.items()) {
			if(!merged_.contains(other))
				problem(concatenate(at, ".features.", other),
				        enabled(other) ? "can't be merged" : "not installed, or disabled");
			else if(!satisfies(merged_.at(other), range.get<std::string>()))
				problem(concatenate(at, ".features.", other),
				        std::format("needs {}, {} is installed", range.get<std::string>(), merged_.at(other)));
		}
	}

	/// Checks that a point a feature requires exists: a node's point, or a menu.
	/// @param point The point.
	/// @param place Its place.
	void checkPoint(const std::string& point, const std::string& place) {
		if(points_.contains(point) || (screen_.contains("menus") && screen_["menus"].contains(point))) return;
		std::string offered;
		for(const auto& [name, pointer] : points_) offered += (offered.empty() ? "" : ", ") + name;
		problem(place, std::format("the app has no contribution point '{}' (it has: {})", point,
		                           offered.empty() ? "none" : offered));
	}

	/// Checks a feature's namespace (check 3): the app uses none of its names, and its ids are free.
	/// @param name The feature.
	/// @param provides What it provides.
	/// @param place Its place.
	void checkNamespace(const std::string& name, const json& provides, const std::string& place) {
		for(const char* section : {"state", "computed"})
			if(screen_.contains(section) && screen_[section].is_object() && screen_[section].contains(name))
				problem(place, std::format("the namespace '{}' is taken: the app's {} has '{}'", name, section, name));
		for(const std::string_view section : prefixedSections)
			if(const auto key = keyStartingWith(screen_.value(section, json()), name + "."))
				problem(place, std::format("the namespace '{}' is taken: the app's {} has '{}'", name, section, *key));
		for(const json entries = provides.value("views", json::object());
		    const auto& [point, nodes] : entries.items()) {
			if(!points_.contains(point))
				problem(concatenate(place, ".views.", point),
				        std::format("the app has no contribution point '{}'", point));
			for(const auto& [id, node] : nodes.items()) {
				std::vector<std::string> ids = {id};
				idsIn(node, ids);
				for(const std::string& each : ids)
					if(ids_.contains(each)) problem(std::format("{}.views.{}.{}", place, point, id), std::format("id '{}' is taken", each));
			}
		}
	}

	/// Checks a feature's conflicts (check 5): keys bound already, menus missing or holding its items.
	/// @param name The feature.
	/// @param provides What it provides.
	/// @param place Its place.
	void checkConflicts(const std::string& name, const json& provides, const std::string& place) {
		for(const json entries = provides.value("keys", json::object()); const auto& [key, handler] : entries.items())
			if(const auto owner = keyOwners_.find(key); owner != keyOwners_.end())
				problem(concatenate(place, ".keys.", key), owner->second + " binds it already (give one a \"when\")");
		for(const json entries = provides.value("menus", json::object()); const auto& [menu, items] : entries.items()) {
			if(!screen_.contains("menus") || !screen_["menus"].contains(menu)) {
				problem(concatenate(place, ".menus.", menu), std::format("the app has no menu '{}'", menu));
				continue;
			}
			for(const auto& [item, entry] : (items.contains("items") ? items["items"] : items).items())
				if(screen_["menus"][menu].contains(concatenate(name, ".", item)))
					problem(std::format("{}.menus.{}.{}", place, menu, item), "the menu has that item already");
		}
	}

	/// Merges one feature that passed its checks.
	/// @param name The feature.
	/// @param record Its record.
	/// @param adapted What it provides with its bindings applied, and what its needs stand for.
	/// @param full What its program gives under full names, by section (joinBuilt()).
	/// @return false if it grew too much to merge (a problem then).
	bool merge(const std::string& name, const json& record, AdaptedFeature adapted, json full = json::object()) {
		json provides = std::move(adapted.provides);
		provides.erase("program");
		// A feature's exports join exports_ expanded, so a later feature that uses one many times would multiply its
		// text, and a chain of them would double it at each step: what the expansions add is bounded per feature.
		std::size_t room = maxManifestBytes;
		const auto exports = exportsByLength();
		if(!replaceExports(provides, adapted.replacements, room) || !replaceExports(provides, exports, room) ||
		   !replaceExports(full, adapted.replacements, room) || !replaceExports(full, exports, room)) {
			problem(std::format("features.{}.provides", name),
			        std::format("its uses of the exports grow it by more than {} bytes", maxManifestBytes));
			return false;
		}
		if(provides.contains("state")) screen_["state"][name] = provides["state"];
		if(provides.contains("computed") && !provides["computed"].empty()) mergeComputed(name, provides["computed"]);
		for(const std::string_view section : prefixedSections)
			for(const json entries = provides.value(section, json::object());
			    const auto& [key, value] : entries.items())
				screen_[section][concatenate(name, ".", key)] = value;
		mergeKeys(name, provides);
		mergeMenus(name, provides);
		for(const json entries = provides.value("views", json::object()); const auto& [point, nodes] : entries.items())
			for(const auto& [id, node] : nodes.items()) mergeView(point, id, node);
		for(const json entries = provides.value("exports", json::object()); const auto& [key, entry] : entries.items())
			exports_[concatenate(name, ".", key)] = entry;
		for(const auto& [section, members] : full.items())
			for(const auto& [key, value] : members.items()) screen_[section][key] = value;
		merged_.emplace(name, record["release"].get<std::string>());
		return true;
	}

	/// Merges a feature's key bindings, and notes it as their owner.
	/// @param name The feature.
	/// @param provides What it provides.
	void mergeKeys(const std::string& name, const json& provides) {
		for(const json entries = provides.value("keys", json::object()); const auto& [key, handler] : entries.items()) {
			screen_["keys"][key] = handler;
			keyOwners_.emplace(key, std::format("feature '{}'", name));
		}
	}

	/// Merges a feature's menu items, each named "<feature>.<item>"; an item without "run" or "submenu" runs
	/// the feature's action of its name.
	/// @param name The feature.
	/// @param provides What it provides.
	void mergeMenus(const std::string& name, const json& provides) {
		for(const json entries = provides.value("menus", json::object()); const auto& [menu, items] : entries.items())
			for(const auto& [item, entry] : (items.contains("items") ? items["items"] : items).items()) {
				json merged = entry;
				if(!merged.contains("run") && !merged.contains("submenu")) merged["run"] = concatenate(name, ".", item);
				screen_["menus"][menu][concatenate(name, ".", item)] = std::move(merged);
			}
	}

	/// Merges a feature's computed values as one object under its name. Each is read as `computed.<name>.<key>`.
	/// @param name The feature.
	/// @param computed Its computed values, each one "{{...}}".
	void mergeComputed(const std::string& name, const json& computed) {
		std::string fields;
		for(const auto& [key, value] : computed.items()) {
			const auto expression = soleExpression(value.get<std::string>());
			if(!expression) {
				problem(std::format("features.{}.provides.computed.{}", name, key), "expected one expression, \"{{...}}\"");
				return;
			}
			fields += std::format("{}{}: ({})", fields.empty() ? "" : ", ", key, *expression);
		}
		screen_["computed"][name] = "{{ {" + fields + "} }}";
	}

	/// Appends a view to its point's children, after the app's own and the earlier features'.
	/// @param point The point.
	/// @param id The view's id.
	/// @param node The view.
	void mergeView(const std::string& point, const std::string& id, const json& node) {
		json view = {{"id", id}};
		for(const auto& [key, value] : node.items()) view[key] = value;
		std::vector<std::string> ids;
		idsIn(view, ids);
		ids_.insert(ids.begin(), ids.end());
		json& children = screen_[json::json_pointer(points_.at(point))]["children"];
		if(!children.is_array()) children = json::array();
		children.push_back(std::move(view));
	}

	/// The exports with their expressions, longest names first so "editor.textLength" wins over "editor.text".
	/// @return Name and expression.
	std::vector<std::pair<std::string, std::string>> exportsByLength() const {
		std::vector<std::pair<std::string, std::string>> found;
		for(const auto& [name, entry] : exports_.items())
			if(const auto expression = soleExpression(entry.value("value", std::string())))
				found.emplace_back(name, *expression);
		std::ranges::stable_sort(found, std::ranges::greater{}, [](const auto& item) { return item.first.size(); });
		return found;
	}

	/// Resolves the imports: each alias names a merged feature in its range, and its components' uses are
	/// renamed.
	void resolve() {
		if(imports_.empty()) return;
		std::map<std::string, std::string, std::less<>> aliases;
		for(const auto& [alias, text] : imports_.items()) {
			const auto parts = splitImport(text.get<std::string>());
			if(!parts || !merged_.contains(parts->first)) {
				problem("imports." + alias, std::format("the feature '{}' isn't installed", parts ? parts->first : ""));
				continue;
			}
			if(!satisfies(merged_.at(parts->first), parts->second)) {
				problem("imports." + alias, std::format("needs {}, {} is installed", parts->second, merged_.at(parts->first)));
				continue;
			}
			aliases.emplace(alias, parts->first);
		}
		for(const char* section : {"root", "screens", "templates", "overlays", "components"})
			if(screen_.contains(section)) resolveImports(screen_[section], aliases);
	}

	const json& document_;                                         ///< The document.
	json screen_;                                                  ///< The screen being composed.
	std::map<std::string, const json*, std::less<>> features_;     ///< The valid feature records, in the document.
	json exports_ = json::object();                                ///< The app's exports, then the features'.
	json imports_ = json::object();                                ///< The app's imports, if valid.
	std::map<std::string, std::string, std::less<>> points_;       ///< Point to node pointer.
	std::set<std::string, std::less<>> ids_;                       ///< Node ids taken.
	std::map<std::string, std::string, std::less<>> keyOwners_;    ///< Key to who binds it, for messages.
	std::map<std::string, std::string, std::less<>> merged_;       ///< Merged feature to its release.
	std::vector<std::string> problems_;                            ///< See Composition::problems.
	std::vector<FeatureExtension> extensions_;                     ///< See Composition::extensions.
};

/// Finds a node with an id in a view, depth first.
/// @param node The node.
/// @param pointer Its JSON Pointer.
/// @param id The id.
/// @param depth How deep the walk is, bounded by maxNesting.
/// @return The pointer of the node, or std::nullopt.
std::optional<std::string> findInView(const json& node, const std::string& pointer, std::string_view id, int depth) {
	if(depth > maxNesting || !node.is_object()) return std::nullopt;
	if(const auto children = node.find("children"); children != node.end() && children->is_array())
		for(std::size_t index = 0; index < children->size(); ++index) {
			const json& child = (*children)[index];
			std::string at = std::format("{}/children/{}", pointer, index);
			if(child.is_object() && child.value("id", json()) == json(id)) return at;
			if(auto found = findInView(child, at, id, depth + 1)) return found;
		}
	return std::nullopt;
}

} // namespace

bool needsComposition(const json& document) {
	return std::ranges::any_of(std::array{"features", "imports"}, [&document](const char* section) {
		const auto found = document.find(section);
		return found != document.end() && found->is_object() && !found->empty();
	});
}

Composition compose(const json& document, const std::set<std::string, std::less<>>& leftOut) {
	return Composer(document, leftOut).run();
}

json composeOrFail(const json& document) {
	Composition composed = compose(document);
	if(!composed.problems.empty()) expect::fail("", composed.problems.front());
	return std::move(composed.screen);
}

std::optional<std::string> findFeatureNode(const json& document, std::string_view id) {
	const auto features = document.find("features");
	if(features == document.end() || !features->is_object()) return std::nullopt;
	for(const auto& [name, record] : features->items()) {
		if(!record.is_object() || !record.contains("provides") || !record["provides"].contains("views")) continue;
		for(const auto& [point, nodes] : record["provides"]["views"].items()) {
			if(!nodes.is_object()) continue;
			const std::string base = std::format("/features/{}/provides/views/{}", pointerKey(name), pointerKey(point));
			for(const auto& [key, node] : nodes.items()) {
				std::string at = base + "/" + pointerKey(key);
				if(key == id) return at;
				if(auto found = findInView(node, at, id, 0)) return found;
			}
		}
	}
	return std::nullopt;
}

json featureStates(const json& document) {
	json states = json::object();
	const auto features = document.find("features");
	if(features == document.end() || !features->is_object()) return states;
	for(const auto& [name, record] : features->items()) {
		// a record not yet checked may say anything: only `"enabled": true` turns it on
		if(!record.is_object() || record.value("enabled", json()) != true || !record.contains("provides")) continue;
		const json& provides = record["provides"];
		if(provides.contains("state")) states[name] = provides["state"];
		else if(provides.contains("program")) { // its defstate, when its program builds
			const json& built = cachedBuild(name, provides).parts;
			if(built.contains("state") && built["state"].contains(name)) states[name] = built["state"][name];
		}
	}
	return states;
}

} // namespace affresco::format
