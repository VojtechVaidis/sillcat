"""Queue of messages for the display, kept in messages.json and draw/<id>.bin."""
import json
import os
import tempfile
import threading
import unicodedata
from datetime import datetime, timedelta, timezone
from pathlib import Path

DRAWING_BYTES = 28_800
MAX_TEXT = 120
KEEP_SHOWN = 200
ART = ("sit", "sleep", "yawn", "walkA", "letter", "heart", "couple")  # order of "art" in tools/scene.json
BACKGROUNDS = ("hearts", "morning", "day", "evening", "night", "now")  # same for "backgrounds"
MINUTES = range(1, 1441)  # how long the display shows a message
DEFAULT_MINUTES = 60
JOY = timedelta(minutes=10)  # after the message leaves the display
LONELY = timedelta(days=2)  # without a message

CZECH = "áčďéěíňóřšťúůýžÁČĎÉĚÍŇÓŘŠŤÚŮÝŽ"
TEXT = "".join(map(chr, range(0x21, 0x7F))) + "°–…„“" + CZECH
ALLOWED = frozenset(TEXT + " \n")


class UnknownMessage(ValueError):
    pass


class AlreadyShown(ValueError):
    pass


def _now() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def _write_atomic(path: Path, data: bytes) -> None:
    fd, tmp_name = tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_name, path)
    except BaseException:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise


def clean_text(text, limit: int = MAX_TEXT, name: str = "The message") -> str:
    if not isinstance(text, str):
        raise ValueError(f"{name} must be text.")
    text = unicodedata.normalize("NFC", text).replace("\r\n", "\n").strip()
    if not 1 <= len(text) <= limit:
        raise ValueError(f"{name} must have 1 to {limit} characters.")
    for ch in text:
        if ch not in ALLOWED:
            raise ValueError(f'{name} contains an unsupported character "{ch}".')
    return text


