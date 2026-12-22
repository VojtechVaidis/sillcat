import hashlib
import hmac
import json
import os
import re
import signal
import sys
import tempfile
import threading
import unicodedata
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

from messages import ART, BACKGROUNDS, DEFAULT_MINUTES, DRAWING_BYTES, AlreadyShown, Messages, UnknownMessage
from planner import Planner, UnknownItem, Weather, scene_header

MAX_SIZE = 1_044_464
BASE_MARKER = b"DISPLAY-BASE-1"
MAX_REQUEST_JSON = 65_536
ASSETS_DIR = Path(__file__).resolve().parent

APP_FILES = {
    "/sillcat": ("sillcat.html", "text/html; charset=utf-8"),
    "/scene.js": ("scene.js", "text/javascript; charset=utf-8"),
    "/sillcat-window.js": ("sillcat-window.js", "text/javascript; charset=utf-8"),
    "/sillcat-draw.js": ("sillcat-draw.js", "text/javascript; charset=utf-8"),
    "/icon.png": ("icon.png", "image/png"),
    "/widget": ("widget.html", "text/html; charset=utf-8"),
    "/sillcat.json": ("sillcat.json", "application/json"),
    "/sillcat.apk": ("sillcat.apk", "application/vnd.android.package-archive"),
}

APP_MANIFEST = {
    "name": "Sillcat",
    "short_name": "Sillcat",
    "start_url": "/sillcat",
    "scope": "/",
    "display": "standalone",
    "background_color": "#14121f",
    "theme_color": "#14121f",
    "lang": "en",
    "icons": [{"src": "/icon.png", "sizes": "512x512", "type": "image/png"}],
}


class NotFoundError(ValueError):
    pass


class ConfirmationRequired(ValueError):
    pass


def _now() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def clean_name(name) -> str:
    if not isinstance(name, str):
        raise ValueError("Invalid name.")
    name = name.strip()
    if not 1 <= len(name) <= 60:
        raise ValueError("The name must have 1 to 60 characters.")
    if any(unicodedata.category(ch) == "Cc" for ch in name):
        raise ValueError("The name must not contain control characters.")
    return name


def sanitize_version(value) -> str:
    if not value:
        return ""
    cleaned = "".join(ch for ch in value if unicodedata.category(ch) != "Cc")
    return cleaned[:60]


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


