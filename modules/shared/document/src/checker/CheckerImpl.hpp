#pragma once

/// @file
/// The checker's private parts, shared by its source files: Checker.cpp (passes, findings, hints),
/// CheckerNodes.cpp (nodes, components, styles, handlers and steps) and CheckerValues.cpp (expressions, paths and
/// what the state holds). Their shared vocabulary is CheckerShapes.hpp.

#include "Checker.hpp"
#include "CheckerShapes.hpp"

#include "Expression.hpp"
#include "InterfaceParts.hpp"
#include "ProgramRules.hpp"
#include "BuildLimits.hpp"
#include "StateTypes.hpp"

#include "affresco/core/Color.hpp"

#include <cstdint>
#include <deque>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace affresco::format::checker {

/// Checks one document. Not thread-safe (expressions compile through the main thread's cache); a checker
/// lives for one check.
class Checker {
public:
	/// Prepares a check.
	/// @param document The document; references to it are kept.
	/// @param state The state to check against.
	/// @param nativeActions Actions the application registered; a reference is kept.
	Checker(const json& document, const json& state, const std::set<std::string, std::less<>>& nativeActions);

	/// Runs the passes.
	/// @return The findings of the last pass; std::nullopt if the document is too large (maxVisits).
	[[nodiscard]] std::optional<std::vector<Finding>> run();

private:
	/* Passes (Checker.cpp) */
	/// Walks the whole document once, learning what steps write and collecting findings.
	void pass();
	/// Walks the sections that hold nodes and values: computed, theme, root, screens and templates.
	void walkNodes();
	/// Walks the screen-wide handlers: keys, onLoad and watch.
	void walkHandlers();
	/// Walks styles, components and actions that nothing reached, with every variable allowed.
	void walkUnreached();
	/// Records a finding.
	/// @param place Where.
	/// @param problem What.
	/// @param hint What may be meant, or "".
	void report(const std::string& place, std::string problem, std::string hint = {});
	/// A finding's hint, made only while the pass has hints left (maxHints).
	/// @param make Makes the hint (hintFor()).
	/// @return The hint, or "" once maxHints findings have one.
	template <typename Make> [[nodiscard]] std::string hint(Make make) {
		if(hints_ >= maxHints) return {};
		++hints_;
		return make();
	}
	/// Counts one visit against maxVisits.
	/// @return false once the limit is passed: the check stops.
	[[nodiscard]] bool visit();
	/// A top-level section, if it is an object.
	/// @param name E.g. "actions".
	/// @return The section, or nullptr.
	[[nodiscard]] const json* section(const char* name) const;
	/// An entry of a section.
	/// @param sectionName E.g. "styles".
	/// @param name The entry.
	/// @return The entry, or nullptr.
	[[nodiscard]] const json* definition(const char* sectionName, const std::string& name) const;
	/// The names a section defines.
	/// @param sectionName E.g. "colors".
	/// @return Its keys.
	[[nodiscard]] std::vector<std::string> definedNames(const char* sectionName) const;
	/// Reports a reference to an entry a section doesn't define.
	/// @param kind For the message: "style", "color", ...
	/// @param sectionName The section.
	/// @param name The entry.
	/// @param prefix Written before names in the message ("@" for colours).
	/// @param place Where the reference is.
	void refer(std::string_view kind, const char* sectionName, const std::string& name, std::string_view prefix,
	           const std::string& place);

	/* Nodes (CheckerNodes.cpp) */
	/// Checks a node and its children.
	/// @param node The node.
	/// @param place Where it is.
	/// @param scope Its parent's variables.
	/// @param slot An enclosing use's children, for a `{"slot": true}` inside a component.
	/// @param child Whether it is a child (only children may "use" and "repeat", as in the runtime).
	void walkNode(const json& node, const std::string& place, const Scope& scope, const Slot* slot, bool child);

