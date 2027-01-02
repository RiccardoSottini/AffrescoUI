#!/usr/bin/env python3
"""Writes a first draft of a data file of an app as a Lisp program (SCREEN_FORMAT.md, "Writing an app as a program").

A data file of an example's lisp/ folder (a screen or a part it includes: one map, the JSON tree in parentheses) becomes
definitions: each section's members their own forms (`defstate`, `defcomputed`, `defstyle`, `defcomponent`, `defmenu`,
`deftokens`, `defkey`, `defcustom`), the root a `defscreen main` that calls small views (`defview`), each repeat a
`repeat`, and every `{{...}}` text the Lisp form it means (`affrescoui_convert lisp-binding`). What it doesn't know how to
write as a definition (actions as steps, watch, channels...) goes in a `defpart`, for a person to make functions of.

It is a draft: the views are cut where the tree is long, named after their nodes' ids, and their docstrings say only
that; a person names them, writes what they are for, turns step maps into functions and puts the text in the locales.
The draft builds to the same tree as the data file, so the app draws the same.

    python3 deprecated/tools/notation/lisp_program.py <file.lisp> [--entry] [--lines 15] [-o out.lisp] [--locales locales]
                                           [--defaults] [--cli build/affrescoui_convert]
    python3 deprecated/tools/notation/lisp_program.py <file.lisp> --bindings | --handlers | --split 40

--bindings only rewrites a file's "{{...}}" texts as the forms they mean, in place: for a program already written, or a
data file that stays data (models.lisp), whose ~forms then build to the same text.

--handlers only rewrites a file's `{:run f :with {...}}` steps that call a function of the program (a defn or a
defcommand of its folder) as `~(handler f args...)`, the arguments in the function's order.

--split 40 cuts the longest child with an id of each view or component over 40 lines into a view of its own, called with
the parameters it uses, until each is at most 40 lines or has no such child: its docstring names the node, for a person
to write what it is.

Every draft starts with its ns label (`(ns flow.board)`: the app, the folders below lisp/, the file), and its includes
become the label's (:require ...), in their order: a code file of the app that declares its own label by that dotted
name, any other file (data, a shared file, a code file with no label) by its path. Its code is written as the commands
it calls give it: the draft writes no form of its own that a shorter one says (not=, when-not, inc, empty?...).

--entry writes the screen's own sections (window, fonts, strings, persist, permissions, theme) as defscreen main's
options; without it, they go in a defpart. --locales moves each language of
its strings section to a data file of its own (locales/en.lisp), which it includes. --defaults, for a shared add-on,
writes its tokens, keys and default language as a defdefaults, which an app's own replace. A text it can't translate stays as
written, and is listed on standard error. Only the standard library, and the built converter.
"""

import argparse
import json
import os
import re
import sys
import tempfile

# What the notation's scripts share is beside those that stay, in tools/notation
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "notation"))
from _common import ROOT, run_cli  # noqa: E402  pylint: disable=wrong-import-position,import-error

# The screen's own sections, defscreen main's options in the entry
SCREEN_OPTIONS = ("window", "strings", "fonts", "persist", "devices", "permissions", "theme")
# The sections written one definition per member, and the form that defines each
MEMBER_FORMS = {"state": "defstate", "computed": "defcomputed", "styles": "defstyle", "components": "defcomponent",
                "menus": "defmenu"}
# What the language has: a view isn't named so
TAKEN = set()


class Draft:
    """What is being written: the forms, the texts to translate, and the views cut out."""

    def __init__(self, cli, lines, avoid):
        """A draft written with the converter `cli`, cutting a view out of a child longer than `lines`, and
        naming no view as one of the names in `avoid`."""
        self.cli = cli
        self.lines = lines
        self.names = set(avoid)
        self.views = []
        self.untranslated = []
        self.counter = 0

    def marker(self, filling=""):
        """A word the printer writes as it is, replaced afterwards: as long as what replaces it, on its first line, so
        that the printer breaks the lines where they will be long."""
        self.counter += 1
        mark = f"@@m{self.counter}@@"
        width = min(len(filling.split("\n")[0]), 110) if "\n" in filling else min(len(filling), 110)
        return mark + "x" * max(0, width - len(mark))


def run(command, given=None):
    """Runs the converter; its output."""
    done = run_cli(command, input=given, capture_output=True, text=True)
    if done.returncode != 0:
        sys.exit(f"lisp_program: {' '.join(command[:2])}: {done.stderr.strip()}")
    return done.stdout


def printed(draft, value):
    """A value in the Lisp notation, as the canonical printer writes it."""
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as file:
        json.dump(value, file, ensure_ascii=False)
    try:
        return run([draft.cli, "value", file.name, "--to", "lisp"]).rstrip("\n")
    finally:
        os.remove(file.name)


