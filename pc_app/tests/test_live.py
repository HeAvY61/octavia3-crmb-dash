"""The live model: values, events, trip, state of the engine, comparison with the car's display.

  python tests\\test_live.py
"""
import contextlib
import io
import os
import unittest

from fake_board import T0, Base, Car, in_both_languages

import analyze
import can_format as cf
import i18n
import live
import page_state
from decode import RATIOS, decode
from follower import Follower


def texts(m):
    return [str(e[2]) for e in m.events]


class Values(Base):
    def check(self, cases):
        for sid, id_, data, expected in cases:
            r = decode(sid, id_, bytes.fromhex(data))
            self.assertEqual(set(r), set(expected), hex(id_))
            for k in r:
                self.assertAlmostEqual(r[k], expected[k], 2)

    def test_formulas(self):
        self.check((
            (0x41, 0x0C, "103E", {"rpm": 1039.5}), (0x41, 0x05, "4E", {"coolant": 38}),
            (0x41, 0x42, "3958", {"volts": 14.68}), (0x62, 0x114F, "0190", {"soot": 4.0}),
            (0x62, 0x114E, "FF9C", {"soot_m": -1.0}), (0x62, 0x1156, "00005330", {"regen_km": 21.296}),
            (0x62, 0x178C, "02C0", {"ash": 70.4}), (0x62, 0x11BE, "0BA4", {"oil": 24.9}),
            (0x41, 0x78, "0D10680000FFFF0FA0", {"egt1": 380.0, "egt3": 6513.5, "egt4": 360.0}),
            (0x41, 0x8B, "7301400168012C", {"regen": 1, "near_regen": 25.098}),
            (0x41, 0x0C, "10", {}), (0x62, 0x1234, "0000", {}), (0x41, 0x8B, "00010000000000", {})))

    def test_readings_added_in_V13_3(self):
        self.check((
            (0x41, 0x4C, "80", {"throttle_c": 50.196}), (0x41, 0x11, "80", {"throttle": 50.196}), (0x41, 0x1F, "0E10", {"run_time": 3600}),
            (0x41, 0x31, "0100", {"km_since_clear": 256}), (0x41, 0x21, "0003", {"km_with_lamp": 3}), (0x41, 0x30, "07", {"warmups": 7}),
            (0x41, 0x67, "037850", {"coolant_2": 40}), (0x41, 0x67, "017850", {}), (0x41, 0x35, "80007FFF", {"lambda2_raw": 0x8000})))

    def test_long_message_and_missing_piece(self):
        c = Car()
        c.say(0x41, 0x8B, 0x73, 0, 0x40, 1, 0x68, 1, 0x2C)
        self.assertEqual(c.model().v("regen"), 0)
        c = Car()
        f = c.frames([0x41, 0x78, 0x0D, 0x10, 0x68, 0, 0, 0, 0, 0x0F, 0xA0, 0, 0, 0, 0, 0, 0])
        c.frame("R", 0x7E8, f[0])
        c.frame("R", 0x7E8, f[2])               # the second piece is missing
        self.assertIsNone(c.model().v("egt1"))

    def test_the_answer_of_another_ecu_does_not_count(self):
        c = Car()
        c.frame("R", 0x7E9, c.frames([0x41, 0x05, 0x4E])[0])
        c.frame("T", 0x7E8, c.frames([0x41, 0x05, 0x4E])[0])
        self.assertIsNone(c.model().v("coolant"))

    def test_resting_pedal_is_zero(self):
        c = Car()
        c.say(0x41, 0x49, 0x26)
        self.assertEqual(c.model().v("pedal"), 0)
        c.say(0x41, 0x49, 0xFF)
        self.assertEqual(c.model().v("pedal"), 100)


