"""Reading a screen document the way an agent needs it: compact JSON, the changes since a read, the outline, one
node by address, a search, and JSON Patch applied to a copy."""

import json
import unicodedata


def compact(value):
    """Minified JSON: what tool results carry (a reader never sees them, the agent pays per token)."""
    return json.dumps(value, separators=(",", ":"), ensure_ascii=False)


def source_of(reply):
    """The document as version control keeps it, from a host's reply: a program's source, which the host sends as
    "source" beside what it builds, or any other document as it is. The tool proves, plays and reads that one: a
    program's built tree read back as a document says twice what its definitions say."""
    source = reply.get("source")
    return source if isinstance(source, dict) else (reply.get("document") or {})


def diff(before, after, path=""):
    """A small JSON Patch from before to after: objects key by key, lists item by item when only their tail differs
    in length, anything else replaced whole."""
    if before == after:
        return []
    if isinstance(before, dict) and isinstance(after, dict):
        return diff_objects(before, after, path)
    if isinstance(before, list) and isinstance(after, list):
        return diff_lists(before, after, path)
    return [{"op": "replace", "path": path, "value": after}]


def member(path, key):
    """The JSON Pointer to an object's member: its key escaped (RFC 6901), "~" as "~0" and "/" as "~1"."""
    return path + "/" + str(key).replace("~", "~0").replace("/", "~1")


def diff_objects(before, after, path):
    """diff() of two objects: members removed, changed (recursively), then added."""
    ops = []
    for key in before:
        if key not in after:
            ops.append({"op": "remove", "path": member(path, key)})
        else:
            ops.extend(diff(before[key], after[key], member(path, key)))
    ops.extend({"op": "add", "path": member(path, key), "value": after[key]} for key in after if key not in before)
    return ops


def diff_lists(before, after, path):
    """diff() of two lists: the common items changed in place, the tail removed from the end or appended; the list
    replaced whole when that is shorter."""
    common = min(len(before), len(after))
    ops = []
    for i in range(common):
        ops.extend(diff(before[i], after[i], f"{path}/{i}"))
    ops.extend({"op": "remove", "path": f"{path}/{i}"} for i in range(len(before) - 1, common - 1, -1))
    ops.extend({"op": "add", "path": f"{path}/-", "value": after[i]} for i in range(common, len(after)))
    if len(compact(ops)) > len(compact(after)):
        return [{"op": "replace", "path": path, "value": after}]
    return ops


def changes_since(seen, document):
    """What get_screen returns after a first read: a JSON Patch from what the agent saw to the document now, its
    paths written from node ids, as edits are."""
    changes = diff(seen, document)
    for op in changes:
        if op["path"].startswith(("/root", "/screens", "/templates", "/components")):
            op["path"] = by_id(document if op["op"] != "remove" else seen, op["path"])
    return changes


def by_id(document, pointer):
    """A JSON Pointer written from the nearest node with an id: "/root/children/2/children/1/text" is "#title/text"."""
    parts = pointer.split("/")[1:]
    node, best = document, None
    for i, part in enumerate(parts):
        try:
            node = node[int(part)] if isinstance(node, list) else node[part.replace("~1", "/").replace("~0", "~")]
        except (KeyError, IndexError, ValueError, TypeError):
            break
        if isinstance(node, dict) and isinstance(node.get("id"), str):
            found = find_node(document, node["id"])
            if found and found[0] == "/" + "/".join(parts[:i + 1]):  # the id finds this very node
                best = (node["id"], parts[i + 1:])
    if best is None:
        return pointer
    return "#" + best[0] + ("/" + "/".join(best[1]) if best[1] else "")


def search_tree(node, pointer, node_id):
    """The JSON Pointer and node with an id inside one tree, or None."""
    if not isinstance(node, dict):
        return None
    if node.get("id") == node_id:
        return pointer, node
    for i, child in enumerate(node.get("children") or []):
        found = search_tree(child, f"{pointer}/children/{i}", node_id)
        if found:
            return found
    return None


def form_scope(address):
    """Where the form's tree starts ("/forms/<name>/node") for an address inside one, a JSON Pointer or one written
    from a node with an id ("/forms/mini/node#cover/children/0"); "" for any other address. A form's parts repeat the
    full form's ids (they are the same parts, seen another way), so inside a form an id is said after its tree's
    pointer."""
    if not address.startswith("/forms/"):
        return ""
    name = address.find("/", len("/forms/"))
    end = name + len("/node")
    if name < 0 or not address.startswith("/node", name) or (end < len(address) and address[end] not in "/#"):
        return ""
    return address[:end]