def translations(draft, texts):
    """Each text's Lisp form, or None where it can't be translated."""
    if not texts:
        return {}
    answers = json.loads(run([draft.cli, "lisp-binding", "--batch"], json.dumps(texts)))
    return {text: answer.get("form") for text, answer in zip(texts, answers)}


def texts_in(value, found):
    """Every text with `{{` in a value, notes left out."""
    if isinstance(value, str):
        if "{{" in value:
            found.add(value)
    elif isinstance(value, list):
        for item in value:
            texts_in(item, found)
    elif isinstance(value, dict):
        for key, item in value.items():
            if key != "note":
                texts_in(item, found)


def kebab(name):
    """`topBar` as `top-bar`."""
    return re.sub(r"(?<=[a-z0-9])([A-Z])", r"-\1", name).lower().replace("_", "-")


def view_name(draft, node, parent):
    """A name for a view of a node, which nothing else has."""
    base = kebab(re.sub(r"\{\{.*?\}\}", "", str(node.get("id") or f"{parent}-{node.get('type', 'node')}")))
    base = re.sub(r"[^a-z0-9-]+", "-", base).strip("-") or "view"
    name = base if base not in draft.names and base not in TAKEN else base + "-view"
    number = 2
    while name in draft.names or name in TAKEN:
        name, number = f"{base}-{number}", number + 1
    draft.names.add(name)
    return name


def uses(form_texts, name):
    """Whether one of some forms reads a name: `card`, `card.title`."""
    pattern = re.compile(r"(?<![\w.\-@$])" + re.escape(name) + r"(?=[.\s)\]}]|$)")
    return any(pattern.search(text) for text in form_texts)


class Writer:
    """Writes values as templates: markers for what is code, filled in once printed."""

    def __init__(self, draft, forms):
        """A writer for a draft, with the Lisp form of each text that has `{{` (`forms`, None where there is none)."""
        self.draft = draft
        self.forms = forms
        self.fills = {}

    def value(self, value, key=None):
        """A value with each text that has `{{` replaced by a marker for its form."""
        if isinstance(value, str):
            if key == "note" or "{{" not in value:
                return value
            form = self.forms.get(value)
            if form is None:
                self.draft.untranslated.append(value)
                return value
            mark = self.draft.marker("~" + form)
            self.fills[mark] = "~" + form
            return mark + "!" if key == "id" else mark  # not a plain word: the printer writes :id, not #id
        if isinstance(value, list):
            return [self.value(item) for item in value]
        if isinstance(value, dict):
            return {name: self.value(item, name) for name, item in value.items()}
        return value

    def node(self, node, scope, parent, depth):
        """A node as a template: its children cut into views where they are long, its repeats `repeat` forms."""
        out = {}
        for name, item in node.items():
            if name == "children" and isinstance(item, list):
                out[name] = [self.child(child, scope, node.get("id") or parent, depth) for child in item]
            else:
                out[name] = self.value(item, name)
        return out

    def child(self, child, scope, parent, depth):
        """A child: as it is, or a marker for a repeat or a view."""
        if not isinstance(child, dict):  # a child is a node, with a type or without
            return self.value(child)
        repeat = child.get("repeat")
        if isinstance(repeat, dict) and "for" in repeat and "in" in repeat:
            return self.repeated(child, repeat, scope, parent, depth)
        return self.maybe_view(child, scope, parent, depth)

    def repeated(self, child, repeat, scope, parent, depth):
        """`~(repeat [item list :index i :key k] body)`."""
        body = {name: item for name, item in child.items() if name != "repeat"}
        item, index = repeat["for"], repeat.get("index")
        inner = scope + [item] + ([index] if index else [])
        text = self.text_of(self.node(body, inner, parent, depth + 1))
        source_text = self.repeat_source(repeat["in"])
        options = self.repeat_options(repeat, index)
        used = [name for name in inner if uses([text], name)]
        call = self.view_call(body, text, used, parent) if len(text.split("\n")) > self.draft.lines else None
        body = call or "`" + text.replace("\n", "\n ")
        filling = f"~(repeat [{item} {source_text}{options}]\n  " + body.replace("\n", "\n  ") + ")"
        mark = self.draft.marker(filling)
        self.fills[mark] = filling
        return mark

    def repeat_source(self, source):
        """The text of a repeat's list: its form, or, if it has none, as written (a text it can't translate is listed);
        an expression written without its braces is read as one."""
        if isinstance(source, str) and "{{" not in source and not re.fullmatch(r"[A-Za-z_][\w.]*", source):
            source = "{{" + source + "}}"  # an expression without its braces
        source_form = self.forms.get(source) if isinstance(source, str) and "{{" in source else None
        if isinstance(source, str) and "{{" in source and source_form is None:
            self.draft.untranslated.append(source)
        return source_form or (source if isinstance(source, str) else json.dumps(source))

    def repeat_options(self, repeat, index):
        """A repeat's ` :index i :key k`, as far as it has them."""
        options = f" :index {index}" if index else ""
        if "key" in repeat:
            key = repeat["key"]
            translated = self.forms.get(key) if isinstance(key, str) and "{{" in key else None
            options += " :key " + (translated or json.dumps(key))
        return options

    def maybe_view(self, child, scope, parent, depth):
        """A child as it is, or, if it is long, a call of a view cut out of it."""
        text = self.text_of(self.node(child, scope, parent, depth + 1))
        if len(text.split("\n")) <= self.draft.lines:
            return self.reparse(text)
        used = [name for name in scope if uses([text], name)]
        call = "~" + self.view_call(child, text, used, parent)
        mark = self.draft.marker(call)
        self.fills[mark] = call
        return mark

    def view_call(self, node, text, params, parent):
        """Cuts a view out: its definition is kept, and its call returned."""
        name = view_name(self.draft, node, parent)
        doc = node.get("note") if isinstance(node.get("note"), str) else "#" + re.sub(r"\{\{.*?\}\}", "", str(node.get("id", name))) + "."
        body = "\n".join(("  `" if at == 0 else "   ") + line for at, line in enumerate(text.split("\n")))
        self.draft.views.append(f"(defview {name} {json.dumps(doc, ensure_ascii=False)} [{' '.join(params)}]\n"
                                f"{body})")
        return f"({name}{''.join(' ' + param for param in params)})"

    def text_of(self, value):
        """A template's text, its markers filled."""
        return fill(printed(self.draft, value), self.fills)

    def reparse(self, text):
        """A child already written as text: a marker for it."""
        mark = self.draft.marker(text)
        self.fills[mark] = text
        return mark