	/// Reads some members of an object as values that may hold expressions.
	/// @param owner The object.
	/// @param keys The members.
	/// @param place Its place.
	/// @param scope The variables they see.
	void readTexts(const json& owner, std::initializer_list<const char*> keys, const std::string& place,
	               const Scope& scope);

	/// Reads the titles outside the nodes, which may name keys of "strings": the window's, the commands', the
	/// menu items' and the settings'.
	/// @param scope The variables they see.
	void walkDeclaredTexts(const Scope& scope);
	/// Warns of a rule of `permissions.run` that names a command the document doesn't have (a prefix ending in
	/// `*` may name commands still to come, and isn't warned of).
	void walkRunRules();
	/// Checks a node once its component, if any, is in: styles, repeat, variables, properties, children.
	/// @param node The node.
	/// @param scope Its parent's variables.
	/// @param slot A use's children, for a `{"slot": true}` inside a component.
	/// @param child Whether it is a child (only children may "repeat").
	void walkPrepared(Prepared& node, const Scope& scope, const Slot* slot, bool child);
	/// Replaces a use with its component, reporting unknown components and parameters.
	/// @param node The node; becomes the component's node with the use's properties on top.
	/// @param slot Receives the use's children when the component has a slot.
	/// @return false if the component is unknown.
	bool expandUse(Prepared& node, Slot& slot);
	/// Finds a component, reporting it if there is none (or it has no node).
	/// @param name The component.
	/// @param place Where it is used.
	/// @return The component, or nullptr.
	[[nodiscard]] const json* componentNamed(const std::string& name, const std::string& place);
	/// Gives a component's node its parameters: the defaults, then the use's "with".
	/// @param use The node with "use".
	/// @param component The component.
	/// @param name Its name.
	/// @param places Receives where each parameter's value was written.
	/// @param written Whether @p use is written in the document (its unknown parameters are reported).
	/// @return The parameters, the node's "with".
	[[nodiscard]] json takeParameters(const Prepared& use, const json& component, const std::string& name,
	                                  std::map<std::string, std::string>& places, bool written);
	/// Merges static styles into a node, reporting unknown ones.
	/// @param node The node.
	/// @param depth Styles inside styles so far.
	void applyStyles(Prepared& node, int depth);
	/// Adds the layers of styles, and of the styles they use, reporting unknown ones.
	/// @param names A style's name, or a list of them.
	/// @param place Where they are named.
	/// @param depth Styles inside styles so far.
	/// @param styles Receives the layers, the ones that win last.
	void mergeStyles(const json& names, const std::string& place, int depth, std::vector<Layer>& styles);
	/// Adds a repeat's variables: the item and its index.
	/// @param node The node.
	/// @param scope The layer to add them to.
	void walkRepeat(const Prepared& node, Scope& scope);
	/// Adds the variables of "with", "let" and "check", each seeing the ones before it.
	/// @param node The node.
	/// @param layer The layer to add them to.
	void walkLayer(const Prepared& node, Scope& layer);
	/// Adds the variables of "check": value, valid and error.
	/// @param node The node.
	/// @param check Its "check".
	/// @param layer The layer to add them to.
	void walkCheck(const Prepared& node, const json& check, Scope& layer);
	/// Checks a node's own properties: values, references and handlers.
	/// @param node The node.
	/// @param scope Its variables.
	void walkProperties(const Prepared& node, const Scope& scope);
	/// Checks one property of a node.
	/// @param node The node.
	/// @param key The property.
	/// @param value Its value.
	/// @param layer The object it was written in.
	/// @param scope The node's variables.
	void walkProperty(const Prepared& node, const std::string& key, const json& value, const Layer& layer,
	                  const Scope& scope);
	/// Checks a "backdrop", an "elevation" or a "drag" (checkStyling()), and the text on a part with a backdrop
	/// (checkBackdropContrast()).
	/// @param node The node.
	/// @param key The property.
	/// @param value Its value, as written.
	/// @param place Where it is.
	void walkStyling(const Prepared& node, const std::string& key, const json& value, const std::string& place);
	/// Checks "shape" (Shapes.hpp): `false` or known roles, each to a field name or an expression that may read the
	/// item as `it`, on a node that holds a collection.
	/// @param node The node.
	/// @param value Its value.
	/// @param scope The node's variables.
	/// @param place Where it is.
	void walkShape(const Prepared& node, const json& value, const Scope& scope, const std::string& place);
	/// Checks the keys only some places take (CheckerPlaces.cpp): "tucked" on a child, "filter" on a collection.
	/// @param node The node.
	/// @param child Whether it is a child of another node.
	void walkPlacedKeys(const Prepared& node, bool child);
	/// Checks a property that holds behaviour: an event handler, "keys" or "every".
	/// @param key The property.
	/// @param value Its value.
	/// @param scope The node's variables.
	/// @param place Where it is.
	/// @return false if the property holds no behaviour.
	bool walkBehaviour(const std::string& key, const json& value, const Scope& scope, const std::string& place);
	/// Checks a style chosen by an expression: its names, and each style it may choose.
	/// @param node The node.
	/// @param style The expression.
	/// @param place Where it is.
	/// @param scope Its variables.
	void walkDynamicStyle(const Prepared& node, const json& style, const std::string& place, const Scope& scope);
	/// Checks the names of styles, fonts and colours a property refers to.
	/// @param key The property.
	/// @param value Its value.
	/// @param place Where it is.
	void references(const std::string& key, const json& value, const std::string& place);
	/// Checks "bind", "caret" or "viewport": a state path the control reads and writes.
	/// @param key "bind", "caret" or "viewport".
	/// @param value The path, or an expression giving one.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkBinding(const std::string& key, const json& value, const Scope& scope, const std::string& place);
	/// Checks "overlay", whose "open" is a state path that "dismiss" writes.
	/// @param value The overlay.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkOverlay(const json& value, const Scope& scope, const std::string& place);
	/// Checks a node's children, putting a use's children where the component has its slot.
	/// @param node The node.
	/// @param scope Its variables.
	/// @param slot The use's children, if any.
	void walkChildren(const Prepared& node, const Scope& scope, const Slot* slot);
	/// Checks a use's children on their own (when the component's body was already checked).
	/// @param slot The use's children.
	/// @param scope The variables they see.
	void walkSlot(const Slot& slot, const Scope& scope);

