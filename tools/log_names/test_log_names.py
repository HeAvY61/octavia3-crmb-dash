"""python -B test_log_names.py"""
import re
import unittest

import convert
import log_names as names

SCREEN = {"Valorile disponibile sunt in limitele din ghid": "The available values are within the limits of the guide",
          "Cenusa peste 80 g: filtru colmatat permanent, verificare in service": "Ash over 80 g: the filter is clogged for good, check in a workshop",
          "Incheiata": "Finished", "OK": "OK", "Atentie": "Attention"}


class Table(unittest.TestCase):
    def test_every_old_name_has_one_new_name(self):
        for part in (names.COLUMNS, names.WORDS, names.EVENT_TYPES, names.TEXTS):
            old = [pair[0] for pair in part]
            self.assertEqual(len(old), len(set(old)))
            for before, after in part:
                self.assertTrue(after and after.isascii(), before)

    def test_the_numbers_of_a_text_stay_where_they_were(self):
        for before, after in names.TEXTS:
            self.assertEqual(re.findall(r"%[.\d]*l?[a-z]", before), re.findall(r"%[.\d]*l?[a-z]", after), before)

    def test_columns(self):
        self.assertEqual(names.column("funingine_masurata_g_neconfirmat"), "soot_measured_g_unconfirmed")
        self.assertEqual(names.column("egt1_C"), "egt1_C")
        self.assertEqual(convert.header("data;ora;uptime_s;turatie_rpm;egt1_C;cutie"), "date;time;uptime_s;engine_rpm;egt1_C;gearbox")

    def test_texts(self):
        self.assertEqual(names.text("Sesiune: pierduta, ECU-ul cere sesiunea din nou, NRC 7F"), "Session: lost, the ECU asks for the session again, NRC 7F")
        self.assertEqual(names.text("repornire 2 din 3: ecranul s-a blocat"), "restart 2 of 3: the screen stopped")
        self.assertEqual(names.text("pornire motor; contor de la regenerare 287.4 km, funingine calculata 14.3 g, masurata 11.9 g"),
                         "engine start; counter since regeneration 287.4 km, calculated soot 14.3 g, measured 11.9 g")
        self.assertEqual(names.text("UDS: 22 14F5 -> 62 14F5 00 1A = 26 brut (1 hPa pe unitate, neconfirmat)"), "UDS: 22 14F5 -> 62 14F5 00 1A = 26 raw (1 hPa per unit, unconfirmed)")
        self.assertEqual(names.text("01 0C -> 41 0C 1F 40"), "01 0C -> 41 0C 1F 40")


class Files(unittest.TestCase):
    def test_a_row_of_values(self):
        old = "2026-12-14;10:00:09;10,0;820,00;;Critic;Cenusa peste 80 g: filtru colmatat permanent, verificare in ser;fara_identificator:cenusa_volum_l,egt3_C cere_sesiune:funingine_masurata_g;egt3_C;manuala;0,0"
        new = "2026-12-14;10:00:09;10,0;820,00;;Critical;Ash over 80 g: the filter is clogged for good, check in a workshop;no_identifier:ash_volume_l,egt3_C needs_session:soot_measured_g;egt3_C;manual;0,0"
        self.assertEqual(convert.value_line(old, SCREEN), new)

    def test_events(self):
        for old, new in (('2026-12-14;10:00:11;12,0;MASINA;"2.0 TDI CRMB, manuala (cod spus de ECU); limite din ghid"', '2026-12-14;10:00:11;12,0;CAR;"2.0 TDI CRMB, manual (code told by the ECU); limits from the guide"'),
                         ("2026-12-14;10:00:11;12,0;DPF;OK -> Atentie: Valorile disponibile sunt in limitele din ghid", "2026-12-14;10:00:11;12,0;DPF;OK -> Attention: The available values are within the limits of the guide"),
                         ('2026-12-14;10:00:11;12,0;REGEN;"Incheiata; durata 2 zile 3 h, distanta 12.4 km, funingine masurata 22.0 -> 6.1 g, maxim 612 C"', '2026-12-14;10:00:11;12,0;REGEN;"Finished; duration 2 days 3 h, distance 12.4 km, measured soot 22.0 -> 6.1 g, maximum 612 C"'),
                         ("2026-12-14;10:00:11;12,0;MOD;ECU-ul raspunde", "2026-12-14;10:00:11;12,0;MODE;the ECU answers")):
            self.assertEqual(convert.event_line(old, SCREEN), new)

    def test_texts_of_the_versions_before_v13_6(self):
        old = "2026-12-14;10:00:09;10,0;Atentie;Funinginea masurata difera cu peste 5 g de cea calculata;;egt3_C"
        self.assertEqual(convert.value_line(old, SCREEN), "2026-12-14;10:00:09;10,0;Attention;The measured soot differs by more than 5 g from the calculated one;;egt3_C")
        for old, new in (("2026-12-14;10:00:11;12,0;DPF;OK -> Atentie: Funinginea masurata difera cu peste 5 g de cea calculata", "2026-12-14;10:00:11;12,0;DPF;OK -> Attention: The measured soot differs by more than 5 g from the calculated one"),
                         ("2026-12-14;10:00:11;12,0;MOD;DEMO: ECU-ul nu raspunde de 3 s", "2026-12-14;10:00:11;12,0;MODE;DEMO: the ECU has not answered for 3 s"),
                         ("2026-12-14;10:00:11;12,0;UDS;UDS: 22 14F5 -> 62 14F5 00 1A = 26 brut, scara necunoscuta", "2026-12-14;10:00:11;12,0;UDS;UDS: 22 14F5 -> 62 14F5 00 1A = 26 raw, unknown scale")):
            self.assertEqual(convert.event_line(old, SCREEN), new)

    def test_a_whole_file_keeps_its_line_ends(self):
        old = "data;ora;uptime_s;tip;text\r\n2026-12-14;10:00:11;12,0;SESIUNE;Sesiune: deschisa\r\n"
        self.assertEqual(convert.convert(old, SCREEN), "date;time;uptime_s;type;text\r\n2026-12-14;10:00:11;12,0;SESSION;Session: opened\r\n")
        with self.assertRaises(SystemExit):
            convert.convert("date;time;uptime_s;type;text\n", SCREEN)

    def test_the_dictionary_of_the_program_is_found(self):
        screen = convert.screen_texts()
        self.assertGreater(len(screen), 300)
        self.assertEqual(screen["Atentie"], "Attention")


if __name__ == "__main__":
    unittest.main()