WIDTH = 116
# Forms whose body goes on the next lines, two spaces in
BODY_FORMS = {"fn", "let", "when", "do", "loop", "repeat", "defview", "defn", "defcomponent"}


def parse_form(text):
    """A form's text as nested (opening, items) tuples and atoms, a prefix (~, `, ') kept with what it is before."""
    tokens = re.findall(r'"(?:\\.|[^"\\])*"|[()\[\]{}]|[~`\']@?|[^\s()\[\]{}"~`\']+', text)
    position = 0

    def read():
        """The form at the position, which it moves past."""
        nonlocal position
        token = tokens[position]
        position += 1
        if token in ("~", "`", "'", "~@"):
            return (token, read())
        if token in "([{":
            closing = {"(": ")", "[": "]", "{": "}"}[token]
            items = []
            while tokens[position] != closing:
                items.append(read())
            position += 1
            return (token, items)
        return token

    return read()


def flat(node):
    """A parsed form on one line."""
    if isinstance(node, str):
        return node
    opening, inner = node
    if opening in ("~", "`", "'", "~@"):
        return opening + flat(inner)
    closing = {"(": ")", "[": "]", "{": "}"}[opening]
    return opening + " ".join(flat(item) for item in inner) + closing


def pretty(node, column):
    """A parsed form laid out to fit the width: on one line when it fits, else one argument a line."""
    text = flat(node)
    if isinstance(node, str) or column + len(text) <= WIDTH:
        return text
    opening, inner = node
    if opening in ("~", "`", "'", "~@"):
        return opening + pretty(inner, column + len(opening))
    closing = {"(": ")", "[": "]", "{": "}"}[opening]
    if opening == "{":
        return pretty_map(inner, column)
    if opening == "[" or not inner or not isinstance(inner[0], str):
        return opening + ("\n" + " " * (column + 1)).join(pretty(item, column + 1) for item in inner) + closing
    head, rest = inner[0], inner[1:]
    if not rest:
        return text
    if head == "cond":
        return pretty_cond(rest, column)
    if head in BODY_FORMS:
        return pretty_body(head, rest, column)
    indent = column + len(head) + 2
    return f"({head} " + ("\n" + " " * indent).join(pretty(item, indent) for item in rest) + ")"


def pretty_map(inner, column):
    """A map's items laid out from a column, a key and its value on a line."""
    lines, at = [], 0
    while at < len(inner):
        key = flat(inner[at])
        value = pretty(inner[at + 1], column + 2 + len(key)) if at + 1 < len(inner) else ""
        lines.append(f"{key} {value}".rstrip())
        at += 2
    return "{" + ("\n" + " " * (column + 1)).join(lines) + "}"


def pretty_cond(rest, column):
    """A `cond`'s tests and values laid out from a column, a test and its value on a line."""
    pairs = [rest[at:at + 2] for at in range(0, len(rest), 2)]
    indent = column + len("cond") + 2
    lines = [" ".join(pretty(item, indent) for item in pair) for pair in pairs]
    return "(cond " + ("\n" + " " * indent).join(lines) + ")"


def pretty_body(head, rest, column):
    """A form with a body (BODY_FORMS) laid out from a column: its first argument beside it, the body two spaces in."""
    indent = column + 2
    first = pretty(rest[0], column + len(head) + 2)
    return f"({head} {first}" + "".join("\n" + " " * indent + pretty(item, indent) for item in rest[1:]) + ")"