	/* Behaviour (CheckerNodes.cpp) */
	/// Checks a handler: an action name or steps.
	/// @param handler The handler.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkHandler(const json& handler, const Scope& scope, const std::string& place);
	/// Checks a scope's "keys": handlers and bindings `{when, do, with}` (or lists of them), the same key
	/// twice with the same "when", and a single press that a chord starting with it shadows.
	/// @param keys The "keys" object.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkKeys(const json& keys, const Scope& scope, const std::string& place);
	/// Checks one key binding `{when, do, with}`: its "when" and "with" read in the scope, its "do" with the
	/// "with" names in scope too.
	/// @param binding The binding.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkKeyBinding(const json& binding, const Scope& scope, const std::string& place);
	/// Checks a list of steps, or one step.
	/// @param steps The steps.
	/// @param scope The variables.
	/// @param place Where they are.
	void walkSteps(const json& steps, const Scope& scope, const std::string& place);
	/// Checks one step.
	/// @param step The step.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkStep(const json& step, const Scope& scope, const std::string& place);
	/// Checks the values a step reads, and the screen a "navigate" names.
	/// @param kind The step.
	/// @param step The step's object.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkStepValues(std::string_view kind, const json& step, const Scope& scope, const std::string& place);
	/// Checks the steps inside a step: then, else, do and onError (which sees `error`).
	/// @param step The step.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkNestedSteps(const json& step, const Scope& scope, const std::string& place);