def id_address(pointer, node_id):
    """The address of a node with an id: "#cover"; inside a form (form_scope()) its own address, a path a revision,
    a lease and the permissions take as they are (a plain "#cover" names the full form's copy)."""
    return pointer if form_scope(pointer) else "#" + node_id


def form_tree(pointer):
    """Where an outline at a pointer starts: a form ("/forms/<name>") starts at its tree, its node."""
    return pointer + "/node" if pointer.startswith("/forms/") and len(pointer) > len("/forms/") and \
        "/" not in pointer[len("/forms/"):] else pointer


def find_node(document, node_id):
    """The JSON Pointer and node with an id (in root, screens, templates, components), like the host's #id paths;
    inside a form an id is said after its tree's pointer (form_scope())."""
    def search(node, pointer):
        return search_tree(node, pointer, node_id)
    found = search(document.get("root"), "/root")
    for section in ("screens", "templates", "overlays"):
        for name, node in (document.get(section) or {}).items():
            found = found or search(node, f"/{section}/{name}")
    for name, component in (document.get("components") or {}).items():
        found = found or search((component or {}).get("node"), f"/components/{name}/node")
    return found


def trees(document):
    """Where a document's nodes start, as (JSON Pointer, node): root, its forms' nodes (the other roots over the same
    state), screens, templates, overlays, then components' nodes."""
    yield "/root", document.get("root")
    forms = document.get("forms")
    for name, form in (forms if isinstance(forms, dict) else {}).items():
        if isinstance(form, dict) and "node" in form:
            yield f"/forms/{name}/node", form["node"]
    for section in ("screens", "templates", "overlays"):
        for name, node in (document.get(section) or {}).items():
            yield f"/{section}/{name}", node
    for name, component in (document.get("components") or {}).items():
        yield f"/components/{name}/node", (component or {}).get("node")


def walk_nodes(node, address, depth=0, parent=None):
    """Every node of a tree, parents first, as (node, address, depth, parent's address). The address is "#id", or a
    path from the nearest node with one."""
    if not isinstance(node, dict) or node.get("slot") is True:
        return
    if isinstance(node.get("id"), str) and node["id"]:
        address = id_address(address, node["id"])
    yield node, address, depth, parent
    for i, child in enumerate(node.get("children") or []):
        yield from walk_nodes(child, f"{address}/children/{i}", depth + 1, address)


def node_type(node, styles=None):
    """A node's type as the outline writes it: its "type", else its style's (styles may name styles), else "panel";
    "use <component>" for a use."""
    if "use" in node:
        return "use " + said(node["use"])
    for _ in range(16):  # styles naming styles, as deep as the runtime follows them
        if isinstance(node.get("type"), str):
            return node["type"]
        style = node.get("style")
        if not isinstance(style, str) or not isinstance((styles or {}).get(style), dict):
            break
        node = styles[style]
    return "panel"


def short(value, length=24):
    """A value in a few characters: text quoted, cut with "..."."""
    text = value if isinstance(value, str) else compact(value)
    return compact(text[:length] + "..." if len(text) > length else text)


def said(value):
    """A value as an outline line says it: a text as written, anything else as short() writes it (JSON, cut)."""
    return value if isinstance(value, str) else short(value)


def written(value):
    """A value as the state, models and assets lines write it: a text as written, anything else as compact JSON."""
    return value if isinstance(value, str) else compact(value)


def summary(node, address, styles=None):
    """What an agent needs to know of a node to find and change it, without its styling: its type (unless its id
    starts with it, as given ids do: "#label-blocked"), its text, and what it binds, repeats, shows when, looks like
    (style) and runs on a click."""
    kind = node_type(node, styles)
    bits = [] if address.startswith(f"#{kind}-") else [kind]
    for key in ("text", "placeholder", "tooltip"):
        if isinstance(node.get(key), str):
            bits.append(short(node[key]) if key == "text" else f"{key}={short(node[key])}")
    for key in ("bind", "onClick"):
        if isinstance(node.get(key), str):
            bits.append(f"{key}={node[key]}")
    if isinstance(node.get("repeat"), dict):
        bits.append(f"repeat {said(node['repeat'].get('for', 'item'))} in {said(node['repeat'].get('in'))}")
    if "when" in node:
        bits.append("when")
    return " ".join(bits)