def laid_out(text, column):
    """A form's text laid out from a column: as it is when it fits, or when it doesn't parse."""
    if "\n" in text or column + len(text) <= WIDTH:
        return text
    try:
        return pretty(parse_form(text), column)
    except (IndexError, KeyError):
        return text


def fill(text, fills):
    """Puts each marker's text where it is, indenting its later lines under the marker's column."""
    pattern = re.compile(r'"@@m\d+@@x*!"|@@m\d+@@x*')
    while True:
        found = pattern.search(text)
        if not found:
            return text
        mark = found.group(0).strip('"!')
        filling = fills.get(mark, mark.strip("@x"))
        column = found.start() - (text.rfind("\n", 0, found.start()) + 1)
        if "\n" in filling:  # its lines are indented from its first one
            filling = filling.replace("\n", "\n" + " " * column)
        else:  # laid out where it stands
            filling = laid_out(filling, column)
        text = text[:found.start()] + filling + text[found.end():]


def options_text(writer, options):
    """`:key value` pairs, one a line when they don't fit on one."""
    pairs = []
    for key, value in options.items():
        name = key if re.fullmatch(r"[A-Za-z_$@][\w.$@-]*", key) else json.dumps(key)
        text = writer.text_of(writer.value(value, key))
        pairs.append(f":{name} " + text.replace("\n", "\n" + " " * (len(name) + 2)))
    one = " ".join(pairs)
    return one if "\n" not in one and len(one) < 100 else "\n".join(pairs)


def literal_code(draft, value):
    """A value as code that gives it: text quoted, a list or a map quoted as data."""
    if isinstance(value, (list, dict)):
        return "'" + printed(draft, value)
    return json.dumps(value, ensure_ascii=False)


def definition(head, name, rest, doc=None):
    """`(head name "doc" rest)`, its later lines indented two spaces."""
    lines = rest.split("\n")
    first = f"({head} {name}" + (f" {json.dumps(doc, ensure_ascii=False)}" if doc else "")
    if len(lines) == 1 and len(first) + len(rest) < 118:
        return f"{first} {rest})"
    return first + "\n" + "\n".join("  " + line for line in lines) + ")"


def member_forms(draft, writer, document):
    """The definitions of the sections written member by member, keys and settings."""
    out = []
    types = document.get("stateTypes", {})
    for section in MEMBER_FORMS:
        for name, value in document.get(section, {}).items():
            out.append(member_form(draft, writer, section, name, value, types))
    if document.get("tokens"):
        out.append(definition("deftokens", "tokens", writer.text_of(writer.value(document["tokens"])), "Tokens."))
    for chord, what in document.get("keys", {}).items():
        out.append(definition("defkey", json.dumps(chord), writer.text_of(writer.value(what))))
    for name, setting in document.get("settings", {}).items():
        out.append(setting_form(draft, writer, name, setting))
    return out


def member_form(draft, writer, section, name, value, types):
    """The definition of one member of a section of MEMBER_FORMS; `types` is the document's stateTypes."""
    head = MEMBER_FORMS[section]
    if section == "state":
        text = writer.text_of(writer.value(value))
        if name in types:
            text += " :type " + printed(draft, types[name])
        return definition(head, name, text)
    if section == "computed":
        form = writer.forms.get(value) if isinstance(value, str) and "{{" in value else None
        if form is None and isinstance(value, str) and "{{" in value:
            draft.untranslated.append(value)
        return definition(head, name, laid_out(form, 2) if form else writer.text_of(writer.value(value)))
    if section == "components":
        return component_form(writer, name, value)
    return definition(head, name, writer.text_of(writer.value(value)))


def component_form(writer, name, value):
    """A component's `defcomponent`, or a `defpart` when it has more than a note, parameters, the actions it runs and a
    node."""
    if not (isinstance(value, dict) and set(value) <= {"note", "params", "runsActions", "node"}):
        return definition("defpart", name, ":components " + writer.text_of(writer.value({name: value})))
    params = writer.text_of(writer.value(value.get("params", {})))
    if "runsActions" in value:
        params += "\n:runsActions " + writer.text_of(writer.value(value["runsActions"]))
    node = writer.text_of(writer.node(value.get("node", {}), list(value.get("params", {})), name, 1))
    body = params + "\n`" + node.replace("\n", "\n ")
    return definition("defcomponent", name, body, value.get("note") or f"The {name} component.")


def setting_form(draft, writer, name, setting):
    """A setting's `defcustom`: its default, its description, then its other options."""
    options = {key: item for key, item in setting.items() if key not in ("default", "description")}
    text = literal_code(draft, setting.get("default"))
    if setting.get("description"):
        text += " " + json.dumps(setting["description"], ensure_ascii=False)
    if options:
        text += ("\n" if len(text) > 60 else " ") + options_text(writer, options)
    return definition("defcustom", name, text)