	/* Images (CheckerImages.cpp) */

	/// Records what the "images" section publishes: each image's snapshot at its "into" path.
	void walkImages();
	/// Checks an "image" step: the images section it needs, the image it names ("of", or the only one), its
	/// operation, and the keys of its "with" that the operation reads.
	/// @param step The step's object.
	/// @param place Where it is.
	void walkImageStep(const json& step, const std::string& place);
	/// Checks an "image" step's "with": the asset it names, and that its operation reads every key.
	/// @param with The arguments, an object.
	/// @param operation The operation.
	/// @param place Where the step is.
	void checkImageArguments(const json& with, const ImageOperationWords& operation, const std::string& place);

	/* Audio (CheckerAudio.cpp) */

	/// Records what the "audio" section publishes: each sound's state at its "into" path.
	void walkAudio();
	/// Checks an "audio" step: the audio section it needs, the sound it names ("of", or the only one) and its
	/// operation.
	/// @param step The step's object.
	/// @param place Where it is.
	void walkAudioStep(const json& step, const std::string& place);

	/* Styling (CheckerStyling.cpp) */

	/// Checks a "backdrop", an "elevation" or a drag's "momentum" and "spring": their shapes and ranges.
	/// @param key The property.
	/// @param value Its value, as written.
	/// @param place Where it is.
	/// @return false if the key is none of these, so nothing was checked.
	bool checkStyling(const std::string& key, const json& value, const std::string& place);
	/// Reports text, the node's own or a child's, whose "textColor" has less than leastBackdropContrast on the node's
	/// "color" laid over a black or a white backdrop, in either theme: a translucent part's text must stay readable
	/// whatever is behind it.
	/// @param node The node, which has a "backdrop".
	void checkBackdropContrast(const Prepared& node);
	/// A colour known before the app runs: a literal, or a name of "colors", "tokens" or the kit's tokens.
	/// @param value The colour, as written.
	/// @param theme "dark" or "light".
	/// @param followsKit Whether the document takes the kit's light values (followsLibraryThemes()).
	/// @return The colour, or std::nullopt for an expression or a name defined nowhere.
	[[nodiscard]] std::optional<Color> staticColor(const json& value, const char* theme, bool followsKit) const;

	/* Portals (CheckerPortals.cpp) */

	/// Checks a "portal" step: a literal address names one of the screen's nodes.
	/// @param step The step's object.
	/// @param place Where it is.
	void walkPortalStep(const json& step, const std::string& place);
	/// Checks that each id of a portal's literal address ("#id", or ids separated by spaces) is one of the screen's
	/// nodes.
	/// @param path The address.
	/// @param at Where it is, for a finding.
	void checkPortalIds(std::string_view path, const std::string& at);
	/// Records what a state step (set, push, toggle, increment, animate, remove, call into) writes.
	/// @param kind The step.
	/// @param step The step's object.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkWrite(std::string_view kind, const json& step, const Scope& scope, const std::string& place);
	/// Checks a "run" step: its "with" values, then the action with them as variables.
	/// @param step The step.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkRun(const json& step, const Scope& scope, const std::string& place);
	/// Checks a "forEach" step: its list, then its steps with the item as a variable.
	/// @param step The step.
	/// @param scope The variables.
	/// @param place Where it is.
	void walkForEach(const json& step, const Scope& scope, const std::string& place);
	/// Checks a "lisp" step's function.
	/// @param name The function.
	/// @param place The step's place.
	void callProgramFunction(const std::string& name, const std::string& place);
	/// Tells whether the document's program defines a name, worked out once per check: a handler that calls a
	/// function would otherwise go over the whole program again.
	/// @param name The name.
	/// @return true if it does.
	[[nodiscard]] bool programDefines(const std::string& name);
	/// Checks an action run by name, with the caller's variables (as the runtime runs it).
	/// @param name The action.
	/// @param scope The caller's variables.
	/// @param place Where it is named.
	void callAction(const std::string& name, const Scope& scope, const std::string& place);