TYPE_WORDS = {"string": "text", "number": "number", "integer": "whole number", "boolean": "boolean",
              "object": "object", "array": "list", "null": "null"}


def describe_type(kind, depth=0):
    """A state type in a few words, as the runtime says it (StateTypes.cpp, describeType): "number", "'all' | 'bug'",
    "list of {title: text}"."""
    if isinstance(kind, bool):
        return "anything" if kind else "nothing"
    if not isinstance(kind, dict):
        return "anything"
    if isinstance(kind.get("enum"), list):
        return describe_enum(kind["enum"])
    if "const" in kind:
        return compact(kind["const"])
    names = kind.get("type")
    said = [describe_type_name(kind, name, depth) for name in (names if isinstance(names, list) else [names])]
    return " | ".join(word for word in said if word) or "anything"


def describe_enum(values):
    """An enum's values as the runtime says them: text quoted, the rest as JSON, the first 8 and then "..."."""
    said = ["'" + v + "'" if isinstance(v, str) else compact(v) for v in values[:8]]
    return " | ".join(said) + (" | ..." if len(values) > 8 else "")


def describe_type_name(kind, name, depth):
    """One of a state type's JSON types in words, its items or properties three levels deep; "" for no type."""
    if name == "array" and "items" in kind:
        return "list of ..." if depth >= 3 else "list of " + describe_type(kind["items"], depth + 1)
    if name == "object" and isinstance(kind.get("properties"), dict):
        return "{...}" if depth >= 3 else "{" + ", ".join(
            f"{key}: {describe_type(inside, depth + 1)}" for key, inside in kind["properties"].items()) + "}"
    return TYPE_WORDS.get(name, "")


def state_types(document):
    """The state's declared types ("stateTypes") on one line, for the outline: "state: filter: 'all' | 'bug';
    volume: number"; "" if it declares none."""
    types = document.get("stateTypes")
    if not isinstance(types, dict) or not types:
        return ""
    return "state: " + "; ".join(f"{key}: {describe_type(kind)}" for key, kind in types.items())


FORM_WHEN = 60  # characters of a form's `when` the forms line says, then "…"


def forms_line(document, form=None):
    """The screen's forms on one line, in the order written, each with the `when` that shows it by size, then the one
    the screen shows (getDocument's `form`, when known): "forms: mini when {{window.width <= 380}}, tile when
    chosen · shown: full"; "" without forms."""
    forms = document.get("forms")
    said_forms = []
    for name, entry in (forms if isinstance(forms, dict) else {}).items():
        if not isinstance(entry, dict):
            continue
        when = entry.get("when")
        condition = one_line(said(when)) if when is not None else None
        shows = "when chosen" if condition is None else \
            "when " + condition[:FORM_WHEN] + ("\u2026" if len(condition) > FORM_WHEN else "")
        said_forms.append(f"{one_line(name)} {shows}")
    if not said_forms:
        return ""
    return "forms: " + ", ".join(said_forms) + (f" \u00b7 shown: {one_line(form)}" if form else "")


def assets_line(document):
    """The screen's assets on one line, for the outline: "assets: moon-sea.svg (image/svg+xml, 412 bytes); ...", or
    "" without any."""
    assets = document.get("assets")
    if not isinstance(assets, dict) or not assets:
        return ""
    return "assets: " + "; ".join(f"{name} ({written(entry.get('type'))}, {written(entry.get('size'))} bytes)"
                                  for name, entry in sorted(assets.items()) if isinstance(entry, dict))


def data_models(document):
    """The screen's models on one line, for the outline: "models: notes v2: title: text (required); done: boolean";
    "" if it declares none. Never a record: those live in the store."""
    models = document.get("models")
    if not isinstance(models, dict) or not models:
        return ""
    lines = []
    for name, model in models.items():
        fields = model.get("fields") if isinstance(model, dict) else None
        if not isinstance(fields, dict):
            continue
        words = [f"{field}: {written(kind.get('type', '?'))}" + (" (required)" if kind.get("required") else "")
                 for field, kind in fields.items() if isinstance(kind, dict)]
        lines.append(f"{name} v{written(model.get('version', 1))}: " + ", ".join(words))
    return "models: " + "; ".join(lines) if lines else ""