def split_locales(draft, document, folder, locales):
    """Moves a document's languages out of its strings section, one data file a language in a folder; the files to
    include."""
    strings = document.get("strings")
    if not locales or not isinstance(strings, dict):
        return []
    named = []
    os.makedirs(os.path.join(folder, locales), exist_ok=True)
    for language in [key for key, value in strings.items() if isinstance(value, dict)]:
        target = os.path.join(folder, locales, language + ".lisp")
        with open(target, "w", encoding="utf-8", newline="\n") as file:
            file.write(printed(draft, {"strings": {language: strings.pop(language)}}) + "\n")
        named.append(f"{locales}/{language}.lisp")
    if not strings:
        document.pop("strings")
    return named


def draft_program(path, entry, cli, lines, locales=None, defaults=False):
    """The program text for a data file."""
    document = json.loads(run([cli, "value", path, "--to", "json"]))
    folder = os.path.dirname(os.path.abspath(path))
    draft = Draft(cli, lines, names_defined(folder))
    locale_files = split_locales(draft, document, folder, locales)
    fallback = take_defaults(document) if defaults else {}
    forms = translations(draft, texts_to_translate(document))
    for form in forms.values():  # a view isn't named as a name a binding reads: it would stand for it
        draft.names.update(word.split(".")[0] for word in re.findall(r"[A-Za-z_$][\w.$?-]*", form or ""))
    writer = Writer(draft, forms)
    out = member_forms(draft, writer, document)
    if fallback:
        out.insert(0, definition("defdefaults", os.path.basename(path).split(".")[0], options_text(writer, fallback),
                                 "What an app that includes this gives instead, if it gives its own."))
    screen_options = SCREEN_OPTIONS if entry else ()
    out += part_forms(writer, document, path, screen_options)
    screens = screen_forms(writer, document, screen_options)
    includes = document.get("include", [])
    includes = ([includes] if isinstance(includes, str) else includes) + locale_files
    parts = [header_of(path, document.get("note", "")), ns_form(path, includes)]
    parts += [";;; Definitions\n\n" + "\n\n".join(out)] if out else []
    parts += [";;; Views\n\n" + "\n\n".join(draft.views)] if draft.views else []
    parts += [";;; The screen\n\n" + "\n\n".join(screens)] if screens else []
    return "\n\n".join(parts) + "\n", draft.untranslated


def names_defined(folder):
    """The names the programs of a folder define (`(def... name`), which no view is named as."""
    names = set()
    for name in os.listdir(folder):
        if name.endswith(".lisp"):
            with open(os.path.join(folder, name), encoding="utf-8") as file:
                names.update(re.findall(r"^\((?:def\w*) ([^\s()]+)", file.read(), re.M))
    return names


def take_defaults(document):
    """Takes out of a document what an app including it gives instead: its tokens, its keys, its default language."""
    fallback = {}
    for section in ("tokens", "keys"):
        if section in document:
            fallback[section] = document.pop(section)
    if isinstance(document.get("strings"), dict) and "default" in document["strings"]:
        fallback["strings"] = {"default": document["strings"].pop("default")}
        if not document["strings"]:
            document.pop("strings")
    return fallback


def texts_to_translate(document):
    """Every text of a document to translate, sorted: those with `{{` (notes left out), and every repeat's list."""
    texts = set()
    texts_in({key: value for key, value in document.items() if key != "note"}, texts)
    for value in document.get("root", {}), *(document.get("components", {}).values()):
        found = []
        collect_repeats(value, found)
        texts.update(source if "{{" in source else "{{" + source + "}}" for source in found)
    return sorted(texts)


# The sections a draft writes as definitions or leaves out, and so not in its defpart
HANDLED = set(MEMBER_FORMS) | {"stateTypes", "tokens", "keys", "settings", "note", "root", "screens", "forms",
                               "$schema", "format", "version", "include"}


def part_forms(writer, document, path, screen_options):
    """The `defpart` of what a document has that no definition writes (none if it has nothing more), its overlays cut
    into views as the root is."""
    rest = {key: value for key, value in document.items() if key not in HANDLED and key not in screen_options}
    stem = os.path.basename(path).split(".")[0]
    if isinstance(rest.get("overlays"), dict):  # each overlay a node, cut into views as the root is
        rest["overlays"] = {name: writer.maybe_view(node, [], name, 1) for name, node in rest["overlays"].items()}
    if not rest:
        return []
    return [definition("defpart", stem, options_text(writer, rest), f"What {stem} adds.")]