class Store:
    def __init__(self, root: Path):
        self.root = Path(root)
        self.root.mkdir(parents=True, exist_ok=True)
        self.files = self.root / "files"
        self.files.mkdir(parents=True, exist_ok=True)
        self.state_path = self.root / "state.json"
        self.lock = threading.Lock()
        self._versions = []
        self._deploy = None
        self._device = None
        self._next_version = 1
        self._next_deploy = 1
        if self.state_path.exists():
            try:
                raw = json.loads(self.state_path.read_text(encoding="utf-8"))
                self._versions = raw["versions"]
                self._deploy = raw["deploy"]
                self._device = raw["device"]
                self._next_version = raw["next_version"]
                self._next_deploy = raw["next_deploy"]
                self._validate()
            except (OSError, ValueError, KeyError, TypeError) as exc:
                raise ValueError(f"Damaged state.json: {exc}") from exc

    def _validate(self) -> None:
        def is_int(v):
            return isinstance(v, int) and not isinstance(v, bool)

        if not isinstance(self._versions, list):
            raise ValueError("versions")
        ids = set()
        for v in self._versions:
            if not isinstance(v, dict):
                raise ValueError("version")
            if not (is_int(v.get("id")) and isinstance(v.get("name"), str)
                    and isinstance(v.get("uploaded"), str) and is_int(v.get("size"))
                    and isinstance(v.get("md5"), str) and isinstance(v.get("has_base"), bool)):
                raise ValueError("version")
            ids.add(v["id"])
        if not is_int(self._next_version) or self._next_version < 1:
            raise ValueError("next_version")
        if not is_int(self._next_deploy) or self._next_deploy < 1:
            raise ValueError("next_deploy")
        if self._deploy is not None:
            if not isinstance(self._deploy, dict):
                raise ValueError("deploy")
            if not (is_int(self._deploy.get("id")) and is_int(self._deploy.get("version"))
                    and isinstance(self._deploy.get("at"), str)):
                raise ValueError("deploy")
            if self._deploy["version"] not in ids:
                raise ValueError("deploy")
        if self._device is not None:
            if not isinstance(self._device, dict):
                raise ValueError("device")
            if not (isinstance(self._device.get("version"), str)
                    and is_int(self._device.get("deploy_id"))
                    and isinstance(self._device.get("seen"), str)):
                raise ValueError("device")

    def _save(self, versions, deploy, device, next_version, next_deploy) -> None:
        payload = {
            "versions": versions,
            "deploy": deploy,
            "device": device,
            "next_version": next_version,
            "next_deploy": next_deploy,
        }
        _write_atomic(self.state_path, json.dumps(payload, ensure_ascii=False).encode("utf-8"))

    def add(self, name: str, data: bytes) -> dict:
        name = clean_name(name)
        if not isinstance(data, (bytes, bytearray)):
            raise ValueError("Invalid firmware data.")
        data = bytes(data)
        if len(data) == 0:
            raise ValueError("The firmware is empty.")
        if len(data) > MAX_SIZE:
            raise ValueError("The firmware is too large.")
        if data[0] != 0xE9:
            raise ValueError("The firmware does not start correctly.")
        md5 = hashlib.md5(data).hexdigest()
        with self.lock:
            version_id = self._next_version
            path = self.files / f"{version_id}.bin"
            _write_atomic(path, data)
            version = {
                "id": version_id,
                "name": name,
                "uploaded": _now(),
                "size": len(data),
                "md5": md5,
                "has_base": BASE_MARKER in data,
            }
            versions = self._versions + [version]
            try:
                self._save(versions, self._deploy, self._device, version_id + 1, self._next_deploy)
            except BaseException:
                try:
                    os.unlink(path)
                except OSError:
                    pass
                raise
            self._versions = versions
            self._next_version = version_id + 1
            return dict(version)

    def deploy(self, version_id: int, confirm: bool) -> int:
        if not isinstance(confirm, bool):
            raise ValueError("Invalid confirmation.")
        if not isinstance(version_id, int) or isinstance(version_id, bool):
            raise NotFoundError("The version does not exist.")
        with self.lock:
            version = next((v for v in self._versions if v["id"] == version_id), None)
            if version is None:
                raise NotFoundError("The version does not exist.")
            if not version["has_base"] and not confirm:
                raise ConfirmationRequired("The file does not have our base. The deployment needs a confirmation.")
            deploy_id = self._next_deploy
            new_deploy = {"id": deploy_id, "version": version_id, "at": _now()}
            self._save(self._versions, new_deploy, self._device, self._next_version, deploy_id + 1)
            self._deploy = new_deploy
            self._next_deploy = deploy_id + 1
            return deploy_id

    def seen(self, version: str, deploy_id: int) -> None:
        if not isinstance(version, str):
            raise ValueError("Invalid version.")
        if not isinstance(deploy_id, int) or isinstance(deploy_id, bool) or deploy_id < 0:
            raise ValueError("Invalid deployment number.")
        with self.lock:
            device = {"version": version, "deploy_id": deploy_id, "seen": _now()}
            self._save(self._versions, self._deploy, device, self._next_version, self._next_deploy)
            self._device = device

    def state(self) -> dict:
        with self.lock:
            return {
                "versions": [dict(v) for v in reversed(self._versions)],
                "deploy": dict(self._deploy) if self._deploy is not None else None,
                "device": dict(self._device) if self._device is not None else None,
            }

    def current(self):
        with self.lock:
            if self._deploy is None:
                return None
            version = next((dict(v) for v in self._versions if v["id"] == self._deploy["version"]), None)
            if version is None:
                raise ValueError("Damaged state: the deployed version does not exist.")
            return self._deploy["id"], version, self.files / f"{version['id']}.bin"