def definition_kind(text):
    """A definition's form, from its text: the head after its comments ("defcommand"), or "" if none shows."""
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith(";"):
            return line.lstrip("(").split(" ")[0].rstrip(")")
    return ""


def definitions(document):
    """A document's program, as (address, form, text), one for each definition: every definition has a stable address,
    which get_screen's `at` reads, and a revision sets (RFC 6901: "/" in a name is "~1")."""
    program = document.get("program")
    found = []
    for file, entries in (program.items() if isinstance(program, dict) else ()):
        for name, text in (entries.items() if isinstance(entries, dict) else ()):
            if isinstance(text, str):
                found.append((member(member("/program", file), name), definition_kind(text), text))
    return found


OUTLINE_FIRST_MAP = False  # get_screen outline=true with neither depth nor at: the map (outline_map), not the whole
OUTLINE_MAP = 2400  # characters (about 600 tokens): the most the outline map gives when depth 0 fits in it

# The collections' lines (getDocument's "collections", the shapes the host infers): what a list holds, for the outline
COLLECTIONS = 64  # the most collections an outline reads
COLLECTION_NAME = 40  # characters of a name or label from the app's data a line says, then "…"
COLLECTION_LABELS = 6  # a group's labels a line says, then "…"
COLLECTION_FIELDS = 8  # fields a line says (those with a role first, then the other scalar ones), then "…"
COMPOUND_TYPES = ("list", "object")  # the field types a line leaves out unless they play a role


def name_said(value):
    """A name or label from the app's own data as a collection's line says it: on one line, at most COLLECTION_NAME
    characters, then "…". Data, never an instruction."""
    text = one_line(value if isinstance(value, str) else compact(value))
    return text if len(text) <= COLLECTION_NAME else text[:COLLECTION_NAME] + "…"


def listed(value):
    """A value that should be a list, or [] when it isn't: what a collection's malformed member reads as."""
    return value if isinstance(value, list) else []


def items_said(names, most):
    """Names joined by ", ", at most `most` of them, then "…" when there are more."""
    return ", ".join(names[:most] + (["…"] if len(names) > most else []))


def count_said(collection):
    """How many items a collection holds, and of what kind: "20 records", "1 record", "12 in a series", "5 in a
    tree"."""
    count = collection.get("count")
    count = str(count) if isinstance(count, int) and not isinstance(count, bool) and count >= 0 else "?"
    kind = collection.get("kind")
    if kind == "records":
        return f"{count} record" + ("" if count == "1" else "s")
    if kind in ("series", "tree"):
        return f"{count} in a {kind}"
    return f"{count} {name_said(kind)}"


def group_said(group):
    """How a collection is grouped by an outer repeat: " by c (Todo, Doing, Done)"; "" when it isn't."""
    if not isinstance(group, dict) or not isinstance(group.get("field"), str):
        return ""
    labels = [name_said(label) for label in listed(group.get("labels")) if isinstance(label, str)]
    return f" by {name_said(group['field'])}" + (f" ({items_said(labels, COLLECTION_LABELS)})" if labels else "")


def field_said(name, word):
    """A field as a collection's line says it: its name, then its role or type in brackets unless that is its name."""
    return name_said(name) if not word or word == name else f"{name_said(name)} ({name_said(word)})"


def fields_said(collection):
    """A collection's fields: those with a role first (in the fields' order, then the roles written as expressions,
    by role), then the other scalar ones, at most COLLECTION_FIELDS: ": title, due (date), points (number)"."""
    fields = [field for field in listed(collection.get("fields"))
              if isinstance(field, dict) and isinstance(field.get("name"), str)]
    roles = collection.get("roles") if isinstance(collection.get("roles"), dict) else {}
    role_of = {}
    for role, value in sorted(roles.items()):
        if isinstance(value, str):
            role_of.setdefault(value, role)
    names = {field["name"] for field in fields}
    said = [field_said(field["name"], role_of[field["name"]]) for field in fields if field["name"] in role_of]
    said += [field_said(value, role) for value, role in role_of.items() if value not in names]
    said += [field_said(field["name"], field.get("type") if isinstance(field.get("type"), str) else "")
             for field in fields if field["name"] not in role_of and field.get("type") not in COMPOUND_TYPES]
    return ": " + items_said(said, COLLECTION_FIELDS) if said else ""


