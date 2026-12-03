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


def find_node(document, node_id):
    """The JSON Pointer and node with an id (in root, screens, templates, components), like the host's #id paths."""
    def search(node, pointer):
        if not isinstance(node, dict):
            return None
        if node.get("id") == node_id:
            return pointer, node
        for i, child in enumerate(node.get("children") or []):
            found = search(child, f"{pointer}/children/{i}")
            if found:
                return found
        return None
    found = search(document.get("root"), "/root")
    for section in ("screens", "templates", "overlays"):
        for name, node in (document.get(section) or {}).items():
            found = found or search(node, f"/{section}/{name}")
    for name, component in (document.get("components") or {}).items():
        found = found or search((component or {}).get("node"), f"/components/{name}/node")
    return found


def trees(document):
    """Where a document's nodes start, as (JSON Pointer, node): root, screens, templates, overlays, then components'
    nodes."""
    yield "/root", document.get("root")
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
        address = "#" + node["id"]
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


def header_lines(document):
    """The lines the whole outline starts with: the state's types, the models and the assets, when the screen declares
    them, then a program's definitions, one line each."""
    lines = [line for line in (state_types(document), data_models(document), assets_line(document)) if line]
    return lines + [f"{address} {kind}".rstrip() for address, kind, _ in definitions(document)]


def tree_entries(start, pointer, styles):
    """A tree's outline lines, parents first, as [level, line, nodes below it]: what outline() cuts at any depth."""
    entries, ancestors = [], []  # ancestors: the indices of the entries the next node may be inside
    for node, address, level, _ in walk_nodes(start, pointer):
        del ancestors[level:]
        for index in ancestors:
            entries[index][2] += 1
        ancestors.append(len(entries))
        entries.append([level, " " * level + f"{address} {summary(node, address, styles)}".rstrip(), 0])
    return entries


def tree_lines(entries, depth=None):
    """A tree's lines down to `depth` (all when None), each line at that depth saying how many nodes it hides."""
    return [line + (f" +{below}" if level == depth and below else "")
            for level, line, below in entries if depth is None or level <= depth]


def outline(document, at=None, depth=None):
    """The node tree, one line per node: its address, then summary(). `at` (a node's address or pointer, found with
    locate) starts it there; `depth` stops it that many levels down, and a node with more inside says how many
    ("+12"). Enough to choose where to edit, without the styling. The whole outline starts with the state's types,
    when the screen declares them, its assets (the files revisions brought, read as "asset:<name>"), and a program's
    definitions, one line each: what a revision changes, since what they build isn't edited itself."""
    starts = [locate(document, at)] if at else trees(document)
    styles = document.get("styles")
    lines = [] if at else header_lines(document)
    for pointer, start in starts:
        lines.extend(tree_lines(tree_entries(start, pointer, styles), depth))
    return "\n".join(lines)


def one_line(text):
    """A document's name as part of one line: a control character or a line or paragraph separator becomes a space."""
    return "".join(" " if unicodedata.category(c) in ("Cc", "Zl", "Zp") else c for c in str(text))


def map_header_lines(document):
    """header_lines() for the outline map: the state's types as their names only, each type one read away."""
    lines = header_lines(document)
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


def outline_map(document, most=OUTLINE_MAP):
    """The outline an agent reads first: the whole outline when it is at most `most` characters, else, after a line
    saying so and with the state's types by name only, the outline to the deepest depth from 1 that fits, or depth 0
    with the components' trees on one line ("components: card +12", when that is shorter than their lines). Nothing
    is lost: every node is inside a "+N", one outline(at=...) away."""
    whole = outline(document)
    if len(whole) <= most:
        return whole
    styles = document.get("styles")
    forest = [(pointer, tree_entries(start, pointer, styles)) for pointer, start in trees(document)]
    nodes = sum(len(entries) for _, entries in forest)
    deepest = max((level for _, entries in forest for level, _, _ in entries), default=0)
    head = map_header_lines(document)

    def mapped(depth, lines, folded=False):
        return "\n".join([map_first_line(depth, deepest, nodes, folded)] + head + lines)

    for depth in range(max(deepest - 1, 0), 0, -1):
        text = mapped(depth, forest_lines(forest, depth))
        if len(text) <= most:
            return text
    folded = mapped(0, forest_lines(forest, 0, components=False) + components_line(forest), folded=True)
    unfolded = mapped(0, forest_lines(forest, 0))
    return folded if len(folded) <= len(unfolded) else unfolded


def first_outline(document):
    """What get_screen outline=true gives with neither depth nor at: the map when OUTLINE_FIRST_MAP is on (read at
    each call), else the whole outline."""
    return outline_map(document) if OUTLINE_FIRST_MAP else outline(document)


def locate(document, at):
    """The JSON Pointer and value at "#id" (a node), "#id/rest", or a JSON Pointer; a ValueError says why there is
    none."""
    pointer = str(at)
    if pointer.startswith("#"):
        node_id, _, rest = pointer[1:].partition("/")
        found = find_node(document, node_id)
        if not found:
            raise ValueError(f"no node with id '{node_id}'")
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
        child_address = "#" + child["id"] if named else f"{address}/children/{i}"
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
