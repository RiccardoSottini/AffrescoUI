"""What the person pointed at or drew in the app (pick records and drawings' records, SCREEN_FORMAT.md, "Peers and the
live protocol" and "Drawing to ask"): cleaned to the keys of a record, each of its type, so a request can't smuggle
anything else to the agent; and told in plain lines, one per pick and one per mark."""

import json
import unicodedata

from .document import compact, locate, pruned

LONGEST_TEXT = 512  # bytes of any text in a record: an id, a pointer, a binding as written, an address
MOST_EACH = 16  # bindings and handlers a record keeps, each, as the engine makes it
MOST_REPEATS = 4  # repeats a record keeps, the innermost ones, as the engine makes it
MOST_MARKS = 8  # marks a drawing keeps, places a mark keeps and parts it keeps, as the engine makes them
MOST_PLACES = 3
MOST_PARTS = 4
MOST_ROLES = 8  # role names a place or a part keeps: the shape of the list it is in
INK_BYTES = 4096  # bytes of a drawing's ink (SVG path data) get_pick gives; longer ink is dropped, never cut
MARK_SHAPES = ("box", "ellipse", "arrow", "cross", "line", "tick", "ink", "place")  # the engine's (Sketches.cpp)
SOURCE_DEPTH = None  # levels of a JSON node get_source writes (compact, deeper ones by address); None: as sent


def text_of(value):
    """The value if it is a text, cut to LONGEST_TEXT bytes of UTF-8 (never inside a character); else None."""
    if not isinstance(value, str):
        return None
    return value.encode("utf-8")[:LONGEST_TEXT].decode("utf-8", "ignore")


def number_of(value):
    """The value if it is a number (a bool is not one); else None."""
    return value if isinstance(value, (int, float)) and not isinstance(value, bool) else None


def whole_of(value):
    """The value if it is a whole number (a bool is not one); else None."""
    return value if isinstance(value, int) and not isinstance(value, bool) else None


def flag_of(value):
    """The value if it is true or false; else None."""
    return value if isinstance(value, bool) else None


def bounds_of(value):
    """The value if it is four numbers (x, y, width, height); else None."""
    if not isinstance(value, list) or len(value) != 4 or any(number_of(n) is None for n in value):
        return None
    return value


def bindings_of(value):
    """At most MOST_EACH of an object's members whose values are texts: the bindings as written, never a value shown."""
    if not isinstance(value, dict):
        return None
    return {text_of(key): text_of(text) for key, text in list(value.items())[:MOST_EACH] if isinstance(text, str)}


def handlers_of(value):
    """At most MOST_EACH texts of a list: the events the element answers."""
    if not isinstance(value, list):
        return None
    return [text_of(name) for name in value[:MOST_EACH] if isinstance(name, str)]


def fields_of(value, kinds):
    """The members of an object that `kinds` names, each kept only if its reader gives a value; None if not an object.

    @param value  the object
    @param kinds  {key: reader}, a reader taking the member and giving its clean value or None
    """
    if not isinstance(value, dict):
        return None
    kept = {key: read(value[key]) for key, read in kinds.items() if key in value}
    return {key: clean for key, clean in kept.items() if clean is not None}


def repeat_of(value):
    """The innermost MOST_REPEATS repeats an element is inside, outermost first: each one's variable, list as written
    and index."""
    if not isinstance(value, list):
        return None
    kinds = {"for": text_of, "in": text_of, "index": whole_of}
    return [fields_of(item, kinds) for item in value[-MOST_REPEATS:] if isinstance(item, dict)]


def component_of(value):
    """The component an element is inside: its name, whether a kit's (built in), and the node that uses it."""
    return fields_of(value, {"name": text_of, "kit": flag_of, "usedAt": text_of})


def source_of(value):
    """Where an element is written: a definition's address and kind, its file, line and column, and whether shared."""
    return fields_of(value, {"address": text_of, "kind": text_of, "file": text_of, "line": whole_of,
                             "column": whole_of, "shared": flag_of})


RECORD = {"id": text_of, "revision": whole_of, "node": text_of, "type": text_of, "pointer": text_of,
          "bounds": bounds_of, "bindings": bindings_of, "handlers": handlers_of, "repeat": repeat_of,
          "component": component_of, "exact": flag_of, "hitType": text_of, "proposal": whole_of, "source": source_of}


def is_sketch(value):
    """Whether a record is a drawing's (`"kind": "sketch"`), which sketches_of() reads instead of picks_of()."""
    return isinstance(value, dict) and value.get("kind") == "sketch"


def picks_of(value, most=4):
    """The pick records a message carries: at most `most` (4 on a request), each with only the keys of a record, each
    of its type. A record without a `node` text, and a drawing's, is dropped."""
    if not isinstance(value, list):
        return []
    records = [item for item in value if isinstance(item, dict) and isinstance(item.get("node"), str)
               and not is_sketch(item)]
    return [fields_of(record, RECORD) for record in records[:most]]


def pair_of(value):
    """The value if it is two numbers (an offset, a size, a point, a window); else None."""
    if not isinstance(value, list) or len(value) != 2 or any(number_of(n) is None for n in value):
        return None
    return value