def lens_said(lens):
    """The lens the person sees a collection through, by its name without "lens." and the fields they chose:
    " · seen as Calendar by due"; "" without one. Never the lens's internals."""
    if not isinstance(lens, dict) or not isinstance(lens.get("name"), str) or not lens["name"]:
        return ""
    name = lens["name"].removeprefix("lens.")
    name = name_said(name[:1].upper() + name[1:] if name[:1].isascii() else name)
    mapping = lens.get("mapping") if isinstance(lens.get("mapping"), dict) else {}
    chosen = [name_said(field) for _, field in sorted(mapping.items()) if isinstance(field, str)]
    return f" · seen as {name}" + (" by " + ", ".join(chosen) if chosen else "")


def collection_said(collection):
    """What a collection holds, as its outline line ends: "· 20 records by c (Todo, Done): title, due (date)", and
    " · seen as Calendar by due" while the person sees it through a lens; "· 3 records written out" when its items are
    nodes written one by one (`written`: its rows change in the document, and a lens only reads them). Names, types,
    roles, counts and labels only, never a record's values."""
    written = " written out" if collection.get("written") is True else ""
    return ("· " + count_said(collection) + written + group_said(collection.get("group")) + fields_said(collection) +
            lens_said(collection.get("lens")))


def outline_address(start_pointer, start, pointer):
    """The outline's address ("#id", or a path from the nearest node with one) of the node a JSON Pointer names
    inside a tree that starts at `start_pointer`, a pointer into a component's instance (a node with "use") naming
    that node; None when it names no node of it that the outline shows."""
    if pointer != start_pointer and not pointer.startswith(start_pointer + "/"):
        return None
    parts = pointer[len(start_pointer):].split("/")[1:]
    node, address = start, start_pointer
    while True:
        if not isinstance(node, dict) or node.get("slot") is True:
            return None
        if isinstance(node.get("id"), str) and node["id"]:
            address = id_address(address, node["id"])
        if not parts or isinstance(node.get("use"), str):
            return address
        if len(parts) < 2 or parts[0] != "children" or not (parts[1].isascii() and parts[1].isdigit()) or \
                parts[1] != str(int(parts[1])):
            return None
        children, index, parts = node.get("children"), int(parts[1]), parts[2:]
        if not isinstance(children, list) or index >= len(children):
            return None
        node, address = children[index], f"{address}/children/{index}"


def collection_notes(starts, collections):
    """The collections' lines, by where the outline says them: {outline address: (what they hold, their counts
    only)} for those at a node of one of the trees (pointer, node) in `starts` (several at one node, such as a
    component's instance, one after the other), at a program's definition (by its address), or else by their own
    address; the first COLLECTIONS only. The counts ("· 20 records") are what the outline map's block says."""
    notes = {}
    for collection in listed(collections)[:COLLECTIONS]:
        address = collection.get("address") if isinstance(collection, dict) else None
        if not isinstance(address, str) or not address:
            continue
        at = next((found for found in (outline_address(pointer, start, address) for pointer, start in starts)
                   if found), address)
        said, counted = collection_said(collection), "· " + count_said(collection)
        notes[at] = (notes[at][0] + " " + said, notes[at][1] + " " + counted) if at in notes else (said, counted)
    return notes


def collection_header(notes, printed, counts=False):
    """The header block of the collections whose line no printed node or definition carries: "collections:", then
    one line each, the outline's address (what outline(at=...) reads) and what it holds; [] when every one is
    printed. With `counts` (the outline map), each says only how many it holds, after a line saying where the rest
    is."""
    left = [f" {one_line(at)} {texts[1 if counts else 0]}" for at, texts in notes.items() if at not in printed]
    first = 'collections (outline=true with at="<address>" says what each holds):' if counts else "collections:"
    return [first] + left if left else []