	/* Values (CheckerValues.cpp) */
	/// Checks a value as evaluate() reads it: templates, expressions, operators, objects and lists.
	/// @param value The value.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may hold.
	[[nodiscard]] Shape shapeOf(const json& value, const Scope& scope, const std::string& place);
	/// Checks a value as shapeOf() does, for what it refers to only: no shape is built.
	/// @param value The value.
	/// @param scope The variables.
	/// @param place Where it is.
	void read(const json& value, const Scope& scope, const std::string& place);
	/// Checks a string's placeholders.
	/// @param text The string.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may hold: a lone placeholder keeps its type.
	[[nodiscard]] Shape shapeOfText(std::string_view text, const Scope& scope, const std::string& place);
	/// Checks the inside of one `{{ }}`.
	/// @param text The expression.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may hold.
	[[nodiscard]] Shape shapeOfExpression(std::string_view text, const Scope& scope, const std::string& place);
	/// Checks one `$` operator.
	/// @param name E.g. "$get".
	/// @param raw Its arguments, unevaluated.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may give.
	[[nodiscard]] Shape shapeOfOperator(const std::string& name, const json& raw, const Scope& scope,
	                                    const std::string& place);
	/// Checks the other operators: their arguments, and what kind of value they give.
	/// @param name The operator.
	/// @param raw Its arguments.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may give.
	[[nodiscard]] Shape shapeOfResult(const std::string& name, const json& raw, const Scope& scope,
	                                  const std::string& place);
	/// Checks `$if`, `$and`, `$or` and `$coalesce`, which give one of their arguments.
	/// @param name The operator.
	/// @param raw Its arguments.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return The merge of what they may give.
	[[nodiscard]] Shape shapeOfChoice(const std::string& name, const json& raw, const Scope& scope,
	                                  const std::string& place);
	/// Checks the list functions, whose second argument sees each item as `it`.
	/// @param name E.g. "$filter".
	/// @param raw Its arguments.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it may give.
	[[nodiscard]] Shape shapeOfItems(const std::string& name, const json& raw, const Scope& scope,
	                                 const std::string& place);
	/// Checks a compiled path, `{"$get": [root, key, ...]}`.
	/// @param raw The operator's arguments.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it reads.
	[[nodiscard]] Shape shapeOfGet(const json& raw, const Scope& scope, const std::string& place);
	/// Checks a path written as text: "state.items[state.current].title".
	/// @param text The path.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it reads.
	[[nodiscard]] Shape shapeOfPath(std::string_view text, const Scope& scope, const std::string& place);
	/// Follows a path from its variable, reporting what doesn't exist.
	/// @param root The variable.
	/// @param keys The keys after it.
	/// @param scope The variables.
	/// @param place Where it is.
	/// @return What it reads.
	[[nodiscard]] Shape follow(const std::string& root, const std::vector<PathKey>& keys, const Scope& scope,
	                           const std::string& place);
	/// Follows keys from a shape.
	/// @param start The shape.
	/// @param described The path so far, as written, for messages.
	/// @param keys The keys.
	/// @param first The first key to follow.
	/// @param scope The variables (for index expressions).
	/// @param place Where it is.
	/// @return What it reads.
	[[nodiscard]] Shape walkKeys(const Shape& start, std::string described, const std::vector<PathKey>& keys,
	                             std::size_t first, const Scope& scope, const std::string& place);
	/// Reads one key of a shape.
	/// @param shape The shape.
	/// @param described Its path, for messages.
	/// @param name The key.
	/// @param place Where it is.
	/// @return The key's shape; anything (after a finding) if it can't be there.
	[[nodiscard]] const Shape& member(const Shape& shape, const std::string& described, const std::string& name,
	                                  const std::string& place);
	/// A variable's shape, found as the runtime finds variables.
	/// @param name The variable.
	/// @param scope The variables in scope.
	/// @return Its shape, or nullptr if there is no such variable.
	[[nodiscard]] const Shape* variable(const std::string& name, const Scope& scope) const;
	/// The names visible in a scope, for suggestions.
	/// @param scope The variables.
	/// @return Local and screen-wide names.
	[[nodiscard]] static std::vector<std::string> visibleNames(const Scope& scope);
	/// The local names in a scope as a set: actions and components are checked once per set.
	/// @param scope The variables.
	/// @return A bitmap of the names' numbers (nameNumber()): equal for the same set of names.
	[[nodiscard]] std::string variableNames(const Scope& scope);
	/// A variable's name as a number, the same for the same name throughout the check.
	/// @param name The name.
	/// @return Its number.
	[[nodiscard]] std::uint32_t nameNumber(std::string_view name);
	/// A computed value's shape, checking its expression the first time in a pass.
	/// @param name The computed value.
	/// @return Its shape (anything inside a circle).
	[[nodiscard]] const Shape& computedShape(const std::string& name);
	/// Splits a text path into keys, as the runtime does.
	/// @param text The path.
	/// @param place Where it is.
	/// @return The keys, the variable first; std::nullopt (after a finding) if it is malformed.
	[[nodiscard]] std::optional<std::vector<PathKey>> parsePath(std::string_view text, const std::string& place);
	/// Reads what is inside a path's brackets: an index, or an expression giving a key.
	/// @param inner The text inside the brackets.
	/// @param place Where the path is.
	/// @return The key (neither an index nor an expression, after a finding, if it doesn't parse).
	[[nodiscard]] PathKey parseIndex(std::string_view inner, const std::string& place);
	/// Checks the state path a step or control writes, and records what it writes, so reading it is fine.
	/// @param target The state path.
	/// @param value What is written.
	/// @param change How it is written.
	/// @param scope The variables (for index expressions).
	/// @param place Where it is.
	void write(const json& target, const Shape& value, Change change, const Scope& scope, const std::string& place);
	/// Checks that the setting a step writes is declared in "settings".
	/// @param keys The path written, "settings" first.
	/// @param place Where it is.
	void writeSetting(const std::vector<PathKey>& keys, const std::string& place);