class _DisplayState:
    def __init__(self):
        self.lock = threading.Lock()
        self.last_fetch = None
        self.stats = ""

    def fetched(self, stats: str) -> None:
        with self.lock:
            self.last_fetch = _now()
            self.stats = stats

    def snapshot(self):
        with self.lock:
            return self.last_fetch, self.stats


def _parse_id(segment: str):
    if segment.isascii() and segment.isdigit() and len(segment) <= 10:
        return int(segment)
    return None


class _BaseHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def setup(self):
        super().setup()
        self.request.settimeout(30)

    def log_message(self, fmt, *args):
        pass

    def handle_one_request(self):
        try:
            super().handle_one_request()
        except OSError:
            self.close_connection = True

    def _write(self, body: bytes):
        try:
            self.wfile.write(body)
        except OSError:
            self.close_connection = True


class _PrivateHandler(_BaseHandler):
    store: Store
    messages: Messages
    planner: Planner
    weather: Weather
    display: _DisplayState

    def _error(self, status: int, message: str):
        self._send_json(status, {"error": message}, close=True)

    def _send_json(self, status: int, obj, close: bool = False, no_store: bool = False):
        body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        if no_store:
            self.send_header("Cache-Control", "no-store")
        if close:
            self.send_header("Connection", "close")
            self.close_connection = True
        self.end_headers()
        self._write(body)

    def _send_bytes(self, status: int, body: bytes, content_type: str, cache=None):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        if cache is not None:
            self.send_header("Cache-Control", cache)
        self.end_headers()
        self._write(body)

    def _message_error(self, exc) -> None:
        if isinstance(exc, AlreadyShown):
            self._error(409, str(exc))
        elif isinstance(exc, (UnknownMessage, UnknownItem)):
            self._error(404, str(exc))
        elif isinstance(exc, ValueError):
            self._error(400, str(exc))
        elif isinstance(exc, OSError):
            self._error(500, "Saving failed.")
        else:
            raise exc

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == "/":
            index = Path(__file__).resolve().with_name("index.html")
            try:
                body = index.read_bytes()
            except OSError:
                self._error(404, "Not found.")
                return
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self._write(body)
        elif path == "/api/state":
            try:
                state = self.store.state()
            except OSError:
                self._error(500, "Saving failed.")
                return
            self._send_json(200, state, no_store=True)
        elif path == "/api/messages":
            self._list_messages()
        elif path.startswith("/api/drawing/"):
            self._get_drawing(path[len("/api/drawing/"):])
        elif path == "/manifest.webmanifest":
            body = json.dumps(APP_MANIFEST, ensure_ascii=False).encode("utf-8")
            self._send_bytes(200, body, "application/manifest+json; charset=utf-8", cache="no-cache")
        elif path in APP_FILES:
            name, content_type = APP_FILES[path]
            try:
                body = (ASSETS_DIR / name).read_bytes()
            except OSError:
                self._error(404, "Not found.")
                return
            self._send_bytes(200, body, content_type, cache="no-cache")
        else:
            self._error(404, "Not found.")

    def _list_messages(self):
        try:
            items = self.messages.list()
            device = self.store.state()["device"]
        except (ValueError, OSError) as exc:
            self._message_error(exc)
            return
        last_fetch, stats = self.display.snapshot()
        seen = [t for t in (last_fetch, device["seen"] if device else None) if t]
        device_seen = max(seen) if seen else None
        self._send_json(
            200,
            {"messages": items, "device_seen": device_seen, "stats": stats, "troll": self.messages.troll, "cleared": self.messages.cleared,
             "scene": self.planner.scene(self.weather and self.weather.current(), mood=self.messages.mood()), **self.planner.listing()},
            no_store=True,
        )

    def _get_drawing(self, segment: str):
        message_id = _parse_id(segment)
        if message_id is None:
            self._error(404, "Not found.")
            return
        try:
            data = self.messages.drawing(message_id)
        except (AlreadyShown, UnknownMessage, ValueError, OSError) as exc:
            self._message_error(exc)
            return
        self._send_bytes(200, data, "application/octet-stream")

    def _read_json(self):
        """The JSON body, or None after an error was sent."""
        if self.headers.get("Transfer-Encoding") is not None:
            self._error(411, "Content length is required.")
            return None
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            self._error(400, "The request body is missing.")
            return None
        try:
            length = int(raw_length)
        except ValueError:
            self._error(400, "Invalid content length.")
            return None
        if length < 0 or length > MAX_REQUEST_JSON:
            self._error(400, "Invalid content length.")
            return None
        try:
            body = self.rfile.read(length)
        except OSError:
            self._error(400, "The transfer was interrupted.")
            return None
        if len(body) != length:
            self._error(400, "The transfer was interrupted.")
            return None
        try:
            payload = json.loads(body.decode("utf-8"))
        except (UnicodeDecodeError, ValueError):
            self._error(400, "Invalid JSON.")
            return None
        if payload is None:
            self._error(400, "Invalid JSON.")
        return payload

    def _post_message(self):
        payload = self._read_json()
        if payload is None:
            return
        if not isinstance(payload, dict) or not isinstance(payload.get("text"), str):
            self._error(400, "The message text is missing.")
            return
        try:
            record = self.messages.add_text(
                payload["text"], payload.get("art", ART[0]), payload.get("now") is True,
                payload.get("background", BACKGROUNDS[0]), payload.get("minutes", DEFAULT_MINUTES),
            )
        except (AlreadyShown, UnknownMessage, ValueError, OSError) as exc:
            self._message_error(exc)
            return
        self._send_json(201, record)

    def _clear(self) -> None:
        self.messages.clear()
        self.planner.set_demo("off")

    def _planner(self, action) -> None:
        try:
            result = action()
        except (ValueError, OSError) as exc:
            self._message_error(exc)
            return
        if isinstance(result, dict):
            self._send_json(201, result)
        else:
            self.send_response(204)
            self.end_headers()

    def _put_drawing(self, now: bool, minutes):
        if self.headers.get("Transfer-Encoding") is not None:
            self._error(411, "Content length is required.")
            return
        raw_length = self.headers.get("Content-Length")
        try:
            length = int(raw_length) if raw_length is not None else -1
        except ValueError:
            length = -1
        if length != DRAWING_BYTES:
            self._error(400, f"The drawing must have exactly {DRAWING_BYTES} bytes.")
            return
        try:
            data = self.rfile.read(length)
        except OSError:
            self._error(400, "The transfer was interrupted.")
            return
        if len(data) != length:
            self._error(400, "The transfer was interrupted.")
            return
        try:
            record = self.messages.add_drawing(data, now, minutes)
        except (AlreadyShown, UnknownMessage, ValueError, OSError) as exc:
            self._message_error(exc)
            return
        self._send_json(201, record)

    def do_DELETE(self):
        parsed = urlsplit(self.path)
        planned = re.fullmatch(r"/api/(events|plans)/([0-9]{1,10})", parsed.path)
        if not planned and not parsed.path.startswith("/api/messages/"):
            self._error(404, "Not found.")
            return
        if not self._check_csrf():
            return
        if planned:
            self._planner(lambda: self.planner.delete(planned[1], int(planned[2])))
            return
        message_id = _parse_id(parsed.path[len("/api/messages/"):])
        if message_id is None:
            self._error(404, "Not found.")
            return
        try:
            self.messages.delete(message_id)
        except (AlreadyShown, UnknownMessage, ValueError, OSError) as exc:
            self._message_error(exc)
            return
        self.send_response(204)
        self.end_headers()

    def _check_csrf(self) -> bool:
        if self.headers.get("X-Display") != "1":
            self._error(403, "The X-Display header is missing.")
            return False
        return True

    def do_PUT(self):
        parsed = urlsplit(self.path)
        if parsed.path == "/api/drawing":
            if not self._check_csrf():
                return
            query = parse_qs(parsed.query)
            minutes = _parse_id(query.get("minutes", [str(DEFAULT_MINUTES)])[0])
            self._put_drawing(query.get("now") == ["1"], minutes)
            return
        if parsed.path == "/api/quick" or parsed.path.startswith("/api/demo/"):
            if not self._check_csrf():
                return
            if parsed.path != "/api/quick":
                self._planner(lambda: self.planner.set_demo(parsed.path[len("/api/demo/"):]))
                return
            payload = self._read_json()
            if payload is not None:
                self._planner(lambda: self.planner.set_quick(payload))
            return
        if parsed.path in ("/api/troll/on", "/api/troll/off"):
            if not self._check_csrf():
                return
            try:
                self.messages.set_troll(parsed.path.endswith("on"))
            except OSError as exc:
                self._message_error(exc)
                return
            self.send_response(204)
            self.end_headers()
            return
        if parsed.path != "/api/firmware":
            self._error(404, "Not found.")
            return
        if not self._check_csrf():
            return
        names = parse_qs(parsed.query, keep_blank_values=True).get("name")
        try:
            name = clean_name(names[0] if names else "")
        except ValueError as exc:
            self._error(400, str(exc))
            return
        if self.headers.get("Transfer-Encoding") is not None:
            self._error(411, "Content length is required.")
            return
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            self._error(411, "Content length is required.")
            return
        try:
            length = int(raw_length)
        except ValueError:
            self._error(400, "Invalid content length.")
            return
        if length < 0:
            self._error(400, "Invalid content length.")
            return
        if length == 0:
            self._error(400, "The firmware is empty.")
            return
        if length > MAX_SIZE:
            self._error(400, "The firmware is too large.")
            return
        try:
            data = self.rfile.read(length)
        except OSError:
            self._error(400, "The transfer was interrupted.")
            return
        if len(data) != length:
            self._error(400, "The transfer was interrupted.")
            return
        try:
            version = self.store.add(name, data)
        except ValueError as exc:
            self._error(400, str(exc))
            return
        except OSError:
            self._error(500, "Saving failed.")
            return
        self._send_json(201, version)

    def do_POST(self):
        parsed = urlsplit(self.path)
        if parsed.path == "/api/messages":
            if not self._check_csrf():
                return
            self._post_message()
            return
        if parsed.path == "/api/clear":
            if self._check_csrf():
                self._planner(self._clear)
            return
        if parsed.path in ("/api/events", "/api/plans"):
            if not self._check_csrf():
                return
            payload = self._read_json()
            if payload is None:
                return
            if parsed.path == "/api/events":
                self._planner(lambda: self.planner.add_event(payload))
            else:
                self._planner(lambda: self.planner.add_plan(payload, self.messages))
            return
        if parsed.path != "/api/deploy":
            self._error(404, "Not found.")
            return
        if not self._check_csrf():
            return
        if self.headers.get("Transfer-Encoding") is not None:
            self._error(411, "Content length is required.")
            return
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            self._error(400, "The request body is missing.")
            return
        try:
            length = int(raw_length)
        except ValueError:
            self._error(400, "Invalid content length.")
            return
        if length < 0 or length > MAX_REQUEST_JSON:
            self._error(400, "Invalid content length.")
            return
        try:
            body = self.rfile.read(length)
        except OSError:
            self._error(400, "The transfer was interrupted.")
            return
        if len(body) != length:
            self._error(400, "The transfer was interrupted.")
            return
        try:
            payload = json.loads(body.decode("utf-8"))
        except (UnicodeDecodeError, ValueError):
            self._error(400, "Invalid JSON.")
            return
        if not isinstance(payload, dict):
            self._error(400, "Invalid request.")
            return
        version_id = payload.get("version")
        if not isinstance(version_id, int) or isinstance(version_id, bool):
            self._error(400, "The version number is missing.")
            return
        confirm = payload.get("confirm", False)
        if not isinstance(confirm, bool):
            self._error(400, "Invalid confirmation.")
            return
        try:
            deploy_id = self.store.deploy(version_id, confirm)
        except NotFoundError as exc:
            self._error(404, str(exc))
            return
        except ConfirmationRequired as exc:
            self._error(409, str(exc))
            return
        except ValueError as exc:
            self._error(400, str(exc))
            return
        except OSError:
            self._error(500, "Saving failed.")
            return
        self._send_json(200, {"deploy_id": deploy_id})