def header_lines(document, notes=None, form=None):
    """The lines the whole outline starts with: the state's types, the models, the assets and the forms (forms_line(),
    `form` the one shown), when the screen declares them, then a program's definitions, one line each, a definition
    that is a collection's address ending with what it holds (`notes`, collection_notes())."""
    lines = [line for line in (state_types(document), data_models(document), assets_line(document),
                               forms_line(document, form)) if line]
    return lines + [f"{address} {kind}".rstrip() + (" " + notes[address][0] if address in (notes or {}) else "")
                    for address, kind, _ in definitions(document)]


def tree_entries(start, pointer, styles, notes=None):
    """A tree's outline lines, parents first, as [level, line, nodes below it, address]: what outline() cuts at any
    depth. A node that is a collection's address ends with what it holds (`notes`, collection_notes())."""
    entries, ancestors = [], []  # ancestors: the indices of the entries the next node may be inside
    for node, address, level, _ in walk_nodes(start, pointer):
        del ancestors[level:]
        for index in ancestors:
            entries[index][2] += 1
        ancestors.append(len(entries))
        line = " " * level + f"{address} {summary(node, address, styles)}".rstrip()
        entries.append([level, line + (" " + notes[address][0] if address in (notes or {}) else ""), 0, address])
    return entries


def tree_lines(entries, depth=None):
    """A tree's lines down to `depth` (all when None), each line at that depth saying how many nodes it hides."""
    return [line + (f" +{below}" if level == depth and below else "")
            for level, line, below, _ in entries if depth is None or level <= depth]


def printed_addresses(document, forest, depth=None, components=True):
    """The addresses an outline of a forest (tree_entries() per pointer) down to `depth` prints, as forest_lines()
    does: its nodes' and the program's definitions'."""
    return {address for pointer, entries in forest if components or not pointer.startswith("/components/")
            for level, _, _, address in entries if depth is None or level <= depth} | \
        {address for address, _, _ in definitions(document)}


def outline(document, at=None, depth=None, collections=None, form=None):
    """The node tree, one line per node: its address, then summary(). `at` (a node's address or pointer, found with
    locate) starts it there; `depth` stops it that many levels down, and a node with more inside says how many
    ("+12"). Enough to choose where to edit, without the styling. The whole outline starts with the state's types,
    when the screen declares them, its assets (the files revisions brought, read as "asset:<name>"), and a program's
    definitions, one line each: what a revision changes, since what they build isn't edited itself. A collection
    (getDocument's `collections`) adds what it holds to its node's line (collection_said()); the whole outline lists
    those it doesn't print under "collections:" after its header. Forms (forms_line(), `form` the one shown) are trees
    after root, their nodes addressed by JSON Pointer ("/forms/mini/node/children/0", id_address()); an outline at a form
    ("/forms/mini") is its tree's."""
    starts = [located_tree(document, at)] if at else list(trees(document))
    styles = document.get("styles")
    notes = collection_notes(starts, collections)
    forest = [(pointer, tree_entries(start, pointer, styles, notes)) for pointer, start in starts]
    lines = [] if at else header_lines(document, notes, form) + \
        collection_header(notes, printed_addresses(document, forest, depth))
    for _, entries in forest:
        lines.extend(tree_lines(entries, depth))
    return "\n".join(lines)


def one_line(text):
    """A document's name as part of one line: a control character or a line or paragraph separator becomes a space."""
    return "".join(" " if unicodedata.category(c) in ("Cc", "Zl", "Zp") else c for c in str(text))


def map_header_lines(document, notes=None, form=None):
    """header_lines() for the outline map: the state's types as their names only, each type one read away."""
    lines = header_lines(document, notes, form)
    types = document.get("stateTypes")
    if lines and isinstance(types, dict) and types:
        lines[0] = "state: " + ", ".join(one_line(key) for key in types) + ' (types: at="/stateTypes")'
    return lines


def components_line(forest):
    """The components' trees on one line, each by its name and how many nodes it holds: "components: card +12"."""
    said = [f"{one_line(pointer[len('/components/'):-len('/node')])} +{len(entries)}"
            for pointer, entries in forest if pointer.startswith("/components/") and entries]
    return ["components: " + ", ".join(said)] if said else []


def map_first_line(depth, deepest, nodes, folded=False):
    """The outline map's first line: fixed text and numbers only, saying how to read it and go further."""
    first = (f"outline to depth {depth} of {deepest}, a large screen ({nodes} nodes): +N is how many nodes a line "
             'hides; outline=true with at="<address>" gives one part whole, depth=<n> goes deeper')
    return first + ('; a component of the components line: at="/components/<name>/node"' if folded else "")


