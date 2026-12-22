import io
import json
import tempfile
import unittest
from datetime import date, datetime
from pathlib import Path
from unittest import mock

import messages
import planner
from planner import next_date, scene_header, together, weather_name


def event(day="2026-08-14", repeat="month", kind="anniversary", ahead=7, title="anniversary"):
    return {"title": title, "date": day, "repeat": repeat, "kind": kind, "ahead": ahead}


class DateTests(unittest.TestCase):
    def test_next_date(self):
        cases = [
            (event(), date(2026, 12, 14), date(2026, 12, 14)),
            (event(), date(2026, 12, 21), date(2027, 1, 14)),
            (event("2027-03-08", "year"), date(2027, 3, 9), date(2028, 3, 8)),
            (event("2024-02-29", "year"), date(2027, 1, 1), date(2027, 2, 28)),
            (event("2026-01-31", "month"), date(2026, 2, 1), date(2026, 2, 28)),
            (event("2026-01-31", "month"), date(2026, 3, 1), date(2026, 3, 31)),
            (event("2026-11-30", "month"), date(2026, 12, 31), date(2027, 1, 30)),
            (event("2027-01-02", "none"), date(2026, 12, 22), date(2027, 1, 2)),
            (event("2026-12-21", "none"), date(2026, 12, 22), None),
        ]
        for item, today, expected in cases:
            self.assertEqual(next_date(item, today), expected, (item, today))

    def test_together(self):
        start = date(2026, 8, 14)
        for day, text in ((date(2026, 9, 14), "1 month together"), (date(2026, 12, 14), "4 months together"),
                          (date(2027, 1, 14), "5 months together"), (date(2027, 8, 14), "1 year together"),
                          (date(2028, 8, 14), "2 years together"), (date(2031, 8, 14), "5 years together")):
            self.assertEqual(together(start, day), text)

    def test_weather_codes(self):
        for code, name in ((0, "clear"), (3, "clouds"), (45, "fog"), (61, "rain"), (67, "rain"), (75, "snow"),
                           (80, "rain"), (86, "snow"), (95, "storm"), (99, "storm")):
            self.assertEqual(weather_name(code), name, code)


class PlannerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.plan = planner.Planner(self.root)
        self.queue = messages.Messages(self.root / "messages")

    def test_scene_through_the_year(self):
        self.plan.add_event(event())
        self.plan.add_event(event("2027-03-08", "year", "birthday", 30, "narozeniny"))
        self.plan.add_event(event("2027-01-03", "none", "trip", 30, "Vienna"))
        for day, party, trip, note in (
            (date(2026, 12, 2), "", False, ""),
            (date(2026, 12, 14), "anniversary", False, "4 months together"),
            (date(2026, 12, 22), "christmas", True, "Vienna in 12 days"),
            (date(2027, 1, 1), "christmas", True, "Vienna in 2 days"),
            (date(2027, 1, 2), "christmas", True, "Vienna tomorrow"),
            (date(2027, 1, 3), "christmas", True, "Vienna today"),
            (date(2027, 1, 4), "christmas", False, ""),
            (date(2027, 3, 8), "birthday", False, "Happy birthday!"),
        ):
            scene = self.plan.scene(("snow", -3.4, False), datetime(day.year, day.month, day.day, 12))
            self.assertEqual((scene["party"], scene["trip"], scene["note"]), (party, trip, note), day)
        self.assertEqual(scene_header(scene).encode("latin-1").decode("utf-8"), "4;-3;1;0,0,6;Happy birthday!")
        self.assertEqual(scene_header(self.plan.scene(None, datetime(2026, 12, 2))), "0;;0;0,0,3;")

    def test_things_and_mood(self):
        self.assertEqual(self.plan.scene(None, datetime(2027, 1, 1))["things"], 0)
        self.plan.add_event(event("2026-08-31", "month", "anniversary"))
        for day, things in ((date(2026, 8, 1), 0), (date(2026, 8, 31), 0), (date(2026, 9, 29), 0),
                            (date(2026, 9, 30), 1), (date(2027, 2, 28), 6), (date(2027, 8, 31), 12), (date(2050, 1, 1), 99)):
            self.assertEqual(self.plan.scene(None, datetime(day.year, day.month, day.day))["things"], things, day)
        scene = self.plan.scene(None, datetime(2026, 10, 5), "sad")
        self.assertEqual(scene_header(scene), "0;;%d;0,1,1;" % planner.PARTIES.index("leaves"))
        self.plan.set_demo("joy")
        scene = self.plan.scene(None, datetime(2026, 10, 5), "sad")
        self.assertEqual((scene["mood"], scene["party"]), ("", "joy"))

    def test_demo_ends(self):
        with mock.patch.object(planner.time, "monotonic", return_value=1000.0):
            self.plan.set_demo("snow")
            self.assertEqual(self.plan.scene()["weather"], "snow")
        with mock.patch.object(planner.time, "monotonic", return_value=1121.0):
            self.assertEqual(self.plan.scene()["weather"], "clear")
        with self.assertRaises(ValueError):
            self.plan.set_demo("nic")

    def test_tour_has_a_new_number_and_ends(self):
        self.assertEqual(self.plan.tour_number(), 0)
        with mock.patch.object(planner.time, "monotonic", return_value=1000.0):
            for second in (5000, 5003):
                with mock.patch.object(planner.time, "time", return_value=second):
                    self.plan.set_demo("all")
                self.assertEqual(self.plan.tour_number(), second)
            self.plan.set_demo("rain")
            self.assertEqual(self.plan.tour_number(), 0)
            self.plan.set_demo("all")
            self.assertEqual(self.plan.scene()["weather"], "clear")
        with mock.patch.object(planner.time, "monotonic", return_value=1201.0):
            self.assertEqual(self.plan.tour_number(), 0)

    def test_seasons(self):
        for now, party in ((datetime(2026, 12, 9, 12), ""), (datetime(2026, 12, 24), "christmas"),
                           (datetime(2026, 12, 31, 17), "christmas"), (datetime(2026, 12, 31, 18), "fireworks"),
                           (datetime(2027, 1, 1, 0, 59), "fireworks"), (datetime(2027, 1, 1, 1), "christmas"),
                           (datetime(2027, 1, 7), ""), (datetime(2027, 2, 14, 9), "valentine"),
                           (datetime(2027, 7, 1), "fireflies"), (datetime(2027, 10, 1), "leaves")):
            self.assertEqual(planner.season(now)[0], party, now)
        self.assertEqual(planner.season(datetime(2027, 5, 1), True)[0], "rainbow")
        for name in planner.PARTIES:
            for day in range(1, 32):  # the display takes at most 63 bytes
                self.assertLess(len(planner.season(datetime(2027, 1, day))[1].encode()), 38, name)

    def test_calendar_before_season(self):
        self.plan.add_event(event("2026-12-24", "year", "birthday"))
        scene = self.plan.scene(None, datetime(2026, 12, 24, 8))
        self.assertEqual((scene["party"], scene["note"]), ("birthday", "Happy birthday!"))

    def test_rainbow_after_rain(self):
        weather = planner.Weather("1", "2")

        def fetch(code, at):
            body = json.dumps({"current": {"weather_code": code, "temperature_2m": 12.4}}).encode()
            with mock.patch.object(planner.urllib.request, "urlopen", return_value=io.BytesIO(body)), \
                    mock.patch.object(planner.time, "monotonic", return_value=at):
                weather.refresh()
                return weather.current()
        self.assertEqual(fetch(0, 100), ("clear", 12, False))
        self.assertEqual(fetch(61, 1000), ("rain", 12, False))
        self.assertEqual(fetch(1, 1900), ("clear", 12, True))
        self.assertEqual(fetch(1, 3200), ("clear", 12, False))

    def test_same_parties_everywhere(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / "firmware/include/scene_logic.h").read_text(encoding="utf-8")
        names = source.split("enum class Party : uint8_t {")[1].split("}")[0].replace(" ", "").replace("\n", "").split(",")
        self.assertEqual([n.lower() for n in names[1:]], list(planner.PARTIES[1:]))
        generator = (root / "tools/make_scene.py").read_text(encoding="utf-8")
        listed = generator.split("PARTIES = [")[1].split("]")[0]
        self.assertEqual(json.loads("[" + listed + "]"), list(planner.PARTIES))

    def test_tour_fits(self):
        path = Path(__file__).resolve().parents[1] / "tools/scene.json"
        scene = json.loads(path.read_text(encoding="utf-8"))
        self.assertLessEqual(scene["demoSceneMs"], 5000)
        self.assertGreaterEqual(planner.TOUR_SECONDS, len(scene["demo"]) * scene["demoSceneMs"] / 1000 + 25)

    def test_bad_events(self):
        for bad in (None, event("tomorrow"), event(repeat="week"), event(kind="x"), event(ahead=-1), event(ahead=True),
                    event(title=""), event(title="x" * 21), event(title="a\nb"), event(title="😀")):
            with self.assertRaises(ValueError):
                self.plan.add_event(bad)
        self.assertEqual(self.plan.listing()["events"], [])

    def add(self, start, daily, now=datetime(2026, 12, 21, 22, 0)):
        return self.plan.add_plan({"text": "Good morning", "art": "sit", "background": "morning", "minutes": 60,
                                   "start": start, "daily": daily}, self.queue, now)

    def test_plan_once(self):
        self.add("2026-12-22T06:45", False)
        self.plan.run_due(self.queue, datetime(2026, 12, 22, 6, 44, 59))
        self.assertEqual(self.queue.list(), [])
        self.plan.run_due(self.queue, datetime(2026, 12, 22, 6, 45, 3))
        self.plan.run_due(self.queue, datetime(2026, 12, 22, 6, 45, 23))
        sent = self.queue.list()
        self.assertEqual([(m["text"], m["now"], m["minutes"]) for m in sent], [("Good morning", True, 60)])
        self.assertEqual(self.plan.listing()["plans"], [])

    def test_plan_daily(self):
        self.add("2026-12-22T06:45", True)
        self.plan = planner.Planner(self.root)  # survives a restart
        self.plan.run_due(self.queue, datetime(2026, 12, 22, 6, 45))
        self.assertEqual(len(self.queue.list()), 1)
        self.assertEqual(self.plan.listing()["plans"][0]["next"], "2026-12-23T06:45:00")
        # The display was off for days: no pile of old greetings.
        self.plan.run_due(self.queue, datetime(2026, 12, 25, 12, 0))
        self.assertEqual(len(self.queue.list()), 1)
        self.plan.run_due(self.queue, datetime(2026, 12, 26, 6, 45))
        self.assertEqual(len(self.queue.list()), 2)

    def test_bad_plans(self):
        for start, daily in (("2026-12-21T21:59", False), ("x", False), (None, False), ("2026-12-22T06:45", 1)):
            with self.assertRaises(ValueError):
                self.add(start, daily)

    def test_quick_and_delete(self):
        self.plan.set_quick(["Hello", " I am here "])
        self.assertEqual(planner.Planner(self.root).listing()["quick"], ["Hello", "I am here"])
        for bad in ("x", ["a"] * 7, [""], [5]):
            with self.assertRaises(ValueError):
                self.plan.set_quick(bad)
        item = self.plan.add_event(event())
        self.plan.delete("events", item["id"])
        with self.assertRaises(planner.UnknownItem):
            self.plan.delete("events", item["id"])

    def test_corrupt_file(self):
        (self.root / "planner.json").write_text('{"events": [{}]}', encoding="utf-8")
        with self.assertRaises(ValueError):
            planner.Planner(self.root)


if __name__ == "__main__":
    unittest.main()
