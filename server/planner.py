"""Calendar, planned and quick messages, and what the window shows because of them. Kept in planner.json."""
import json
import threading
import time
import urllib.request
from calendar import monthrange
from datetime import date, datetime, timedelta
from pathlib import Path
from zoneinfo import ZoneInfo

from messages import _is_int, _write_atomic, clean_text

ZONE = ZoneInfo("Europe/Prague")
KINDS = ("trip", "birthday", "anniversary", "other")
REPEATS = ("none", "month", "year")
MAX_TITLE = 20
MAX_ITEMS = 100
QUICK_MAX = 6
DEFAULT_QUICK = ["Miluju tě", "Už jedu domů", "Dobrou noc"]
WEATHERS = ("clear", "clouds", "fog", "rain", "snow", "storm")  # order as in scene_logic.h
PARTIES = ("", "birthday", "anniversary", "visit", "christmas", "fireworks", "valentine", "leaves", "fireflies",
           "rainbow", "bird", "yarn", "star", "tail", "lick", "stretch", "catch", "scare", "snowman", "picnic")  # same
DEMO_SECONDS = 120
TOUR = "all"  # the display itself goes through all scenes, see "demo" in scene.json
TOUR_SECONDS = 185  # one pass and the time before the display asks
# What can be tried on the display without waiting for the weather or the date.
DEMOS = {
    "rain": {"weather": "rain", "temp": 12},
    "snow": {"weather": "snow", "temp": -4},
    "storm": {"weather": "storm", "temp": 19},
    "fog": {"weather": "fog", "temp": 5},
    "clouds": {"weather": "clouds", "temp": 9},
    "clear": {"weather": "clear", "temp": 23},
    "trip": {"trip": True, "note": "Za 12 dní Vídeň"},
    "birthday": {"party": "birthday", "note": "Všechno nejlepší!"},
    "anniversary": {"party": "anniversary", "note": "2 roky spolu"},
    "visit": {"party": "visit"},
    "christmas": {"party": "christmas", "weather": "snow", "temp": -2, "note": "Veselé Vánoce"},
    "fireworks": {"party": "fireworks", "weather": "clear", "note": "Šťastný nový rok"},
    "valentine": {"party": "valentine", "weather": "clear", "note": "Šťastného Valentýna"},
    "leaves": {"party": "leaves", "weather": "clouds", "temp": 12},
    "fireflies": {"party": "fireflies", "weather": "clear", "temp": 19},
    "rainbow": {"party": "rainbow", "weather": "clear", "temp": 17},
    "star": {"party": "star", "weather": "clear"},
    "bird": {"party": "bird", "weather": "clear"},
    "yarn": {"party": "yarn"},
    "tail": {"party": "tail"},
    "lick": {"party": "lick"},
    "stretch": {"party": "stretch"},
    "catch": {"party": "catch", "weather": "snow", "temp": -3},
    "scare": {"party": "scare", "weather": "storm", "temp": 16},
    "snowman": {"party": "snowman", "weather": "snow", "temp": -5},
    "picnic": {"party": "picnic", "weather": "clear", "temp": 24},
}


class UnknownItem(ValueError):
    pass


def _month_day(year: int, month: int, day: int) -> date:
    return date(year, month, min(day, monthrange(year, month)[1]))