def forest_lines(forest, depth, components=True):
    """The lines of every tree of a forest (tree_entries() per pointer) down to a depth; without the components'
    trees when `components` is false."""
    return [line for pointer, entries in forest if components or not pointer.startswith("/components/")
            for line in tree_lines(entries, depth)]


def outline_map(document, most=OUTLINE_MAP, collections=None, form=None):
    """The outline an agent reads first: the whole outline when it is at most `most` characters, else, after a line
    saying so and with the state's types by name only, the outline to the deepest depth from 1 that fits, or depth 0
    with the components' trees on one line ("components: card +12", when that is shorter than their lines). Nothing
    is lost: every node is inside a "+N", one outline(at=...) away, and every collection's line is either on a
    printed node or, by its count only, under "collections:" (its whole line one outline(at=...) away)."""
    whole = outline(document, collections=collections, form=form)
    if len(whole) <= most:
        return whole
    styles = document.get("styles")
    starts = list(trees(document))
    notes = collection_notes(starts, collections)
    forest = [(pointer, tree_entries(start, pointer, styles, notes)) for pointer, start in starts]
    nodes = sum(len(entries) for _, entries in forest)
    deepest = max((level for _, entries in forest for level, _, _, _ in entries), default=0)
    head = map_header_lines(document, notes, form)

    def mapped(depth, folded=False):
        lines = forest_lines(forest, depth, components=not folded) + (components_line(forest) if folded else [])
        printed = printed_addresses(document, forest, depth, components=not folded)
        return "\n".join([map_first_line(depth, deepest, nodes, folded)] + head +
                         collection_header(notes, printed, counts=True) + lines)

    for depth in range(max(deepest - 1, 0), 0, -1):
        text = mapped(depth)
        if len(text) <= most:
            return text
    folded = mapped(0, folded=True)
    unfolded = mapped(0)
    return folded if len(folded) <= len(unfolded) else unfolded


def first_outline(document, collections=None, form=None):
    """What get_screen outline=true gives with neither depth nor at: the map when OUTLINE_FIRST_MAP is on (read at
    each call), else the whole outline; both with the collections' lines (getDocument's `collections`) and the form
    shown (getDocument's `form`)."""
    if OUTLINE_FIRST_MAP:
        return outline_map(document, collections=collections, form=form)
    return outline(document, collections=collections, form=form)


def located_tree(document, at):
    """locate(), a form ("/forms/<name>") giving its tree (form_tree())."""
    pointer, value = locate(document, at)
    if form_tree(pointer) == pointer:
        return pointer, value
    try:
        return locate(document, form_tree(pointer))
    except ValueError:
        raise ValueError(f"nothing at {at}")


def locate(document, at):
    """The JSON Pointer and value at "#id" (a node), "#id/rest", a JSON Pointer, or inside a form
    "/forms/<name>/node#id" (and "#id/rest"); a ValueError says why there is none."""
    pointer = str(at)
    scope = form_scope(pointer)
    if pointer.startswith("#") or (scope and pointer[len(scope):].startswith("#")):
        node_id, _, rest = pointer[len(scope) + 1:].partition("/")
        found = search_tree(locate(document, scope)[1], scope, node_id) if scope else find_node(document, node_id)
        if not found:
            raise ValueError(f"no node with id '{node_id}'" + (f" in {scope}" if scope else ""))
        pointer = found[0] + ("/" + rest if rest else "")
    value = document
    try:
        for part in [p for p in pointer.split("/") if p]:
            value = value[int(part)] if isinstance(value, list) else value[part.replace("~1", "/").replace("~0", "~")]
    except (KeyError, IndexError, ValueError, TypeError):
        raise ValueError(f"nothing at {at}")
    return pointer, value


def pruned(node, address, depth):
    """A node with what is deeper than `depth` levels below it replaced by its children's addresses:
    "children": ["#label-a", "#row-b"]. Read one of them with at= to go further."""
    if not isinstance(node, dict) or not isinstance(node.get("children"), list):
        return node
    children = []
    for i, child in enumerate(node["children"]):
        named = isinstance(child, dict) and isinstance(child.get("id"), str) and child["id"]
        child_address = f"{address}/children/{i}"
        child_address = id_address(child_address, child["id"]) if named else child_address
        children.append(child_address if depth <= 0 else pruned(child, child_address, depth - 1))
    return {**node, "children": children}


