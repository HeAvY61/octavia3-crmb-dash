"""Playing an old capture: the time, the moves, the choice of the file.

  python tests\\test_playback.py
"""
import os
import unittest
from unittest import mock

from fake_board import T0, Base, Car

import can_format as cf
import live
import playback
from follower import Follower
from page_state import clock


class PlaybackBase(Base):
    def setUp(self):
        super().setUp()
        self.now = 100.0
        patch = mock.patch.object(playback.time, "monotonic", side_effect=lambda: self.now)
        patch.start()
        self.addCleanup(patch.stop)

    def drive(self):
        """100 s: the speed grows by 1 km/h every second; a note at 50 s."""
        c = Car()
        for km in range(100):
            c.drive(1000 + km, km, 1)
            if km == 50:
                c.pc("NOTA", "halfway")
        return c

    def play(self, content, name="captura_1.log"):
        p = playback.Playback(self.write(content, name))
        self.addCleanup(p.close)
        return p

    def after(self, p, seconds):
        """The state when the page asks every half second."""
        for _ in range(round(seconds * 2)):
            self.now += 0.5
            s = p.state(10)
        return s


class Time(PlaybackBase):
    def test_values_come_at_their_time(self):
        p = self.play(self.drive().b)
        self.assertAlmostEqual(p.length, 100, delta=0.5)
        for at in (10, 30):
            s = self.after(p, at - p.at)
            self.assertAlmostEqual(s["values"]["speed"][0], at, delta=1)
            self.assertAlmostEqual(s["values"]["speed"][1], 0, delta=0.3)          # fresh, as when driving
            self.assertEqual(s["age"], 0)
        self.assertFalse(any("halfway" in x[2] for x in s["events"]))              # the future is not shown
        s = self.after(p, 25)
        self.assertTrue(any("halfway" in x[2] for x in s["events"]))

    def test_the_bar_knows_the_hour_and_the_speed_of_every_moment(self):
        s = self.play(self.drive().b).state(10)["playback"]
        self.assertEqual(clock(s["start"] + 10), clock(T0 + 11))            # the first line of the board comes after 1 s
        self.assertEqual(s["step"], 1)
        self.assertEqual(len(s["speeds"]), int(s["length"]) + 1)
        for at in (10, 50, 99):
            self.assertAlmostEqual(s["speeds"][at], at, delta=1)

    def test_a_long_drive_has_few_points_and_a_gap_has_no_speed(self):
        c = Car()
        c.drive(1000, 50, 10)
        c.t += 5000
        c.drive(1000, 80, 10)
        s = self.play(c.b).state(10)["playback"]
        self.assertLessEqual(len(s["speeds"]), playback.POINTS + 1)
        self.assertEqual((s["speeds"][0] or s["speeds"][1], s["speeds"][len(s["speeds"]) // 2], s["speeds"][-1]), (50, None, 80))

    def test_speed_and_pause(self):
        p = self.play(self.drive().b)
        p.set_speed(10)
        self.assertAlmostEqual(self.after(p, 2)["playback"]["at"], 20, delta=0.1)
        p.play(False)
        self.assertAlmostEqual(self.after(p, 60)["playback"]["at"], 20, delta=0.1)
        p.play(True)
        self.assertAlmostEqual(self.after(p, 1)["playback"]["at"], 30, delta=0.1)

    def test_it_waits_while_the_page_is_closed(self):
        p = self.play(self.drive().b)
        self.now += 3600
        self.assertLessEqual(p.state(10)["playback"]["at"], 2)

    def test_moving_gives_the_same_as_playing(self):
        path = self.drive().b
        played, moved = self.play(path), self.play(path, "captura_2.log")
        expected = self.after(played, 40)
        for at in (90, 5, 40):                                  # forward, back, forward
            moved.move_to(at)
        moved.play(False)
        found = moved.state(10)
        for key in ("values", "charts", "events", "trip", "gears", "engine", "frames"):
            self.assertEqual(found[key], expected[key], key)

    def test_the_end_is_the_whole_file_and_play_starts_again(self):
        p = self.play(self.drive().b)
        p.move_to(10 ** 6)
        s = self.after(p, 1)
        self.assertEqual((s["playback"]["at"], s["playback"]["playing"]), (s["playback"]["length"], False))
        whole = live.read_whole(p.path)
        self.assertEqual((s["frames"], s["trip"]["km"], len(s["events"])), (whole.frames, round(whole.km, 2), len(whole.events)))
        p.play(True)
        self.assertLess(self.after(p, 1)["playback"]["at"], 2)

    def test_notes_written_in_the_page_come_too(self):
        c = self.drive()
        self.write(b"2026-12-15T10:00:21.000;going uphill\n", "captura_1_note.csv")
        p = self.play(c.b)
        self.assertNotIn("uphill", str(self.after(p, 15)["events"]))
        self.assertIn("uphill", str(self.after(p, 10)["events"]))

    def test_file_from_the_card(self):
        """No lines of the PC: the time is that of the board's clock, or only counted."""
        for rtc_ok, start in ((1, clock(T0 + 1)), (0, "00:00:00")):
            lines = [x for x in self.drive().b if not x.startswith(b"#PC")]
            info = cf.marker_line(1, 1000000, "INFO", fw="V13.2", rtc="2026-12-15T10:00:01", rtc_ok=rtc_ok)
            p = self.play([lines[0], info, *lines[2:]], "CAN_%d.log" % rtc_ok)       # instead of the second marker
            self.assertAlmostEqual(p.length, 100, delta=0.5)
            self.assertEqual(clock(p.start), start)
            self.assertEqual(p.state(10)["playback"]["start"], p.start if rtc_ok else None)      # without a clock, no hour
            s = self.after(p, 10)
            self.assertEqual(s["lost"], 0)
            self.assertAlmostEqual(s["values"]["speed"][0], 10, delta=1)

    def test_nothing_to_play(self):
        for content in (b"", b"text\n", b"#PC,2026-12-15T10:00:00.000,CAPTURA,versiune=2.0;port=COM99\n"):
            with self.assertRaises(ValueError):
                playback.Playback(self.write(content, "empty.log"))


class Choice(PlaybackBase):
    def player(self):
        f = Follower(self.d)
        while f.step():
            pass
        self.addCleanup(lambda: f.f and f.f.close())
        p = playback.Player(f)
        self.addCleanup(p.close)
        return p

    def test_open_and_back_to_live(self):
        old = self.drive()
        os.utime(self.write(old.b, "captura_1.log"), (1, 1))
        q = Car()
        q.drive(800, 0, 2)
        live_path = self.write(q.b, "captura_2.log")
        p = self.player()
        self.assertEqual([name for name, *_ in p.captures()], ["captura_2.log", "captura_1.log"])
        self.assertIsNone(p.state()["playback"])
        self.assertTrue(p.command({"open": "captura_1.log"}))
        self.assertEqual(p.state()["file"], "captura_1.log")
        self.assertFalse(p.write_note("x"))                     # not in the old drive, not in the new one
        # The live capture goes on meanwhile.
        q.b = []
        q.drive(1500, 30, 2)
        self.write(q.b, "captura_2.log", "ab")
        while p.live.step():
            pass
        self.assertTrue(p.command({"close": True}))
        s = p.state()
        self.assertEqual((s["file"], s["values"]["speed"][0], s["playback"]), (os.path.basename(live_path), 30, None))
        self.assertTrue(p.write_note("x"))

    def on_the_desk(self):
        """The board without the car: it asks, nobody answers."""
        return [x for x in self.drive().b if b",R," not in x]

    def test_captures_without_the_car_are_marked(self):
        os.utime(self.write(self.drive().b, "captura_1.log"), (1, 1))
        self.write(self.on_the_desk(), "captura_2.log")
        p = self.player()
        self.assertEqual([(name, car) for name, _, car in p.captures()], [("captura_2.log", False), ("captura_1.log", True)])
        self.assertEqual(p.newest_with_car(), os.path.join(p.folder, "captura_1.log"))
        for name, car in (("captura_2.log", False), ("captura_1.log", True)):
            self.assertTrue(p.command({"open": name}))
            self.assertEqual(p.state()["playback"]["car"], car)
        # The car is connected later, in the same capture.
        self.write(self.drive().b, "captura_2.log", "ab")
        self.assertTrue(p.captures()[0][2])

    def test_only_captures_without_the_car(self):
        self.write(self.on_the_desk(), "captura_1.log")
        self.assertIsNone(self.player().newest_with_car())

    def test_only_offered_files_and_good_wishes(self):
        self.write(self.drive().b, "captura_1.log")
        self.write(b"", "captura_0.log")
        self.write(b"x", "secret.txt")
        p = self.player()
        for wrong in ({"open": "secret.txt"}, {"open": "../captura_1.log"}, {"open": os.path.join(self.d, "captura_1.log")},
                      {"open": ["captura_1.log"]}, {"open": "captura_0.log"}, {"playing": True}, {"at": 3}, {}, [], "open", None, 3):
            self.assertFalse(p.command(wrong), wrong)
        self.assertIsNone(p.playback)
        self.assertTrue(p.command({"open": "captura_1.log"}))
        for wrong in ({"open": "captura_0.log"}, {"speed": 3}, {"speed": True}, {"speed": "10"}, {"at": -1}, {"at": float("nan")},
                      {"at": float("inf")}, {"at": "5"}, {"playing": 1}, {"playing": True, "speed": 2}):
            self.assertFalse(p.command(wrong), wrong)
        self.assertEqual(p.state()["file"], "captura_1.log")     # a bad choice keeps what is on the screen
        for good in ({"speed": 30}, {"at": 12.5}, {"playing": False}):
            self.assertTrue(p.command(good), good)

    def test_a_regeneration_now_is_said_during_playback(self):
        c = self.drive()
        os.utime(self.write(c.b, "captura_1.log"), (1, 1))
        c.say(0x41, 0x8B, 0x73, 1, 0x40, 1, 0x68, 1, 0x2C)
        c.drive(1800, 60, 1)
        self.write(c.b, "captura_2.log")
        p = self.player()
        p.command({"open": "captura_1.log"})
        self.assertTrue(p.state()["playback"]["live_regen"])
        p.live.grown_at -= 60                                    # that capture stopped long ago
        self.assertFalse(p.state()["playback"]["live_regen"])


if __name__ == "__main__":
    unittest.main()
