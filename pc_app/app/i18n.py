"""The language of the application: Romanian or English.

The code has the English text; web/lang/ro.json has the Romanian one, for the page as well.
The choice is kept in settings.json, next to PORNESTE.bat.
"""
import json
import os
import sys

from app_info import ROOT_DIR, WEB_DIR

LANGUAGES = ("ro", "en")
SETTINGS = os.path.join(ROOT_DIR, "settings.json")

with open(os.path.join(WEB_DIR, "lang", "ro.json"), encoding="utf-8") as _f:
    ROMANIAN = json.load(_f)

_language = "ro"


def language():
    return _language


def set_language(code):
    """For this process only."""
    global _language
    if code not in LANGUAGES:
        raise ValueError("unknown language: %r" % code)
    _language = code


def load_language():
    """The saved choice; Romanian when there is none or the file is broken."""
    try:
        with open(SETTINGS, encoding="utf-8") as f:
            set_language(json.load(f)["language"])
    except (OSError, ValueError, KeyError, TypeError):
        set_language("ro")


def save_language(code):
    set_language(code)
    with open(SETTINGS, "w", encoding="utf-8") as f:
        json.dump({"language": code}, f)


def tr(text, /, **values):
    """The text in the current language, with {name} replaced."""
    if _language == "ro":
        text = ROMANIAN.get(text, text)
    return text.format(**values) if values else text


def number(value, decimals=0):
    """A number for the screen: decimal comma in Romanian, point in English."""
    text = "%.*f" % (decimals, value)
    return text.replace(".", ",") if _language == "ro" else text


class Text:
    """A text kept for later and translated when it is read, because the language can change."""

    def __init__(self, text, /, **values):
        self.text, self.values = text, values

    def __str__(self):
        return tr(self.text, **self.values)


class Number:
    """A number inside a Text."""

    def __init__(self, value, decimals=0):
        self.value, self.decimals = value, decimals

    def __str__(self):
        return number(self.value, self.decimals)


# ---------------------------------------------------------- for the programs

def add_argument(parser, **more):
    parser.add_argument("--lang", choices=LANGUAGES, **more, help="language, only for this run; otherwise the one chosen in the page")


def choose(code=None):
    """The language asked for on the command line, or the saved one."""
    set_language(code) if code else load_language()


def prepare_output():
    """The window shows the Romanian letters and never stops on a character it does not know."""
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