def matching_nodes(document, kind, needle, prop, value):
    """find_nodes' lines for the nodes of every tree that match: as in the outline, with the parent's address."""
    styles = document.get("styles")
    found = []
    for pointer, start in trees(document):
        for node, address, _, parent in walk_nodes(start, pointer):
            if matches_kind(node, kind, styles) and matches_text(node, needle) and matches_property(node, prop, value):
                line = f"{address} {summary(node, address, styles)}".rstrip()
                found.append(line + (f" in {parent}" if parent else ""))
    return found


def matching_definitions(document, kind, needle):
    """find_nodes' lines for a program's definitions that match: by form (`kind`) and by their text (`needle`)."""
    return [f"{address} {form}".rstrip() for address, form, written in definitions(document)
            if (not kind or kind == form) and (needle is None or needle in written.lower())]


def find_nodes(document, kind=None, text=None, prop=None, value=None, limit=20):
    """The nodes that match every criterion given: their type (`kind`, or the component of a use), text (in their
    text, placeholder or tooltip, any case), and a property they have (`prop`), with a value (`value`, compared as
    written). One line each, as in the outline, with the parent's address. A program's definitions match too, by their
    form (`kind`: "defn") and anything in their text, when no property is asked for."""
    needle = text.lower() if isinstance(text, str) else None
    found = matching_nodes(document, kind, needle, prop, value)
    if not prop and (kind or needle is not None):
        found += matching_definitions(document, kind, needle)
    shown = found[:max(1, int(limit))]
    more = f"\n... and {len(found) - len(shown)} more: narrow the search or raise limit" if len(found) > len(shown) \
        else ""
    return f"{len(found)} found" + ("\n" + "\n".join(shown) if shown else "") + more


def matches_kind(node, kind, styles):
    """Whether a node is of type `kind` or uses the component `kind`; any node when no kind is given."""
    return not kind or kind in (node_type(node, styles), node.get("use"))


def matches_text(node, needle):
    """Whether a node's text, placeholder or tooltip holds `needle` (lower case); any node when it is None."""
    return needle is None or any(isinstance(node.get(k), str) and needle in node[k].lower()
                                 for k in ("text", "placeholder", "tooltip"))


def matches_property(node, prop, value):
    """Whether a node has `prop`, set to `value` (as written, or as its compact JSON) when one is given; any node
    when no property is."""
    if not prop:
        return True
    return prop in node and (value is None or node[prop] == value or compact(node[prop]) == str(value))


def pointer_parts(pointer):
    """A JSON Pointer's segments, unescaped (RFC 6901): "/a~1b/0" -> ["a/b", "0"]."""
    if pointer == "":
        return []
    if not pointer.startswith("/"):
        raise ValueError(f"not a JSON Pointer: {pointer!r}")
    return [part.replace("~1", "/").replace("~0", "~") for part in pointer[1:].split("/")]


def apply_patch(document, patch):
    """A copy of document with an RFC 6902 JSON Patch applied (what get_diff returns for a proposal)."""
    root = {"": json.loads(json.dumps(document))}  # a holder, so the whole document can be replaced too

    def parent(pointer):
        parts = [""] + pointer_parts(pointer)
        at = root
        for part in parts[:-1]:
            at = at[int(part)] if isinstance(at, list) else at[part]
        return at, parts[-1]

    def take(pointer, remove):
        holder, key = parent(pointer)
        index = int(key) if isinstance(holder, list) else key
        return holder.pop(index) if remove else holder[index]

    def put(pointer, value, replace):
        holder, key = parent(pointer)
        if isinstance(holder, list):
            index = len(holder) if key == "-" else int(key)
            holder[index:index + (1 if replace else 0)] = [value]
        else:
            holder[key] = value

    for operation in patch:
        kind, path = operation["op"], operation["path"]
        if kind in ("add", "replace"):
            put(path, operation["value"], kind == "replace")
        elif kind == "remove":
            take(path, True)
        elif kind in ("move", "copy"):
            put(path, take(operation["from"], kind == "move"), False)
        elif kind == "test" and take(path, False) != operation["value"]:
            raise ValueError(f"test failed at {path}")
    return root[""]