def screen_forms(writer, document, screen_options):
    """The `defscreen`s: main from the root, with the screen's own sections as its options, then the other screens."""
    screens = []
    if "root" in document:
        options = {key: document[key] for key in screen_options if key in document}
        root = writer.text_of(writer.node(document["root"], [], "root", 0))
        option_text = options_text(writer, options) if options else ""
        screens.append(definition("defscreen", "main", (option_text + "\n" if option_text else "") + root))
    for name, screen in document.get("screens", {}).items():
        screens.append(definition("defscreen", name, writer.text_of(writer.node(screen, [], name, 0))))
    for name, form in document.get("forms", {}).items():  # the other roots: `(defform mini "note" :when ~(...) node)`
        when = [":when " + writer.text_of(writer.value(form["when"], "when"))] if "when" in form else []
        node = writer.text_of(writer.node(form["node"], [], name, 0))
        screens.append(definition("defform", name, "\n".join(when + [node]), form.get("note")))
    return screens


def header_of(path, note):
    """The draft's first comment: the file's name and the first sentence of its note, then the rest of the note."""
    header = [f";;; {os.path.basename(path)} --- {note.split('. ')[0] if note else 'a part of the app'}"]
    if ". " in note:
        header += [";;;"] + [";;; " + line for line in wrap(note.split(". ", 1)[1], 114)]
    return "\n".join(header)


def namespace_of(path):
    """The ns label of a program file (modules/shared/lisp/reference/namespaces.md): the app's name, then the folders below its
    lisp/ folder and the file's name, `examples/forge/lisp/features/debug/debug.json` as `forge.features.debug.debug`.
    Outside a lisp/ folder, the file's folder is the app's."""
    folders = os.path.abspath(path).split(os.sep)
    top = len(folders) - 2 - folders[-2::-1].index("lisp") if "lisp" in folders[:-1] else len(folders) - 1
    words = [folders[top - 1]] + folders[top + 1:-1] + [os.path.basename(path).split(".")[0]]
    return ".".join(re.sub(r"[^a-z0-9-]+", "-", kebab(word)).strip("-") or "app" for word in words)


def required_name(folder, label, include):
    """How an ns form requires an included file: a code file of the app that declares its label by that dotted name,
    any other file (data, a file outside the app's folder, a code file with no label) by its path, as the include
    did; a code file with no label is named on standard error."""
    by_path = f"[{json.dumps(include)}]"
    stem = include[:-len(".lisp")] if include.endswith(".lisp") else ""
    if not re.fullmatch(r"[a-z0-9-]+(/[a-z0-9-]+)*", stem):
        return by_path
    name = ".".join(label.split(".")[:-1] + stem.split("/"))
    try:
        with open(os.path.join(folder, include), encoding="utf-8") as file:
            text = file.read()
    except OSError:
        return by_path
    declared = re.match(r"(?:\s|;[^\n]*\n)*\(ns\s+([^\s()]+)", text)
    if declared and declared.group(1) == name:
        return name
    if not text.lstrip().startswith("{"):
        print(f"required by its path: {include} doesn't start with (ns {name})", file=sys.stderr)
    return by_path


def ns_form(path, includes):
    """The file's ns form: its label, and the files it includes as a :require, in their order."""
    label = namespace_of(path)
    if not includes:
        return f"(ns {label})"
    folder = os.path.dirname(os.path.abspath(path))
    names = [required_name(folder, label, include) for include in includes]
    return f"(ns {label}\n  (:require " + "\n            ".join(names) + "))"


def collect_repeats(value, found):
    """Every repeat's list, to translate."""
    if isinstance(value, dict):
        repeat = value.get("repeat")
        if isinstance(repeat, dict) and isinstance(repeat.get("in"), str):
            found.append(repeat["in"])
        if isinstance(repeat, dict) and isinstance(repeat.get("key"), str) and "{{" in repeat["key"]:
            found.append(repeat["key"])
        for item in value.values():
            collect_repeats(item, found)
    elif isinstance(value, list):
        for item in value:
            collect_repeats(item, found)


def wrap(text, width):
    """Lines of at most a width."""
    lines, line = [], ""
    for word in text.split():
        if line and len(line) + 1 + len(word) > width:
            lines.append(line)
            line = word
        else:
            line = f"{line} {word}" if line else word
    return lines + ([line] if line else [])


def bindings_in_place(path, cli):
    """Rewrites a file's `"{{...}}"` texts as the Lisp forms they mean, in place; the texts it can't translate."""
    with open(path, encoding="utf-8") as file:
        text = file.read()
    strings = re.compile(r'"(?:\\.|[^"\\])*"')
    found = [token for token in strings.findall(text) if "{{" in token]
    forms = translations(Draft(cli, 0, ()), sorted({json.loads(token) for token in found}))
    untranslated = []

    def replace(match):
        """A string token as the form it means, laid out where it stands, or as it is."""
        token = match.group(0)
        if "{{" not in token:
            return token
        value = json.loads(token)
        if forms.get(value) is None:
            untranslated.append(value)
            return token
        column = match.start() - (text.rfind("\n", 0, match.start()) + 1)
        return laid_out("~" + forms[value], column)

    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(strings.sub(replace, text))
    return untranslated


