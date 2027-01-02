"""Writes a plain value as the Lisp data that spells it, one line long: what a test or a tool hands the engine as a
file, where it would have written JSON. Documents are written by hand, as programs (LISP.md); this is for values made by
a script. The Python standard library is enough.

    from lisp_data import lisp
    lisp({"state": {"count": 1, "names": ["a", None]}})  # {:state {:count 1 :names ["a" nil]}}
"""

import json
import re

KEYWORD = re.compile(r"^[A-Za-z][A-Za-z0-9_-]*$")  # a key that reads back as it is when written as a keyword


def lisp(value):
    """A value of JSON's kinds as Lisp data.

    :param value: the value: objects, lists, texts, numbers, booleans and None.
    :return: the text, without a line break at its end.
    """
    if isinstance(value, dict):
        return "{" + " ".join(f"{':' + key if KEYWORD.match(key) else json.dumps(key, ensure_ascii=False)} {lisp(held)}"
                              for key, held in value.items()) + "}"
    if isinstance(value, (list, tuple)):
        return "[" + " ".join(lisp(held) for held in value) + "]"
    return "nil" if value is None else json.dumps(value, ensure_ascii=False)