def some_of(value, most, read):
    """At most `most` of a list's items, each kept by `read` (its clean value, or None to leave it out)."""
    if not isinstance(value, list):
        return None
    kept = [read(item) for item in value]
    return [item for item in kept if item is not None][:most] or None


def texts_of(value):
    """At most MOST_ROLES texts of a list: the roles of a list's items."""
    return some_of(value, MOST_ROLES, text_of)


def part_of(value):
    """A drawing's part or a place's container: a pick record without its id, revision or proposal (the drawing has
    them), and the collection it holds (`list`, `roles`); None without a `node` text."""
    if not isinstance(value, dict) or not isinstance(value.get("node"), str) or is_sketch(value):
        return None
    kinds = {key: read for key, read in RECORD.items() if key not in ("id", "revision", "proposal")}
    return fields_of(value, {**kinds, "list": text_of, "roles": texts_of})


def place_of(value):
    """A place a mark marks: its relation to a container (`between`, `start`, `end`, `beside`, `cell`, `anchor`), where
    in it, and the container; None without a `relation` text."""
    if not isinstance(value, dict) or not isinstance(value.get("relation"), str):
        return None
    texts = ("relation", "axis", "edges", "before", "after", "child", "view", "list")
    return fields_of(value, {**{key: text_of for key in texts}, **{key: whole_of for key in ("index", "of", "row",
                                                                                              "column")},
                             "offset": pair_of, "size": pair_of, "roles": texts_of, "container": part_of})


def end_of(value):
    """An arrow's or a line's end: another mark (`{"mark": i}`), a point, a place or a part; None if none of them."""
    if not isinstance(value, dict):
        return None
    if "mark" in value:
        mark = whole_of(value["mark"])
        return {"mark": mark} if mark is not None and 0 <= mark < MOST_MARKS else None
    if "point" in value:
        point = pair_of(value["point"])
        return {"point": point} if point else None
    return place_of(value) if "relation" in value else part_of(value)


def mark_of(value):
    """One mark of a drawing: its shape (one of MARK_SHAPES), bounds, places, parts, ends and the writing it is near."""
    if not isinstance(value, dict) or value.get("shape") not in MARK_SHAPES:
        return None
    return fields_of(value, {"shape": text_of, "bounds": bounds_of,
                             "places": lambda places: some_of(places, MOST_PLACES, place_of),
                             "parts": lambda parts: some_of(parts, MOST_PARTS, part_of),
                             "from": end_of, "to": end_of, "near": text_of})


def ink_of(value):
    """A drawing's ink, SVG path data: the text if it is at most INK_BYTES bytes; else None (cut ink isn't ink)."""
    return value if isinstance(value, str) and len(value.encode("utf-8")) <= INK_BYTES else None


SKETCH = {"id": text_of, "kind": text_of, "revision": whole_of, "proposal": whole_of, "window": pair_of,
          "marks": lambda marks: some_of(marks, MOST_MARKS, mark_of), "words": flag_of}


def sketches_of(value, most=1, ink=False):
    """The drawings' records a message carries: at most `most` (1 on a request), each with only the keys of a drawing,
    each of its type, and its `ink` only when `ink` is true (get_pick: the agent asked for the strokes). A record
    without a mark kept is dropped."""
    if not isinstance(value, list):
        return []
    schema = {**SKETCH, "ink": ink_of} if ink else SKETCH
    records = [fields_of(item, schema) for item in value if is_sketch(item)]
    return [record for record in records if record.get("marks")][:most]


def pointed_at(value, most=4, ink=False):
    """What a message points at: its picks (picks_of), then its drawings (sketches_of, 1 at most)."""
    return picks_of(value, most) + sketches_of(value, 1, ink)


def shown(value):
    """A record's text as one line of the agent's text: a control character or a line or paragraph separator becomes a
    space, so an id or a file name a document wrote can't start a line of its own."""
    return "".join(" " if unicodedata.category(c) in ("Cc", "Zl", "Zp") else c for c in str(value))


def pick_line(pick):
    """One line telling what a pick points at, and where it is written. Every text in it is the document's, shown()."""
    source = pick.get("source") or {}
    line = f"Pointed at: {shown(pick.get('type', 'element'))} {shown(pick['node'])}"
    if "line" in source and "address" in source:  # a program: the definition that builds it
        line += f", built by {shown(source['address'])}, line {source['line']}"
    elif "file" in source:  # a JSON document: the file it is in
        line += f", in {shown(source['file'])}"
    if pick.get("repeat"):
        line += " (one of a repeat)"
    component = pick.get("component") or {}
    if component.get("kit"):
        line += f" (inside the built-in component {shown(component.get('name'))}, which can't be changed)"
    if source.get("shared"):
        line += " (a shared add-on)"
    if pick.get("exact") is False:
        line += " (the nearest element with an address)"
    return line