def next_date(event: dict, today: date):
    """The first day of the event that is not over, None when there is none."""
    start = date.fromisoformat(event["date"])
    if start >= today or event["repeat"] == "none":
        return start if start >= today else None
    if event["repeat"] == "year":
        found = _month_day(today.year, start.month, start.day)
        return found if found >= today else _month_day(today.year + 1, start.month, start.day)
    found = _month_day(today.year, today.month, start.day)
    if found >= today:
        return found
    return _month_day(today.year + today.month // 12, today.month % 12 + 1, start.day)


def _plural(count: int, one: str, few: str, many: str) -> str:
    return f"{count} {one if count == 1 else few if 2 <= count <= 4 else many}"


def together(start: date, day: date) -> str:
    months = (day.year - start.year) * 12 + day.month - start.month
    if months <= 0:
        return "Spolu"
    if months % 12 == 0:
        return _plural(months // 12, "rok", "roky", "let") + " spolu"
    return _plural(months, "měsíc", "měsíce", "měsíců") + " spolu"


def _title(value) -> str:
    title = clean_text(value, MAX_TITLE, "Název")
    if "\n" in title:
        raise ValueError("Název musí být na jednom řádku.")
    return title


def _event(raw) -> dict:
    if not isinstance(raw, dict):
        raise ValueError("Neplatná událost.")
    try:
        day = date.fromisoformat(raw.get("date"))
    except (TypeError, ValueError):
        raise ValueError("Neplatné datum.") from None
    if raw.get("repeat") not in REPEATS or raw.get("kind") not in KINDS:
        raise ValueError("Neplatná událost.")
    ahead = raw.get("ahead")
    if not _is_int(ahead) or not 0 <= ahead <= 366:
        raise ValueError("Neplatný počet dní odpočtu.")
    return {"title": _title(raw.get("title")), "date": day.isoformat(), "repeat": raw["repeat"],
            "kind": raw["kind"], "ahead": ahead}


def season(now: datetime, rainbow: bool = False) -> tuple:
    """(party, note) of this day of the year, the calendar has priority."""
    day = (now.month, now.day)
    if day == (12, 31) and now.hour >= 18 or day == (1, 1) and now.hour < 1:
        return "fireworks", "Šťastný nový rok" if day == (1, 1) else ""
    if day >= (12, 10) or day <= (1, 6):
        note = "Veselé Vánoce" if (12, 24) <= day <= (12, 26) else "Šťastný nový rok" if day == (1, 1) else ""
        return "christmas", note
    if day == (2, 14):
        return "valentine", "Šťastného Valentýna"
    if rainbow:
        return "rainbow", ""
    if (6, 10) <= day <= (8, 10):
        return "fireflies", ""
    if (9, 20) <= day <= (11, 20):
        return "leaves", ""
    return "", ""


class Planner:
    def __init__(self, root: Path):
        self.path = Path(root) / "planner.json"
        self.lock = threading.Lock()
        self.demo = None  # (values, end by the monotonic clock)
        self.tour = None  # (number, end by the monotonic clock)
        self.data = {"events": [], "plans": [], "quick": list(DEFAULT_QUICK), "next_id": 1}
        if self.path.exists():
            try:
                raw = json.loads(self.path.read_text(encoding="utf-8"))
                for event in raw["events"]:
                    _event(event)
                for plan in raw["plans"]:
                    datetime.fromisoformat(plan["next"])
                    plan["id"], plan["text"], plan["art"], plan["background"], plan["minutes"], plan["daily"]
                if not _is_int(raw["next_id"]) or not isinstance(raw["quick"], list):
                    raise ValueError("next_id")
                self.data = raw
            except (OSError, ValueError, KeyError, TypeError) as exc:
                raise ValueError(f"Poškozený planner.json: {exc}") from exc

    def _save(self, **changes) -> None:
        data = {**self.data, **changes}
        _write_atomic(self.path, json.dumps(data, ensure_ascii=False).encode("utf-8"))
        self.data = data

    def _add(self, name: str, item: dict) -> dict:
        with self.lock:
            if len(self.data[name]) >= MAX_ITEMS:
                raise ValueError("Je toho moc, nejdřív něco smaž.")
            item = {"id": self.data["next_id"], **item}
            self._save(**{name: self.data[name] + [item], "next_id": item["id"] + 1})
            return item

    def add_event(self, raw) -> dict:
        return self._add("events", _event(raw))

    def add_plan(self, raw, messages, now: datetime = None) -> dict:
        """A message for a given time, once or every day."""
        now = now or datetime.now(ZONE)
        if not isinstance(raw, dict) or not isinstance(raw.get("daily"), bool):
            raise ValueError("Neplatný plán.")
        try:
            first = datetime.fromisoformat(raw.get("start"))
        except (TypeError, ValueError):
            raise ValueError("Neplatný čas.") from None
        first = first.replace(tzinfo=None, second=0, microsecond=0)
        if first <= now.replace(tzinfo=None):
            raise ValueError("Tenhle čas už byl.")
        text, art, background, minutes = messages.check_text(
            raw.get("text"), raw.get("art"), raw.get("background"), raw.get("minutes"))
        return self._add("plans", {"text": text, "art": art, "background": background, "minutes": minutes,
                                   "daily": raw["daily"], "next": first.isoformat()})

    def delete(self, name: str, item_id: int) -> None:
        with self.lock:
            kept = [i for i in self.data[name] if i["id"] != item_id]
            if len(kept) == len(self.data[name]):
                raise UnknownItem("Už neexistuje.")
            self._save(**{name: kept})

    def set_quick(self, raw) -> None:
        if not isinstance(raw, list) or len(raw) > QUICK_MAX:
            raise ValueError(f"Rychlých vzkazů může být nejvýš {QUICK_MAX}.")
        texts = [clean_text(t) for t in raw]
        with self.lock:
            self._save(quick=texts)

    def run_due(self, messages, now: datetime = None) -> None:
        """Puts the planned messages whose time has come to the queue."""
        now = (now or datetime.now(ZONE)).replace(tzinfo=None)
        with self.lock:
            due = [p for p in self.data["plans"] if datetime.fromisoformat(p["next"]) <= now]
            if not due:
                return
            plans = []
            for plan in self.data["plans"]:
                if plan not in due:
                    plans.append(plan)
                elif plan["daily"]:
                    following = datetime.fromisoformat(plan["next"])
                    while following <= now:
                        following += timedelta(days=1)
                    plans.append({**plan, "next": following.isoformat()})
            # Saved first: after a failure a message is lost rather than sent again and again.
            self._save(plans=plans)
            for plan in due:
                late = now - datetime.fromisoformat(plan["next"])
                if plan["daily"] and late > timedelta(minutes=plan["minutes"]):
                    continue  # the display was off, yesterday's morning greeting makes no sense
                messages.add_text(plan["text"], plan["art"], True, plan["background"], plan["minutes"])

    def set_demo(self, name: str) -> None:
        if name not in ("off", TOUR) and name not in DEMOS:
            raise ValueError("Neznámá ukázka.")
        self.tour = None
        if name == TOUR:
            self.demo = None
            self.tour = (int(time.time()), time.monotonic() + TOUR_SECONDS)
            return
        self.demo = None if name == "off" else (DEMOS[name], time.monotonic() + DEMO_SECONDS)

    def tour_number(self) -> int:
        """Another number starts another pass, 0 stops it."""
        tour = self.tour
        return tour[0] if tour and time.monotonic() < tour[1] else 0

    def scene(self, weather=None, now: datetime = None) -> dict:
        """weather is (name, temperature, rainbow) or None."""
        now = now or datetime.now(ZONE)
        today = now.date()
        name, temp, rainbow = weather or ("clear", None, False)
        party, note = season(now, rainbow)
        scene = {"weather": name, "temp": temp, "party": party, "trip": False, "note": note}
        coming = []
        for event in self.data["events"]:
            day = next_date(event, today)
            if day is not None and (day - today).days <= event["ahead"]:
                coming.append(((day - today).days, event["kind"] not in ("birthday", "anniversary"), event["id"], event))
        if coming:
            days, _, _, event = min(coming)
            scene["trip"] = event["kind"] == "trip"
            if days:
                when = "Zítra" if days == 1 else "Za " + _plural(days, "den", "dny", "dní")
                scene["note"] = f"{when} {event['title']}"
            elif event["kind"] == "birthday":
                scene.update(party="birthday", note="Všechno nejlepší!")
            elif event["kind"] == "anniversary":
                scene.update(party="anniversary", note=together(date.fromisoformat(event["date"]), today))
            else:
                scene["note"] = f"Dnes {event['title']}"
        demo = self.demo
        if demo and time.monotonic() < demo[1]:
            scene.update(demo[0])
        return scene

    def listing(self, today: date = None) -> dict:
        today = today or datetime.now(ZONE).date()
        events = []
        for event in self.data["events"]:
            day = next_date(event, today)
            events.append({**event, "next": day and day.isoformat(), "days": day and (day - today).days})
        events.sort(key=lambda e: (e["days"] is None, e["days"]))
        return {"events": events, "plans": sorted(self.data["plans"], key=lambda p: p["next"]),
                "quick": self.data["quick"]}


def scene_header(scene: dict) -> str:
    """weather;temperature;party;trip;note, read by scene_logic.h. Header values travel as latin-1."""
    temp = "" if scene["temp"] is None else str(round(scene["temp"]))
    text = f"{WEATHERS.index(scene['weather'])};{temp};{PARTIES.index(scene['party'])};{int(scene['trip'])};{scene['note']}"
    return text.encode("utf-8").decode("latin-1")


def weather_name(code: int) -> str:
    """WMO weather code to one of WEATHERS."""
    if code >= 95:
        return "storm"
    if 71 <= code <= 77 or code in (85, 86):
        return "snow"
    if code >= 51:
        return "rain"
    if code >= 45:
        return "fog"
    return "clouds" if code >= 2 else "clear"


class Weather:
    """Current weather from open-meteo.com, which needs no key."""
    EVERY = 15 * 60
    STALE = 2 * 3600
    RAINBOW = 20 * 60  # after the rain

    def __init__(self, latitude: str, longitude: str):
        self.url = (f"https://api.open-meteo.com/v1/forecast?latitude={latitude}&longitude={longitude}"
                    "&current=temperature_2m,weather_code")
        self.last = None  # (name, temperature, monotonic time)
        self.rainbow_until = 0.0

    def current(self):
        last = self.last
        now = time.monotonic()
        return (*last[:2], now < self.rainbow_until) if last and now - last[2] < self.STALE else None

    def refresh(self) -> None:
        with urllib.request.urlopen(self.url, timeout=15) as response:
            now = json.load(response)["current"]
        name, before = weather_name(int(now["weather_code"])), self.last and self.last[0]
        if name in ("clear", "clouds") and before in ("rain", "storm"):
            self.rainbow_until = time.monotonic() + self.RAINBOW
        elif name not in ("clear", "clouds"):
            self.rainbow_until = 0.0
        self.last = (name, round(float(now["temperature_2m"])), time.monotonic())

    def run(self, stop: threading.Event) -> None:
        while not stop.is_set():
            try:
                self.refresh()
                wait = self.EVERY
            except (OSError, ValueError, KeyError, TypeError) as exc:
                print(f"Počasí se nepodařilo načíst: {exc}", flush=True)
                wait = 120
            stop.wait(wait)