def _is_int(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


class Messages:
    def __init__(self, root: Path):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True)
        self.draw_dir = self.root / "draw"
        self.draw_dir.mkdir(parents=True, exist_ok=True)
        self.state_path = self.root / "messages.json"
        self.lock = threading.Lock()
        self._messages = []
        self._next_id = 1
        self.troll = False  # the spider runs over the display
        self.cleared = 0  # messages up to this id are gone from the display
        if self.state_path.exists():
            try:
                raw = json.loads(self.state_path.read_text(encoding="utf-8"))
                for message in raw["messages"]:  # records from before pictures existed
                    message.setdefault("art", ART[0] if message["kind"] == "text" else None)
                    message.setdefault("now", False)
                    message.setdefault("minutes", DEFAULT_MINUTES)
                    message.setdefault("background", BACKGROUNDS[0] if message["kind"] == "text" else None)
                raw.setdefault("troll", False)
                raw.setdefault("cleared", 0)
                self._validate(raw)
                self._messages = raw["messages"]
                self._next_id = raw["next_id"]
                self.troll = raw["troll"]
                self.cleared = raw["cleared"]
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
                raise ValueError(f"Damaged messages.json: {exc}") from exc

    def _validate(self, raw) -> None:
        if not isinstance(raw, dict):
            raise ValueError("root")
        messages = raw.get("messages")
        next_id = raw.get("next_id")
        if not isinstance(messages, list):
            raise ValueError("messages")
        ids = set()
        for message in messages:
            if not isinstance(message, dict):
                raise ValueError("record")
            message_id = message.get("id")
            if not _is_int(message_id) or message_id < 1 or message_id in ids:
                raise ValueError("id")
            ids.add(message_id)
            kind = message.get("kind")
            if kind not in ("text", "draw"):
                raise ValueError("kind")
            text = message.get("text")
            if kind == "text":
                if not isinstance(text, str) or not 1 <= len(text) <= MAX_TEXT:
                    raise ValueError("text")
                if any(ch not in ALLOWED for ch in text):
                    raise ValueError("text")
            elif text is not None:
                raise ValueError("text")
            if message.get("art") not in (ART if kind == "text" else (None,)):
                raise ValueError("art")
            if message.get("background") not in (BACKGROUNDS if kind == "text" else (None,)):
                raise ValueError("background")
            if not _is_int(message.get("minutes")) or message["minutes"] not in MINUTES:
                raise ValueError("minutes")
            if not isinstance(message.get("now"), bool):
                raise ValueError("now")
            if not isinstance(message.get("sender"), str):
                raise ValueError("sender")
            if not isinstance(message.get("created"), str):
                raise ValueError("created")
            if "shown" not in message:
                raise ValueError("shown")
            shown = message["shown"]
            if shown is not None and not isinstance(shown, str):
                raise ValueError("shown")
        if not isinstance(raw.get("troll"), bool):
            raise ValueError("troll")
        if not _is_int(raw.get("cleared")) or raw["cleared"] < 0:
            raise ValueError("cleared")
        if not _is_int(next_id) or next_id < 1:
            raise ValueError("next_id")
        if ids and next_id <= max(ids):
            raise ValueError("next_id")

    def _draw_path(self, message_id: int) -> Path:
        return self.draw_dir / f"{message_id}.bin"

    def _save(self, messages: list, next_id: int) -> None:
        payload = {"messages": messages, "next_id": next_id, "troll": self.troll, "cleared": self.cleared}
        _write_atomic(
            self.state_path,
            json.dumps(payload, ensure_ascii=False).encode("utf-8"),
        )

    def _trim(self, messages: list):
        shown = [i for i, message in enumerate(messages) if message["shown"] is not None]
        excess = len(shown) - KEEP_SHOWN
        if excess <= 0:
            return messages, []
        dropped_indices = set(shown[:excess])
        kept = [m for i, m in enumerate(messages) if i not in dropped_indices]
        dropped = [m for i, m in enumerate(messages) if i in dropped_indices]
        return kept, dropped

    def _commit(self, messages: list, next_id: int, dropped) -> None:
        self._save(messages, next_id)
        self._messages = messages
        self._next_id = next_id
        for message in dropped:
            if message["kind"] == "draw":
                try:
                    self._draw_path(message["id"]).unlink()
                except OSError:
                    pass

    def _find(self, message_id):
        if not _is_int(message_id):
            return None
        return next((m for m in self._messages if m["id"] == message_id), None)

    def _set_shown(self, message_id: int) -> bool:
        if not _is_int(message_id):
            return False
        messages = []
        changed = False
        for message in self._messages:
            if not changed and message["id"] == message_id and message["shown"] is None:
                updated = dict(message)
                updated["shown"] = _now()
                messages.append(updated)
                changed = True
            else:
                messages.append(message)
        if not changed:
            return False
        messages, dropped = self._trim(messages)
        self._commit(messages, self._next_id, dropped)
        return True

    @staticmethod
    def _check_minutes(minutes) -> None:
        if not _is_int(minutes) or minutes not in MINUTES:
            raise ValueError("Invalid display time.")

    @classmethod
    def check_text(cls, text, art, background, minutes):
        cls._check_minutes(minutes)
        if background not in BACKGROUNDS:
            raise ValueError("Unknown background.")
        if art not in ART:
            raise ValueError("Unknown picture.")
        return clean_text(text), art, background, minutes

    def add_text(self, text: str, art: str = ART[0], now: bool = False,
                 background: str = BACKGROUNDS[0], minutes: int = DEFAULT_MINUTES) -> dict:
        text, art, background, minutes = self.check_text(text, art, background, minutes)
        with self.lock:
            message_id = self._next_id
            message = {
                "id": message_id,
                "kind": "text",
                "text": text,
                "art": art,
                "background": background,
                "now": now,
                "minutes": minutes,
                "sender": "me",
                "created": _now(),
                "shown": None,
            }
            self._commit(self._messages + [message], message_id + 1, [])
            return dict(message)

    def add_drawing(self, data: bytes, now: bool = False, minutes: int = DEFAULT_MINUTES) -> dict:
        self._check_minutes(minutes)
        if not isinstance(data, (bytes, bytearray)):
            raise ValueError("Invalid drawing.")
        data = bytes(data)
        if len(data) != DRAWING_BYTES:
            raise ValueError(f"The drawing must have exactly {DRAWING_BYTES} bytes.")
        with self.lock:
            message_id = self._next_id
            path = self._draw_path(message_id)
            _write_atomic(path, data)
            message = {
                "id": message_id,
                "kind": "draw",
                "text": None,
                "art": None,
                "background": None,
                "now": now,
                "minutes": minutes,
                "sender": "me",
                "created": _now(),
                "shown": None,
            }
            try:
                self._commit(self._messages + [message], message_id + 1, [])
            except BaseException:
                try:
                    path.unlink()
                except OSError:
                    pass
                raise
            return dict(message)

    def drawing(self, message_id: int) -> bytes:
        with self.lock:
            message = self._find(message_id)
            if message is None or message["kind"] != "draw":
                raise UnknownMessage("The drawing does not exist.")
            try:
                return self._draw_path(message_id).read_bytes()
            except FileNotFoundError as exc:
                raise UnknownMessage("The drawing does not exist.") from exc

    def delete(self, message_id: int) -> None:
        with self.lock:
            message = self._find(message_id)
            if message is None:
                raise UnknownMessage("The message does not exist.")
            if message["shown"] is not None:
                raise AlreadyShown("A shown message cannot be deleted.")
            messages = [m for m in self._messages if m["id"] != message_id]
            self._commit(messages, self._next_id, [])
            if message["kind"] == "draw":
                try:
                    self._draw_path(message_id).unlink()
                except OSError:
                    pass

    def set_troll(self, on: bool) -> None:
        with self.lock:
            before, self.troll = self.troll, on
            try:
                self._save(self._messages, self._next_id)
            except BaseException:
                self.troll = before
                raise

    def clear(self) -> None:
        """Back to the clock: ends the message on the display, drops the waiting ones and the spider."""
        with self.lock:
            before = self.troll, self.cleared
            self.troll, self.cleared = False, self._next_id - 1
            try:
                self._commit([m for m in self._messages if m["shown"] is not None], self._next_id,
                             [m for m in self._messages if m["shown"] is None])
            except BaseException:
                self.troll, self.cleared = before
                raise

    def next(self, night: bool = False):
        """The oldest waiting message; at night only one that may be shown at once."""
        with self.lock:
            while True:
                message = next((m for m in self._messages
                                if m["shown"] is None and (m["now"] or not night)), None)
                if message is None:
                    return None
                if message["kind"] == "text":
                    return dict(message), message["text"].encode("utf-8")
                try:
                    body = self._draw_path(message["id"]).read_bytes()
                except FileNotFoundError:
                    self._set_shown(message["id"])
                    continue
                return dict(message), body

    def shown(self, message_id: int) -> None:
        with self.lock:
            self._set_shown(message_id)

    def mood(self, now: datetime = None) -> str:
        """How the cat feels: happy after a message, sad when none came for a long time."""
        with self.lock:
            last = max((m for m in self._messages if m["shown"]), key=lambda m: m["shown"], default=None)
        if last is None:
            return ""
        age = (now or datetime.now(timezone.utc)) - datetime.fromisoformat(last["shown"])
        if age < timedelta(minutes=last["minutes"]) + JOY:
            return "happy"
        return "sad" if age >= LONELY else ""

    def list(self) -> list:
        with self.lock:
            messages, dropped = self._trim(self._messages)
            if dropped:
                self._commit(messages, self._next_id, dropped)
            return [dict(m) for m in reversed(self._messages)]