class _PublicHandler(_BaseHandler):
    store: Store
    key_bytes: bytes
    messages: Messages
    planner: Planner
    weather: Weather
    display: _DisplayState

    def _not_found(self):
        self.send_response(404)
        self.send_header("Content-Length", "0")
        self.send_header("Connection", "close")
        self.close_connection = True
        self.end_headers()

    def _empty(self, status: int):
        self.send_response(status)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def _key_ok(self) -> bool:
        provided = self.headers.get("X-Device-Key")
        if provided is None:
            return False
        return hmac.compare_digest(provided.encode("latin-1", "replace"), self.key_bytes)

    def do_GET(self):
        if not self._key_ok():
            self._not_found()
            return
        path = urlsplit(self.path).path
        if path == "/check":
            self._check()
        elif path.startswith("/fw/"):
            self._firmware(path[len("/fw/"):])
        elif path == "/msg":
            self._msg()
        else:
            self._not_found()

    def _msg(self):
        stats = sanitize_version(self.headers.get("X-Stats"))
        try:
            self.planner.run_due(self.messages)
            result = self.messages.next(self.headers.get("X-Night") == "1")
            scene = scene_header(self.planner.scene(self.weather and self.weather.current(), mood=self.messages.mood()))
        except OSError:
            self._empty(500)
            return
        self.display.fetched(stats)
        troll = "1" if self.messages.troll else "0"
        if result is None:
            self.send_response(204)
            self.send_header("X-Troll", troll)
            self.send_header("X-Clear", str(self.messages.cleared))
            self.send_header("X-Scene", scene)
            self.send_header("X-Demo", str(self.planner.tour_number()))
            self.end_headers()
            return
        record, body = result
        body = bytes(body)
        self.send_response(200)
        self.send_header("X-Troll", troll)
        self.send_header("X-Clear", str(self.messages.cleared))
        self.send_header("X-Scene", scene)
        self.send_header("X-Demo", str(self.planner.tour_number()))
        self.send_header("X-Msg-Id", str(record["id"]))
        self.send_header("X-Msg-Kind", record["kind"])
        self.send_header("X-Msg-Minutes", str(record["minutes"]))
        if record["kind"] == "text":
            self.send_header("X-Msg-Art", str(ART.index(record["art"])))
            self.send_header("X-Msg-Background", str(BACKGROUNDS.index(record["background"])))
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self._write(body)

    def _shown(self, segment: str):
        message_id = _parse_id(segment)
        if message_id is None:
            self._not_found()
            return
        if self.headers.get("Transfer-Encoding") is not None:
            self._not_found()
            return
        raw_length = self.headers.get("Content-Length")
        if raw_length is not None:
            try:
                has_body = int(raw_length) != 0
            except ValueError:
                has_body = True
            if has_body:
                self._not_found()
                return
        try:
            self.messages.shown(message_id)
        except (AlreadyShown, UnknownMessage):
            pass
        except ValueError:
            pass
        except OSError:
            self._empty(500)
            return
        self.send_response(204)
        self.end_headers()

    def _check(self):
        version = sanitize_version(self.headers.get("X-Version"))
        raw_deploy = (self.headers.get("X-Deploy") or "").strip()
        if raw_deploy.isascii() and raw_deploy.isdigit() and len(raw_deploy) <= 10:
            deploy_id = int(raw_deploy)
        else:
            deploy_id = 0
        try:
            self.store.seen(version, deploy_id)
        except OSError:
            pass
        current = self.store.current()
        if current is None or current[0] == deploy_id:
            self.send_response(204)
            self.end_headers()
            return
        deploy_id_now, version_info, _ = current
        body = f"{deploy_id_now} {version_info['md5']} {version_info['size']}".encode("ascii")
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self._write(body)

    def _firmware(self, segment: str):
        if not (segment.isascii() and segment.isdigit()) or len(segment) > 10:
            self._not_found()
            return
        requested = int(segment)
        current = self.store.current()
        if current is None or current[0] != requested:
            self._not_found()
            return
        _, version_info, path = current
        try:
            data = path.read_bytes()
        except OSError:
            self._not_found()
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("x-MD5", version_info["md5"])
        self.end_headers()
        self._write(data)

    def do_HEAD(self):
        self._not_found()

    def do_POST(self):
        if not self._key_ok():
            self._not_found()
            return
        path = urlsplit(self.path).path
        if path.startswith("/shown/"):
            self._shown(path[len("/shown/"):])
        else:
            self._not_found()

    def do_PUT(self):
        self._not_found()

    def do_DELETE(self):
        self._not_found()

    def do_PATCH(self):
        self._not_found()