class Events(Base):
    REGEN_ON, REGEN_OFF = ((0x41, 0x8B, 0x73, on, 0x40, 1, 0x68, 1, 0x2C) for on in (1, 0))

    def regeneration(self):
        c = Car()
        c.drive(1800, 60, 2)
        c.say(0x62, 0x11, 0x4E, 0x09, 0x10)                 # measured
        c.say(0x62, 0x11, 0x4F, 0x02, 0x76)                 # calculated: it jumps when the regeneration starts
        c.say(*self.REGEN_ON)
        c.drive(1800, 60, 125)
        c.say(0x62, 0x11, 0x4E, 0x01, 0x90)
        c.say(*self.REGEN_OFF)
        return c

    def test_regeneration(self):
        t = texts(self.regeneration().model())
        self.assertEqual(sum("REGENERATION IN PROGRESS" in x for x in t), 1)
        self.assertTrue(any("after 2 min" in x and "23.2 -> 4.0 g" in x for x in t), t)
        self.assertEqual([x for x in t if "is near" in x], ["Measured soot 23.2 g: the regeneration is near"])

    def test_events_follow_the_language(self):
        m = self.regeneration().model()
        english = texts(m)
        i18n.set_language("ro")
        romanian = texts(m)
        self.assertIn("Funingine masurata 23,2 g: regenerarea este aproape", romanian)
        self.assertFalse(set(english) & set(romanian))

    def test_engine_stopped_during_regeneration(self):
        c = Car()
        c.drive(1800, 60, 1)
        c.say(*self.REGEN_ON)
        c.drive(0, 0, 1)
        t = texts(c.model())
        self.assertIn("The engine stopped during the regeneration", t)
        self.assertFalse(any("ended" in x for x in t))

    def test_engine_stopped_while_driving(self):
        for km, text in ((34, "The engine stopped while driving, at 34 km/h"), (4, "Engine stopped")):
            c = Car()
            c.drive(1300, km, 1)
            c.drive(0, km, 4)
            c.drive(900, km, 1)
            t = texts(c.model())
            self.assertIn(text, t)
            self.assertIn("Engine started, after 4 s", t)

    def test_silence_and_return(self):
        c = Car()
        c.drive(800, 0, 1)
        for _ in range(6):
            c.t += 1
            c.marker("STAT", rx=1, tx=1)
        c.drive(800, 0, 1)
        t = texts(c.model())
        self.assertEqual([sum("no longer answers" in x for x in t), sum("answers again" in x for x in t)], [1, 1])

    def test_the_recognised_car_reaches_the_page(self):
        c = Car()
        c.marker("CAR", vin="TMBZZZNEZG0000000", make="Skoda", model="Octavia_3", year="2016", engine="CRMB",
                 engine_name="2.0_TDI", gearbox="manual", proof="code+lists", limits="1")
        c.drive(800, 0, 1)
        info = page_state.page_state(c.model(), "c.log", 0, 0)["info"]
        self.assertEqual((info["car"], info["car_name"]), ("Skoda Octavia 3, 2016, 2.0 TDI CRMB, manual", "Skoda Octavia 3, 2016"))
        self.assertEqual((info["vin"], info["engine_code"], info["gearbox"]), ("TMBZZZNEZG0000000", "CRMB (2.0 TDI)", "manual"))
        self.assertFalse({"make", "model", "year", "engine", "proof", "limits"} & set(info))   # "engine" is running / off elsewhere

    def test_a_car_known_only_from_its_vin(self):
        c = Car()
        c.marker("CAR", vin="WVWZZZAUZG0000000", make="Volkswagen", model="Golf_7", year="2016", gearbox="unknown", proof="none", limits="0")
        c.marker("CAR", make="Skoda", gearbox="automatic", engine="CXXB", engine_name="1.6_TDI", gearbox_name="DSG_7_DQ200")
        info = c.model().info
        self.assertEqual((info["car_name"], info["engine_code"], info["gearbox"]), ("Skoda", "CXXB (1.6 TDI)", "DSG 7 DQ200"))
        self.assertNotIn("vin", info)             # the newest marker is the whole truth: nothing is kept from the one before

    def test_restart_of_the_board(self):
        c = Car()
        c.drive(800, 0, 3)
        q = Car(boot="0BADBEEF")
        q.b = q.b[:2] + [cf.pc_line(T0 + 60, "SYNC", "t=%X" % int(q.t * 1e6))]
        q.drive(900, 0, 1)
        c.b += q.b
        m = c.model()
        self.assertEqual(texts(m).count("The board restarted"), 1)
        self.assertEqual(m.lost, 0)
        self.assertGreater(m.now, T0 + 59)

    def test_another_tester_only_once(self):
        c = Car()
        for _ in range(5):
            c.frame("R", 0x7E0, c.frames([0x22, 0xF4, 0x0C])[0])
        self.assertEqual(sum("Another tester" in x for x in texts(c.model())), 1)

    def test_old_lines_at_the_beginning(self):
        # The board keeps lines from before the port was opened: their time is not the present one.
        c = Car()
        c.b.insert(0, cf.pc_line(T0 + 1, "PORT", "open"))
        c.drive(800, 0, 1)
        c.seq, c.t = c.seq + 5000, c.t + 200
        c.say(0x41, 0x05, 0x4E)
        c.b.append(cf.pc_line(T0 + 3, "SYNC", "t=%X" % int(c.t * 1e6)))
        c.drive(800, 0, 2)
        m = c.model()
        self.assertEqual(m.lost, 0)
        self.assertLess(m.now, T0 + 6)
        self.assertLess(max(t for t, _ in m.history["rpm"]), T0 + 6)

    def test_a_gap_in_the_middle_of_the_capture_is_counted(self):
        c = Car()
        c.b.insert(0, cf.pc_line(T0 + 1, "PORT", "open"))
        for new_port in (False, True):
            if new_port:
                c.pc("PORT", "lost: x")
                c.pc("PORT", "open")
                c.exact_sync()
                c.seq += 500                # left in the board while the port was closed: not counted
            for _ in range(4):
                c.drive(800, 0, 2)
                c.exact_sync()
            c.seq += 7                      # lost with the port open
            c.drive(800, 0, 1)
            c.exact_sync()
        m = c.model()
        self.assertEqual(m.lost, 14)
        self.assertGreater(m.now, T0 + 15)

    def test_low_voltage_while_starting_is_not_an_alarm(self):
        for seconds, expected in ((3, 0), (15, 1)):
            c = Car()
            c.drive(0, 0, 1)
            c.drive(900, 0, seconds)
            c.say(0x41, 0x42, 0x30, 0x70)
            self.assertEqual(sum("Voltage" in x for x in texts(c.model())), expected)

    def test_refusals(self):
        c = Car()
        c.say(0x7F, 0x22, 0x31)
        c.say(0x7F, 0x22, 0x78)
        self.assertEqual(c.model().refusals, {(0x22, 0x31): 1})