def parameters_in(folder):
    """The parameters of each function and command the programs of a folder define, by name."""
    found = {}
    for name in os.listdir(folder):
        if not name.endswith(".lisp"):
            continue
        with open(os.path.join(folder, name), encoding="utf-8") as file:
            text = file.read()
        for match in re.finditer(r"^\((defn|defcommand) ([^\s()]+)", text, re.M):
            params = re.search(r"\[([^\]]*)\]", text[match.end():])
            if params:
                found[match.group(2)] = params.group(1).split()
    return found


def pairs_of(text):
    """The `:key value` pairs of a map's inside, each value's text: a ~form, a word, a string or a number."""
    pairs, at = [], 0
    while at < len(text):
        key = re.match(r"\s*:([\w.$-]+)\s+", text[at:])
        if not key:
            return None
        at += key.end()
        start, depth = at, 0
        if text[at:at + 1] == '"':
            at = text.index('"', at + 1) + 1 if "\\" not in text[at:] else None
            if at is None:
                return None
        else:
            while at < len(text) and (depth > 0 or text[at] not in " \n"):
                depth += text[at] in "([{"
                depth -= text[at] in ")]}"
                at += 1
        pairs.append((key.group(1), text[start:at]))
    return pairs


def as_code(value):
    """A map's value as code: `~form` its form, a word its text, anything else as it is."""
    if value.startswith("~"):
        return value[1:]
    if re.fullmatch(r"[A-Za-z_][\w.$-]*", value) and value not in ("true", "false", "nil"):
        return json.dumps(value)
    return value


def handlers_in_place(path):
    """Rewrites a file's `{:run f :with {...}}` handlers that call a function of the program as `~(handler f ...)`,
    its arguments in the function's order; how many it rewrote."""
    params = parameters_in(os.path.dirname(os.path.abspath(path)))
    with open(path, encoding="utf-8") as file:
        text = file.read()
    count = 0

    def replace(match):
        """A handler as a `~(handler f ...)` call, or as it is when it doesn't call a function of the program."""
        nonlocal count
        name, inside = match.group(1), match.group(2) or ""
        pairs = pairs_of(inside) if inside.strip() else []
        if name not in params or pairs is None or any(key not in params[name] for key, _ in pairs):
            return match.group(0)
        given = dict(pairs)
        order = params[name]
        last = max((order.index(key) for key in given), default=-1)
        arguments = [as_code(given[key]) if key in given else "nil" for key in order[:last + 1]]
        count += 1
        return "~(handler " + " ".join([name] + arguments) + ")"

    text = re.sub(r"\{:run ([\w.-]+)(?: :with \{([^{}]*)\})?\}", replace, text)
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)
    return count


def spans(text):
    """The forms of a text with their places: (start, end, opening, children), strings and comments skipped."""
    stack, top, at = [(0, None, "", [])], None, 0
    while at < len(text):
        c = text[at]
        if c == '"':
            at += 1
            while at < len(text) and text[at] != '"':
                at += 2 if text[at] == "\\" else 1
        elif c == ";":
            while at < len(text) and text[at] != "\n":
                at += 1
            continue
        elif c in "([{":
            stack.append((at, None, c, []))
        elif c in ")]}":
            start, _, opening, children = stack.pop()
            stack[-1][3].append((start, at + 1, opening, children))
        at += 1
    return stack[0][3]


# A node with an id, as a program writes it (`(button#save ...` or `{... :id save`): the id is group 1 or 2
ID_NODE = re.compile(r"[({](?:[\w-]+#([\w-]+)|\S*\s*:id ([\w-]+))")


def split_long(path, most):
    """Cuts the long children of a file's views and components into views of their own, until each is at most `most`
    lines or has no child with an id left to cut; the views it made."""
    made = []
    for _ in range(200):
        with open(path, encoding="utf-8") as file:
            text = file.read()
        taken = set(re.findall(r"^\(def\w* ([^\s()]+)", text, re.M)) | TAKEN
        cut = find_cut(text, most)
        if cut is None:
            return made
        text, name = cut_out(text, cut, taken)
        with open(path, "w", encoding="utf-8", newline="\n") as file:
            file.write(text)
        made.append(name)
    return made


def find_cut(text, most):
    """The first view or component of a text longer than `most` lines with a child to cut out: (its head's match, its
    parameters, the span of its longest such child), or None."""
    for start, end, _, children in spans(text):
        form = text[start:end]
        head = re.match(r"\((defview|defcomponent) (\S+)", form)
        if not head or form.count("\n") + 1 <= most:
            continue
        body = [child for child in children if text[child[0] - 1] == "`" and child[2] == "("]
        if not body:
            continue
        candidates = [child for child in body[0][3] if cuttable(text, child)]
        if candidates:
            return head, view_parameters(form), max(candidates, key=lambda c: c[1] - c[0])
    return None