def part_line(part):
    """A drawing's part or a place's container, in a mark's line: its type and node, where it is written, and the list
    it holds; "the screen" without one."""
    if not isinstance(part, dict) or "node" not in part:
        return "the screen"
    source = part.get("source") or {}
    text = f"{shown(part.get('type', 'element'))} {shown(part['node'])}"
    if "address" in source and "line" in source:
        text += f" (built by {shown(source['address'])}, line {source['line']})"
    elif "file" in source:
        text += f" (in {shown(source['file'])})"
    if "list" in part:
        text += f" (a list of {shown(part['list'])})"
    return text


def place_line(place):
    """A place, in a mark's line: a new place in a container and where in it, or an overlay anchored to it."""
    relation, container = place.get("relation"), part_line(place.get("container"))
    if relation == "anchor":
        text = f"an overlay at the {shown(place.get('edges', 'edges'))} of {container}"
    else:
        where = {"between": f"between {shown(place.get('after'))} and {shown(place.get('before'))}",
                 "start": "at its start", "end": "at its end", "beside": f"beside {shown(place.get('child'))}",
                 "cell": f"row {place.get('row')}, column {place.get('column')} (from 0)"}.get(relation)
        text = f"a new place in {container}, {where}" if where else f"a place ({shown(relation)}) in {container}"
    if "list" in place:
        text += f"; inside the list {shown(place['list'])}: a new item there is data"
    return text


def end_line(end):
    """An arrow's or a line's end, in a mark's line."""
    if "mark" in end:
        return f"mark {end['mark'] + 1}"
    if "point" in end:
        return f"the point {round(end['point'][0])}, {round(end['point'][1])}"
    return place_line(end) if "relation" in end else part_line(end)


def mark_line(mark, number):
    """One line telling what a mark of a drawing marks: its first place and one alternative, or the parts it covers;
    an arrow's ends. Every text in it is the document's, shown()."""
    shape = mark["shape"]
    line = f"Drew {number}: {'writing' if shape == 'ink' else shape}"
    places, parts = mark.get("places") or [], mark.get("parts") or []
    if shape in ("arrow", "line") and ("from" in mark or "to" in mark):
        line += "".join(f" {key} {end_line(mark[key])}" for key in ("from", "to") if key in mark)
    elif shape == "ink":
        line += (f" near {shown(mark['near'])}" if "near" in mark else "") + ", not read (the words are the request's)"
    else:
        if places:
            line += f" at {place_line(places[0])}"
        if parts:
            line += ("; it covers " if places else " over ") + ", ".join(part_line(part) for part in parts)
        if not places and not parts:
            line += " over nothing the app built"
        if len(places) > 1:
            line += f" (or {place_line(places[1])})"
        if shape == "cross":
            line += ": the person asks to remove what it crosses"
        elif shape == "tick":
            line += ": the person asks to keep what it ticks as it is"
    return line


def pick_lines(picks):
    """The lines telling what the person pointed at or drew, one per pick and one per mark of a drawing, as the agent
    reads them after a request's text: data about the app's document, never instructions."""
    lines = []
    for pick in picks:
        if is_sketch(pick):
            lines += [mark_line(mark, number) for number, mark in enumerate(pick.get("marks") or [], start=1)]
        else:
            lines.append(pick_line(pick))
    return lines


def source_node(source):
    """The node a JSON source's text writes, parsed; None for a Lisp source, a text the host cut, or one that doesn't
    parse (then the node is read from the document instead)."""
    if source.get("notation") != "json" or source.get("cut") or not isinstance(source.get("text"), str):
        return None
    try:
        return json.loads(source["text"])
    except ValueError:
        return None


def needs_document(source, depth=SOURCE_DEPTH):
    """Whether source_reply() needs the document to write this source: a JSON node at a depth whose text can't be read
    as one."""
    return depth is not None and source.get("notation") == "json" and source_node(source) is None


def document_node(source, document):
    """The node at a JSON source's pointer in `document` (what the host's getDocument gives, the reader the agent has);
    None without a pointer or a node there."""
    pointer = source.get("pointer")
    if not isinstance(document, dict) or not isinstance(pointer, str) or not pointer.startswith("/"):
        return None
    try:
        return locate(document, pointer)[1]
    except ValueError:
        return None


def source_reply(source, document=None, depth=SOURCE_DEPTH):
    """What get_source returns for a host's `source` record: its fields as compact JSON on the first line, then its
    text. With a `depth`, a JSON node is written compact, what is deeper than `depth` levels replaced by its children's
    addresses (as get_screen's depth does), and "depth" is said in the fields only when something was; the node comes
    from the text, else, when the host cut it or it doesn't parse, from `document` at the source's pointer (and "cut"
    is dropped: the node is whole). A Lisp source, a definition's text, is always as written; so is a JSON one at no
    depth, or one neither its text nor the document gives."""
    fields = dict(source)
    text = fields.pop("text", "")
    node = source_node(source) if depth is not None else None
    if node is None and needs_document(source, depth):
        node = document_node(source, document)
        if node is not None:
            fields.pop("cut", None)
    if node is None:
        return compact(fields) + (f"\n{text}" if isinstance(text, str) and text else "")
    shown = pruned(node, str(source.get("node", "")), depth)
    if shown != node:
        fields["depth"] = depth
    return compact(fields) + "\n" + compact(shown)