class Trip(Base):
    def test_gears(self):
        for gear, ratio in enumerate(RATIOS, 1):
            c = Car()
            km = 30 if gear < 3 else 90
            c.drive(ratio * km, km, 3)
            m = c.model()
            self.assertEqual(m.v("gear"), gear)
            self.assertAlmostEqual(m.gears.measured[gear][1] / m.gears.measured[gear][0] / ratio, 1, 1)

    def test_gears_of_the_automatic(self):
        """Known by the answers of its computer, 7E9; the ratios are those measured on the road."""
        for gear, ratio in enumerate((139.4, 86.98, 55.66, 38.56, 28.63, 22.86, 19.20), 1):
            c = Car()
            c.frame("R", 0x7E9, c.frames([0x41, 0x0C, 0x0B, 0xD4])[0])
            km = 30 if gear < 4 else 80
            c.drive(ratio * (km + 0.25), km, 3)
            m = c.model()
            self.assertEqual(m.v("gear"), gear)
            self.assertEqual(len(page_state._gears(m.gears)), 7)

    def test_lambda_from_the_other_probe(self):
        """01 24, from an ECU without 01 34: the 1.6 TDI."""
        c = Car()
        c.say(0x41, 0x4F, 0x20, 0, 0, 0)
        c.say(0x41, 0x24, 0x10, 0, 0x80, 0)
        self.assertAlmostEqual(c.model().v("lambda"), 2.0, 2)

    def test_no_gear(self):
        c = Car()
        c.drive(800, 0, 2)
        c.drive(1000, 100, 2)                # clutch pressed
        self.assertEqual(c.model().gears.measured, {})

    def test_distance(self):
        c = Car()
        c.drive(2000, 90, 80)
        m = c.model()
        self.assertAlmostEqual(m.km, 2.0, 1)
        self.assertAlmostEqual(m.moving_s, 80, delta=1)

    def test_consumption(self):
        c = Car()
        for _ in range(60):
            c.say(0x41, 0x0C, 0x0D, 0x00, dt=0.25)
            c.say(0x41, 0x4F, 0, 0, 0, 0, dt=0.25)
            c.say(0x41, 0x34, 0xFF, 0xFF, 0, 0, dt=0.25)      # lambda 2
            c.say(0x41, 0x10, 0x03, 0x20, dt=0.25)            # 8 g/s
        m = c.model()
        self.assertAlmostEqual(m.v("fuel_rate"), 8 / 29 * 3600 / 835, 2)
        self.assertAlmostEqual(m.litres, m.v("fuel_rate") / 60, 2)

    def test_no_injection_while_coasting(self):
        for km, expected in ((50, 0.0), (0, 8 / 29 * 3600 / 835)):      # as in src/ui/journey.h
            c = Car()
            c.drive(1800, km, 1)
            c.say(0x41, 0x49, 0x26)                                     # pedal at rest: 15 %
            c.say(0x41, 0x04, 0)
            c.say(0x41, 0x34, 0xFF, 0xFF, 0, 0)
            c.say(0x41, 0x10, 0x03, 0x20)
            self.assertAlmostEqual(c.model().v("fuel_rate"), expected, 2)


