"""Finds the texts of the application in its code, for the tests of the two languages."""
import ast
import glob
import json
import os
import re
from html.parser import HTMLParser

import app_info

NOT_TRANSLATED = {"Octavia3 PC"}
JS_STRING = r'"((?:[^"\\\n]|\\.)*)"'


def romanian_pairs():
    """The pairs as written, so that a text written twice is seen."""
    with open(os.path.join(app_info.WEB_DIR, "lang", "ro.json"), encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=list)


def _strings(node):
    return {x.value for x in ast.walk(node) if isinstance(x, ast.Constant) and isinstance(x.value, str)}


def python_texts():
    """(texts given directly to tr() and Text(), all the strings of the code)"""
    asked, every = set(), set()
    for path in glob.glob(os.path.join(app_info.APP_DIR, "*.py")):
        with open(path, encoding="utf-8") as f:
            tree = ast.parse(f.read())
        every |= _strings(tree)
        for call in ast.walk(tree):
            if isinstance(call, ast.Call) and getattr(call.func, "id", "") in ("tr", "Text") and call.args:
                first = call.args[0]
                if isinstance(first, ast.IfExp):
                    asked |= _strings(first.body) | _strings(first.orelse)
                elif isinstance(first, ast.Constant):
                    asked.add(first.value)
    return asked, every


def page_texts():
    """The same for the page: JavaScript and HTML."""
    asked, every = set(), set()
    for path in glob.glob(os.path.join(app_info.WEB_DIR, "js", "*.js")):
        with open(path, encoding="utf-8") as f:
            code = f.read()
        every |= set(re.findall(JS_STRING, code))
        asked |= set(re.findall(r"\btr\(" + JS_STRING, code))

    class Reader(HTMLParser):
        def handle_data(self, data):
            if data.strip():
                asked.add(data.strip())

        def handle_starttag(self, tag, attributes):
            asked.update(v for k, v in attributes if k in ("placeholder", "aria-label", "title"))
            every.update(v for k, v in attributes if k == "value")

    with open(os.path.join(app_info.WEB_DIR, "index.html"), encoding="utf-8") as f:
        Reader().feed(f.read())
    return asked - NOT_TRANSLATED, every | asked