def view_parameters(form):
    """The parameters of a view's or a component's text: the words of its first [...], or the keys of its first {...}."""
    params = re.search(r"\[([^\]]*)\]|\{([^}]*)\}", form)
    if not params:
        return []
    if params.group(1) is not None:
        return params.group(1).split()
    return [key.lstrip(":") for key in re.findall(r":[\w-]+", params.group(2) or "")]


def cuttable(text, child):
    """Whether a child of a view's body can be a view of its own: a node with an id, of four lines or more, that isn't
    code (after a ~)."""
    start, end, opening, _ = child
    return (opening in "({" and ID_NODE.match(text[start:end]) is not None and text[start:end].count("\n") >= 3
            and "~" not in text[start - 1:start])


def unused_name(base, taken):
    """A name from `base` that isn't in `taken`: itself, else with -view, else numbered from 2."""
    name = base if base not in taken else base + "-view"
    number = 2
    while name in taken:
        name, number = f"{base}-{number}", number + 1
    return name


def cut_out(text, cut, taken):
    """A text with a cut's child replaced by a call of a new view, defined after the form the child was in, and the
    view's name, which isn't in `taken`."""
    head, names, (start, end, _, _) = cut
    child = text[start:end]
    found = ID_NODE.match(child)
    node_id = found.group(1) or found.group(2)
    name = unused_name(kebab(node_id), taken)
    column = start - (text.rfind("\n", 0, start) + 1)
    lines = child.split("\n")
    child = "\n".join([lines[0]] + [line[column:] if line[:column].strip() == "" else line for line in lines[1:]])
    used = [param for param in names if uses([child], param)]
    call = f"~({name}{''.join(' ' + param for param in used)})"
    view = (f"(defview {name} \"#{node_id}, in {head.group(2)}.\" [{' '.join(used)}]\n"
            + "\n".join(("  `" if at == 0 else "   ") + line for at, line in enumerate(child.split("\n"))) + ")")
    definition_end = next(e for s, e, _, _ in spans(text) if s <= start < e)
    return text[:start] + call + text[end:definition_end] + "\n\n" + view + text[definition_end:], name


def language_words():
    """The plain words the language runs: every list of words/ (Words.hpp, languageWordLists), and its def-forms."""
    folder = os.path.join(ROOT, "modules", "shared", "notation", "include", "affresco", "notation", "words")
    found = set()
    for name in sorted(os.listdir(folder)):
        with open(os.path.join(folder, name), encoding="utf-8") as words:
            text = words.read()
        if name == "Definitions.hpp":
            found.update(re.findall(r'\.name = "([^"]+)"', text))
            continue
        for block in re.findall(r"std::to_array<std::string_view>\(\{(.*?)\}\);", text, re.S):
            found.update(re.findall(r'"([^"]+)"', block))
    return found


def main():
    """Writes the draft; returns the exit code."""
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("file")
    parser.add_argument("--entry", action="store_true", help="the app's entry screen")
    parser.add_argument("--lines", type=int, default=15, help="a child longer than this becomes a view")
    parser.add_argument("-o", dest="out", help="write here, else to standard output")
    parser.add_argument("--locales", help="write each language of its strings to this folder, beside it, and include it")
    parser.add_argument("--defaults", action="store_true",
                        help="an add-on: its tokens, keys and default language are defaults an app replaces")
    parser.add_argument("--cli", default=os.path.join(ROOT, "build", "affrescoui_convert"))
    parser.add_argument("--bindings", action="store_true",
                        help="only rewrite the file's {{...}} texts as Lisp forms, in place (a program or a template)")
    parser.add_argument("--split", type=int, metavar="LINES",
                        help="only cut the long children of the file's views into views, until each is at most LINES")
    parser.add_argument("--handlers", action="store_true",
                        help="only rewrite the file's {:run f :with {...}} handlers as (handler f ...), in place")
    arguments = parser.parse_args()
    if arguments.split:
        made = split_long(arguments.file, arguments.split)
        print(f"{len(made)} views cut out: {' '.join(made)}", file=sys.stderr)
        return 0
    if arguments.handlers:
        print(f"{handlers_in_place(arguments.file)} handlers rewritten", file=sys.stderr)
        return 0
    if arguments.bindings:
        for value in bindings_in_place(arguments.file, arguments.cli):
            print(f"left as written: {value}", file=sys.stderr)
        return 0
    TAKEN.update(language_words())
    TAKEN.update(("main", "list", "nil?", "some?", "empty?", "every?", "str", "t", "state", "computed", "event", "it", "index"))
    text, untranslated = draft_program(arguments.file, arguments.entry, arguments.cli, arguments.lines,
                                       arguments.locales, arguments.defaults)
    if arguments.out:
        with open(arguments.out, "w", encoding="utf-8", newline="\n") as file:
            file.write(text)
    else:
        sys.stdout.write(text)
    for value in untranslated:
        print(f"left as written: {value}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