class Engine(Base):
    def result(self, c, part):
        return next((r for r in c.model().engine.summary() if r[0] == part), None)

    def test_idle(self):
        c = Car()
        for i in range(400):
            c.say(0x41, 0x0D, 0, dt=0.05)
            r = 4 * (1040 + (2 if i % 2 else -2))
            c.say(0x41, 0x0C, r >> 8, r & 255, dt=0.05)
        self.assertIn("1040 rpm, variation 2 rpm", self.result(c, "Idle")[1])

    def test_without_data_it_says_nothing(self):
        self.assertEqual(Car().model().engine.summary(), [])
        c = Car()
        c.drive(2000, 60, 5)
        self.assertIsNone(self.result(c, "Idle"))

    def test_warming_up_counts_only_from_cold(self):
        for start, expected in ((20, True), (75, False)):
            c = Car()
            for degrees in range(start, 91):
                c.drive(1000, 0, 1)
                c.say(0x41, 0x05, degrees + 40)
            self.assertEqual("80 C after" in self.result(c, "Cooling")[1], expected)

    def test_filter_against_the_air_flow(self):
        c = Car()
        for i in range(60):
            c.drive(1500, 60, 0.4)
            air = 10 + i % 30
            c.say(0x41, 0x10, air * 100 >> 8, air * 100 & 255)
            c.say(0x62, 0x14, 0xF5, 0, 5 + 2 * air)
        self.assertIn("2.00 hPa", self.result(c, "DPF filter, flow")[1])
        c.say(*Events.REGEN_ON)
        n = len(c.model().engine.dpf)
        for _ in range(10):                              # during regeneration the gases are hot: not compared
            c.drive(1500, 60, 0.4)
            c.say(0x62, 0x14, 0xF5, 0, 200)
        self.assertEqual(len(c.model().engine.dpf), n)


class InTheReport(Base):
    """What the live page shows is also in the report, in both languages."""

    def follow(self):
        f = Follower(self.d)
        while f.step():
            pass
        f.f.close()
        return f.state()

    def report(self, path):
        with contextlib.redirect_stdout(io.StringIO()):
            analyze.main(["--lang", i18n.language(), "report", path, "--no-browser", "--output", os.path.join(self.d, "r")])
        return self.read("r", i18n.tr("report.html"))

    @in_both_languages
    def test_state_of_the_engine(self):
        c = Car()
        c.drive(1040, 0, 30)
        path = self.write(c.b, "capture_1.log")
        self.assertEqual(self.follow()["engine"][0][0], i18n.tr("Idle"))
        page = self.report(path)
        self.assertIn(i18n.tr("State of the engine"), page)
        self.assertIn("<td>%s</td>" % i18n.tr("Idle"), page)

    @in_both_languages
    def test_note_written_in_the_page(self):
        c = Display.trip()
        path = self.write(c.b, "capture_1.log")
        self.write((cf.to_time(T0 + c.t - 1) + ";bord mediu 3,0\n").encode(), "capture_1_note.csv")
        self.assertEqual([x[1] for x in self.follow()["comparisons"]], [i18n.tr("average, l/100 km")])    # also after a restart of the panel
        self.assertIn(i18n.tr("average, l/100 km"), self.report(path))


class Display(Base):
    @staticmethod
    def trip(seconds=80):
        c = Car()
        for _ in range(seconds):
            c.drive(2000, 90, 0.8)
            c.say(0x41, 0x4F, 0, 0, 0, 0)
            c.say(0x41, 0x34, 0xFF, 0xFF, 0, 0)
            c.say(0x41, 0x10, 0x07, 0xD0)          # 20 g/s, lambda 2 = 2.97 l/h, 3.3 l/100 at 90 km/h
        return c

    def compare(self, *notes):
        zero, *others = notes
        c = self.trip()
        c.pc("NOTE", zero)
        for _ in range(60):
            c.drive(2000, 90, 0.8)
            c.say(0x41, 0x34, 0xFF, 0xFF, 0, 0)
            c.say(0x41, 0x10, 0x07, 0xD0)
        for note in others:
            c.pc("NOTE", note)
        return {x[1]: x for x in c.model().comparisons}

    def test_average_from_zero_and_instant(self):
        for notes in (("bord zero", "bord mediu 3,0", "Bord instant 3.6", "bord km 1,5", "bord ulei 90", "bord frumos"),
                      ("dash zero", "dash average 3.0", "Dash instant 3.6", "dash km 1.5", "dash oil 90", "dash nice")):
            r = self.compare(*notes)                    # the oil was not read: it is not compared
            self.assertEqual(sorted(r), ["average, l/100 km", "distance, km", "instant, l/100 km"])
            self.assertAlmostEqual(r["average, l/100 km"][3], 3.3, 1)
            self.assertAlmostEqual(r["instant, l/100 km"][3], 3.3, 1)
            self.assertLess(r["distance, km"][3], 2)    # only from "bord zero"

    def test_without_good_figures_it_does_not_compare(self):
        c = Car()
        c.drive(800, 0, 3)
        for note in ("bord mediu 5,8", "bord instant 7", "bord mediu", "bord mediu abc", "bord"):
            c.pc("NOTE", note)
        self.assertEqual(c.model().comparisons, [])


if __name__ == "__main__":
    unittest.main()
