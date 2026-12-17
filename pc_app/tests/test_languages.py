"""Romanian and English: every text has both, and nothing of one language is left in the other.

  python tests\\test_languages.py
"""
import glob
import json
import os
import re
import unittest
from unittest import mock

from fake_board import ROOT, Base, Board, Car

import app_info
import decode
import i18n
import texts
import uds_names
from comparison import compare
from follower import Follower
from report import write_report

PLACE = r"\{\w+\}"


class Asked(dict):
    """The Romanian texts, noting what is asked for and is not there."""

    def __init__(self, known):
        super().__init__(known)
        self.missing = set()

    def get(self, key, default=None):
        if key not in self:
            self.missing.add(key)
        return super().get(key, default)


class Catalogue(Base):
    def setUp(self):
        super().setUp()
        self.pairs = texts.romanian_pairs()
        self.romanian = dict(self.pairs)

    def test_no_text_is_written_twice(self):
        self.assertEqual(len(self.pairs), len(self.romanian))

    def test_every_text_has_a_translation(self):
        asked = texts.python_texts()[0] | texts.page_texts()[0]
        names = [*uds_names.SERVICES.values(), *uds_names.REFUSALS.values(), *uds_names.SESSIONS.values(), *uds_names.TP20.values(),
                 *uds_names.SOURCES.values(), *(v[0] for v in uds_names.PID_VALUES.values()), *(v[0] for v in decode.VALUES.values())]
        self.assertEqual((asked | set(names)) - set(self.romanian), set())

    def test_no_translation_is_left_over(self):
        self.assertEqual(set(self.romanian) - texts.python_texts()[1] - texts.page_texts()[1], set())

    def test_same_places_in_both_languages(self):
        for english, romanian in self.pairs:
            self.assertEqual(sorted(re.findall(PLACE, english)), sorted(re.findall(PLACE, romanian)), english)
            self.assertEqual(english[:1].isspace(), romanian[:1].isspace(), english)
            self.assertEqual(english[-1:].isspace(), romanian[-1:].isspace(), english)


class Outputs(Base):
    def everything(self):
        """The texts of a report, of a comparison and of the live page, from captures with a bit of everything."""
        c = Car()
        for digits, answer in (("1003", "5003003201F4"), ("221111", "7F2231"), ("2C01F20012340102", "6C01F200"), ("22F200", "62F2000102"),
                               ("2703", "6703DEADBEEF"), ("3E00", "7E00"), ("1101", "5101")):
            for who in "RT":
                c.ask(digits, d=who)
                c.answer(answer)
        c.frame("R", 0x200, bytes.fromhex("01C00010000301"))
        c.drive(1040, 0, 30)
        c.drive(2000, 90, 80)
        for i in range(20):
            c.pc("NOTA", "angle %d" % (i % 4 * 7))
            c.say(0x62, 0x14, 0xF5, 0, i)
        c.marker("STAT", rx=200, tx=0, twai_lost=1, usb_drop=3, sd_drop=2, bus_err=1)
        a = self.write(c.b, "captura_1.log")
        b = self.write(Board().b + [b"$F,bad\n"], "b.log")
        out = "".join(self.read(page) for page in (write_report(a)[1], compare(a, b)[1]))
        f = Follower(self.d, a)
        while f.step():
            pass
        f.f.close()
        s = f.state()
        return out + json.dumps([s["names"], s["events"], s["engine"], s["comparisons"]])

    def test_romanian_asks_for_nothing_unknown(self):
        asked = Asked(i18n.ROMANIAN)
        with mock.patch.object(i18n, "ROMANIAN", asked):
            i18n.set_language("ro")
            self.everything()
        self.assertEqual(asked.missing, set())

    def test_neither_language_is_mixed(self):
        # Long texts without places, which cannot be there by chance.
        pairs = [(e, r) for e, r in i18n.ROMANIAN.items() if e != r and len(e) > 8 and len(r) > 8 and not re.search(PLACE, e + r)]
        pages = {}
        for language in i18n.LANGUAGES:
            i18n.set_language(language)
            pages[language] = self.everything()
        self.assertEqual([r for e, r in pairs if r in pages["en"]], [])
        self.assertEqual([e for e, r in pairs if e in pages["ro"]], [])
        self.assertGreater(sum(e in pages["en"] for e, _ in pairs), 60)
        self.assertIn("<html lang=en>", pages["en"])

    def test_numbers(self):
        self.assertEqual((i18n.number(5.75, 1), i18n.number(1040)), ("5.8", "1040"))
        i18n.set_language("ro")
        self.assertEqual(i18n.number(5.75, 1), "5,8")


class Settings(Base):
    def test_romanian_without_a_good_choice(self):
        for content in (None, b"", b"{", b"[]", b"{}", b'{"language": "de"}', b'{"language": 3}', b"\xff\xfe"):
            path = os.path.join(self.d, "settings.json") if content is None else self.write(content, "settings.json")
            with mock.patch.object(i18n, "SETTINGS", path):
                i18n.set_language("en")
                i18n.load_language()
                self.assertEqual(i18n.language(), "ro", content)

    def test_the_command_line_does_not_change_the_choice(self):
        with mock.patch.object(i18n, "SETTINGS", os.path.join(self.d, "settings.json")):
            i18n.save_language("ro")
            i18n.choose("en")
            self.assertEqual(i18n.language(), "en")
            i18n.choose()
            self.assertEqual(i18n.language(), "ro")


class Code(unittest.TestCase):
    ROMANIAN_WORDS = r"\b(captur[aăi]|placa|placii|motorul|fisier|nume|cadre|citeste|scrie|deschide|tensiune|apa|viteza|lipsa|stricat|pentru|este|sunt)\b"
    # The words of the capture format and of old notes, and the folders kept from version 1.0.
    ALLOWED = r'"captura_|"CAPTURA"|versiune=|deschis|pierdut|octeti=|cadre=|NOTA|bord|mediu|ulei|ora;nota|"ora"|"raport"|"compara"|"coreleaza"|' \
              r'"--|captura_\*|_note\.csv|PORNESTE|ANALIZEAZA|SIMULARE|CAPTURA'

    def test_the_code_is_in_english(self):
        files = [*glob.glob(os.path.join(app_info.APP_DIR, "*.py")), *glob.glob(os.path.join(app_info.WEB_DIR, "js", "*.js")),
                 *(os.path.join(app_info.WEB_DIR, n) for n in ("index.html", "style.css"))]
        self.assertGreater(len(files), 25)
        for path in files:
            with open(path, encoding="utf-8") as f:
                for n, line in enumerate(f, 1):
                    if not re.search(self.ALLOWED, line):
                        self.assertNotRegex(line.lower(), self.ROMANIAN_WORDS, "%s:%d" % (os.path.relpath(path, ROOT), n))


if __name__ == "__main__":
    unittest.main()