	/* Typed state (CheckerTypes.cpp) */
	/// Reads "stateTypes": what the state may hold gains each declared key and property.
	void learnTypes();
	/// Reads "models" and "queries": what `data` holds under a name, a list of records with their model's fields only,
	/// so a binding to a field the model doesn't have is found (CheckerData.cpp). A binding reads it as `data.<name>`.
	void learnData();
	/// Reads the program's source: a state path a definition names in a text (`(set "state.files" ...)`, or
	/// `(str "state.files[" f "]")` for a place it computes) may hold anything, as the checker doesn't run functions to
	/// see what they write. Text holding no path is no write; a comment naming one only makes the check looser.
	void learnProgramWrites();
	/// The declared type at a state path.
	/// @param keys The path's keys, "state" first.
	/// @return The type, or nullptr if none is declared there.
	[[nodiscard]] const json* typeOf(const std::vector<PathKey>& keys) const;
	/// The kinds of value a value as written may give: its own, or an expression's, when known.
	/// @param value The value.
	/// @return The kinds; anyKind when unknown.
	[[nodiscard]] Kinds kindsOf(const json& value) const;
	/// The kinds of value a compiled expression may give.
	/// @param tree The operator tree.
	/// @return The kinds; anyKind when unknown.
	[[nodiscard]] Kinds kindsOfTree(const json& tree) const;
	/// The kinds of value `$if`, `$and`, `$or` and `$coalesce` may give: one of their arguments'.
	/// @param name The operator.
	/// @param raw Its arguments.
	/// @return The kinds; anyKind for another operator.
	[[nodiscard]] Kinds kindsOfChoice(std::string_view name, const json& raw) const;
	/// Checks a value written to a typed place: in full if it is used as it is, else the kinds it may give.
	/// @param type The type there.
	/// @param value The value as written.
	/// @param keys The path written to, "state" first.
	/// @param place Where the value is.
	/// @param inside What is written inside the path, for the message: "" or "[...]" for an item pushed.
	void checkValue(const json& type, const json& value, const std::vector<PathKey>& keys, const std::string& place,
	                std::string_view inside);
	/// Checks what a state step writes against the type declared where it writes.
	/// @param kind The step: set, push, toggle, increment or animate.
	/// @param step The step's object.
	/// @param place Where it is.
	void checkWrite(std::string_view kind, const json& step, const std::string& place);
	/// Reports a value whose kinds a type doesn't take.
	/// @param type The type.
	/// @param kinds What the value may be.
	/// @param keys The path written to, "state" first.
	/// @param place Where the value is.
	/// @param what Who writes, for the message: "this writes", "a slider writes".
	void expectKinds(const json& type, Kinds kinds, const std::vector<PathKey>& keys, const std::string& place,
	                 std::string_view what);
	/// Checks a widget's "bind" against the type declared at the path: a toggle writes true or false, a
	/// slider a number, a text area or an editor text.
	/// @param node The node.
	/// @param target The state path.
	/// @param place Where it is.
	void checkBind(const Prepared& node, const json& target, const std::string& place);
	/// Checks `a == b` and `a != b` where one side is a state path with an "enum" or a "const" and the other
	/// a value it never takes.
	/// @param raw The operator's arguments.
	/// @param place Where it is.
	void checkComparison(const json& raw, const std::string& place);