def _handler_class(base, store, key=None, messages=None, display=None, planner=None, weather=None):
    attrs = {"store": store, "planner": planner, "weather": weather}
    if key is not None:
        attrs["key_bytes"] = key.encode("utf-8")
    if messages is not None:
        attrs["messages"] = messages
    if display is not None:
        attrs["display"] = display
    return type(base.__name__.lstrip("_") + "Bound", (base,), attrs)


def make_servers(store: Store, key: str, private_addr, public_addr, messages=None, planner=None, weather=None):
    if messages is None:
        messages = Messages(store.root / "messages")
    if planner is None:
        planner = Planner(store.root)
    display = _DisplayState()
    private = ThreadingHTTPServer(
        private_addr,
        _handler_class(_PrivateHandler, store, messages=messages, display=display,
                       planner=planner, weather=weather),
    )
    public = ThreadingHTTPServer(
        public_addr,
        _handler_class(_PublicHandler, store, key, messages=messages, display=display,
                       planner=planner, weather=weather),
    )
    return private, public


def main() -> int:
    key = os.environ.get("DEVICE_KEY", "")
    if not key.strip():
        print("DEVICE_KEY is missing.", file=sys.stderr)
        return 1
    data_dir = os.environ.get("DATA_DIR", "/data")
    try:
        store = Store(Path(data_dir))
        messages = Messages(Path(data_dir) / "messages")
        planner = Planner(Path(data_dir))
    except Exception as exc:
        print(f"Server state error: {exc}", file=sys.stderr)
        return 1
    stop = threading.Event()
    weather = None
    if os.environ.get("WEATHER_PLACE"):
        weather = Weather(*os.environ["WEATHER_PLACE"].split(","))
        threading.Thread(target=weather.run, args=(stop,), daemon=True).start()
    private, public = make_servers(
        store, key, ("0.0.0.0", 8788), ("0.0.0.0", 8789), messages, planner, weather
    )

    def handle_signal(signum, frame):
        stop.set()

    signal.signal(signal.SIGTERM, handle_signal)
    signal.signal(signal.SIGINT, handle_signal)
    threads = [
        threading.Thread(target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True)
        for server in (private, public)
    ]
    for thread in threads:
        thread.start()
    try:
        stop.wait()
    finally:
        for server in (private, public):
            server.shutdown()
        for server in (private, public):
            server.server_close()
        for thread in threads:
            thread.join(timeout=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