	const json& document_;        ///< The document.
	const json* types_ = nullptr; ///< Its "stateTypes", if it has them.
	/// The entries of each large section by name, made on its first lookup: an ordered object finds a key by
	/// looking at each one, and the document stays as it is while it is checked.
	mutable std::map<std::string, Members, std::less<>> entries_;
	const std::set<std::string, std::less<>>& nativeActions_; ///< Registered actions.
	Shape state_;                                             ///< What the state may hold, learnt pass by pass.
	Shape data_ = Shape::object();                            ///< What `data` holds (learnData()).
	Learning learnt_ = Learning::nothing;                     ///< What this pass learnt about the state.
	std::set<Finding> findings_;                              ///< This pass's findings.
	std::unordered_set<std::string> walked_; ///< Actions and components checked, with their variables' names.
	std::deque<std::string> names_;          ///< The variables' names numbered so far (nameNumber()).
	/// The numbers of names_, by the names they view (nameNumber()).
	std::unordered_map<std::string_view, std::uint32_t> nameNumbers_;
	std::set<std::string, std::less<>> actionsReached_;    ///< Actions a node or handler runs.
	std::set<std::string, std::less<>> componentsReached_; ///< Components a node uses.
	/// Computed values checked in this pass. A map, not a JSON object (a vector): a shape read through a
	/// reference stays where it is while other computed values are added.
	std::map<std::string, Shape, std::less<>> computedShapes_;
	std::vector<std::string> computing_;                  ///< Computed values being checked (finds circles).
	std::size_t visits_ = 0;                              ///< Visits so far (maxVisits).
	Work work_;                                           ///< Shape nodes it may still copy.
	bool exhausted_ = false;                              ///< maxVisits or maxShapeWork was passed.
	std::size_t hints_ = 0;                               ///< Hints made in this pass (maxHints).
	int nodeDepth_ = 0;                                   ///< Nodes inside each other now (maxDepth).
	int actionDepth_ = 0;                                 ///< Actions inside each other now (maxActionDepth).
	int styleDepth_ = 0;                                  ///< Styles chosen inside chosen styles now (16 at most).
	std::optional<std::set<std::string>> programDefined_; ///< The program's definitions (programDefines()).
};

} // namespace affresco::format::checker
