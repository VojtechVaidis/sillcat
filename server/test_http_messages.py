import http.client
import json
import os
import tempfile
import threading
import unittest
from datetime import datetime, timedelta
from pathlib import Path
from unittest import mock

import app
from messages import DRAWING_BYTES, AlreadyShown, Messages, UnknownMessage
from planner import ZONE

KEY = "tajny-klic-123"


class FakeMessages:
    check_text = staticmethod(Messages.check_text)

    def mood(self):
        return ""

    def __init__(self):
        self.items = {}
        self.drawings = {}
        self.next_id = 1
        self.fail = False
        self.troll = False
        self.cleared = 0

    def _check(self):
        if self.fail:
            raise OSError("disk full")

    def add_text(self, text: str, art="sit", now=False, background="hearts", minutes=60) -> dict:
        self._check()
        if not isinstance(text, str) or not text.strip():
            raise ValueError("The message is empty.")
        if len(text) > 120:
            raise ValueError("The message is too long.")
        return self._add("text", text, None, art, now, background, minutes)

    def add_drawing(self, data: bytes, now=False, minutes=60) -> dict:
        self._check()
        if len(data) != DRAWING_BYTES:
            raise ValueError("The drawing must have exactly 28,800 bytes.")
        return self._add("draw", None, bytes(data), None, now, None, minutes)

    def _add(self, kind, text, drawing, art, now, background, minutes):
        message_id = self.next_id
        self.next_id += 1
        record = {
            "id": message_id,
            "kind": kind,
            "text": text,
            "art": art,
            "background": background,
            "now": now,
            "minutes": minutes,
            "sender": "me",
            "created": app._now(),
            "shown": None,
        }
        self.items[message_id] = record
        if drawing is not None:
            self.drawings[message_id] = drawing
        return dict(record)

    def drawing(self, message_id: int) -> bytes:
        self._check()
        if message_id not in self.drawings:
            raise UnknownMessage("The drawing does not exist.")
        return self.drawings[message_id]

    def delete(self, message_id: int) -> None:
        self._check()
        record = self.items.get(message_id)
        if record is None:
            raise UnknownMessage("The message does not exist.")
        if record["shown"] is not None:
            raise AlreadyShown("A shown message cannot be deleted.")
        del self.items[message_id]
        self.drawings.pop(message_id, None)

    def set_troll(self, on: bool) -> None:
        self._check()
        self.troll = on

    def clear(self) -> None:
        self._check()
        self.troll = False
        self.cleared = self.next_id - 1

    def next(self, night=False):
        self._check()
        for message_id in sorted(self.items):
            record = self.items[message_id]
            if record["shown"] is not None or (night and not record["now"]):
                continue
            if record["kind"] == "draw":
                body = self.drawings[message_id]
            else:
                body = record["text"].encode("utf-8")
            return dict(record), body
        return None

    def shown(self, message_id: int) -> None:
        self._check()
        record = self.items.get(message_id)
        if record is None:
            raise UnknownMessage("The message does not exist.")
        if record["shown"] is None:
            record["shown"] = app._now()

    def list(self) -> list:
        self._check()
        return [dict(r) for r in sorted(self.items.values(), key=lambda r: r["id"], reverse=True)]


class HttpMessagesTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.store = app.Store(self.root)
        self.fake = FakeMessages()
        self.private, self.public = app.make_servers(
            self.store, KEY, ("127.0.0.1", 0), ("127.0.0.1", 0), self.fake
        )
        self.threads = []
        for server in (self.private, self.public):
            thread = threading.Thread(
                target=server.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True
            )
            thread.start()
            self.threads.append(thread)
        self.addCleanup(self.stop_servers)

    def stop_servers(self):
        for server in (self.private, self.public):
            server.shutdown()
            server.server_close()
        for thread in self.threads:
            thread.join(timeout=2)

    def request(self, server, method, path, body=None, headers=None):
        conn = http.client.HTTPConnection(
            "127.0.0.1", server.server_address[1], timeout=5
        )
        try:
            conn.request(method, path, body=body, headers=headers or {})
            resp = conn.getresponse()
            data = resp.read()
            return resp.status, {k.lower(): v for k, v in resp.getheaders()}, data
        finally:
            conn.close()

    def pub(self, method, path, body=None, headers=None, key=KEY):
        hdrs = {}
        if key is not None:
            hdrs["X-Device-Key"] = key
        if headers:
            hdrs.update(headers)
        return self.request(self.public, method, path, body=body, headers=hdrs)

    def priv(self, method, path, body=None, headers=None, csrf=True):
        hdrs = {}
        if csrf:
            hdrs["X-Display"] = "1"
        if headers:
            hdrs.update(headers)
        return self.request(self.private, method, path, body=body, headers=hdrs)

    def post_text(self, text):
        return self.priv(
            "POST",
            "/api/messages",
            body=json.dumps({"text": text}).encode("utf-8"),
            headers={"Content-Type": "application/json"},
        )

    def test_public_needs_key_and_cannot_send(self):
        self.assertEqual(self.pub("GET", "/msg", key=None)[0], 404)
        self.assertEqual(self.pub("GET", "/msg", key="spatny")[0], 404)
        self.assertEqual(self.pub("POST", "/shown/1", key=None)[0], 404)
        self.assertEqual(self.pub("POST", "/shown/1", key="spatny")[0], 404)
        for method, path, body in [
            ("GET", "/api/messages", None),
            ("POST", "/api/messages", b'{"text":"ahoj"}'),
            ("PUT", "/api/drawing", b"x" * DRAWING_BYTES),
            ("GET", "/api/drawing/1", None),
            ("DELETE", "/api/messages/1", None),
        ]:
            status, _, _ = self.pub(method, path, body=body)
            self.assertEqual(status, 404, (method, path))
        self.assertEqual(self.fake.list(), [])
        self.assertIsNone(self.fake.next())

    def test_message_routes(self):
        status, _, body = self.post_text("ahoj")
        self.assertEqual(status, 201)
        record = json.loads(body)
        self.assertEqual(record["kind"], "text")
        self.assertEqual(record["text"], "ahoj")
        self.assertEqual(record["sender"], "me")
        self.assertIsNone(record["shown"])
        self.assertEqual(self.post_text("druhy")[0], 201)

        status, headers, body = self.priv("GET", "/api/messages")
        self.assertEqual(status, 200)
        self.assertEqual(headers["cache-control"], "no-store")
        data = json.loads(body)
        self.assertEqual([m["id"] for m in data["messages"]], [2, 1])
        self.assertIsNone(data["device_seen"])
        self.assertEqual(data["stats"], "")

        status, headers, body = self.pub("GET", "/msg")
        self.assertEqual(status, 200)
        self.assertEqual(headers["x-msg-id"], "1")
        self.assertEqual(headers["x-msg-kind"], "text")
        self.assertEqual(headers["content-length"], str(len("ahoj".encode())))
        self.assertEqual(body, "ahoj".encode())

        status, headers, body = self.pub("GET", "/msg")
        self.assertEqual(status, 200)
        self.assertEqual(headers["x-msg-id"], "1")
        self.assertEqual(body, "ahoj".encode())

        status, headers, body = self.pub("POST", "/shown/1")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")

        status, headers, body = self.pub("GET", "/msg")
        self.assertEqual(status, 200)
        self.assertEqual(headers["x-msg-id"], "2")
        self.assertEqual(body, "druhy".encode())

        status, _, body = self.priv("DELETE", "/api/messages/2")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")
        status, _, body = self.pub("GET", "/msg")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")

        status, _, body = self.priv("DELETE", "/api/messages/1")
        self.assertEqual(status, 409)
        self.assertIn("error", json.loads(body))
        status, _, body = self.priv("DELETE", "/api/messages/999")
        self.assertEqual(status, 404)
        self.assertIn("error", json.loads(body))

    def test_drawing_routes(self):
        drawing = (bytes(range(256)) * (DRAWING_BYTES // 256 + 1))[:DRAWING_BYTES]
        self.assertEqual(len(drawing), DRAWING_BYTES)
        status, _, body = self.priv("PUT", "/api/drawing", body=drawing)
        self.assertEqual(status, 201)
        record = json.loads(body)
        self.assertEqual(record["kind"], "draw")
        self.assertIsNone(record["text"])
        message_id = record["id"]

        status, headers, body = self.priv("GET", f"/api/drawing/{message_id}")
        self.assertEqual(status, 200)
        self.assertEqual(headers["content-type"], "application/octet-stream")
        self.assertEqual(body, drawing)

        status, headers, body = self.pub("GET", "/msg")
        self.assertEqual(status, 200)
        self.assertEqual(headers["x-msg-id"], str(message_id))
        self.assertEqual(headers["x-msg-kind"], "draw")
        self.assertEqual(headers["content-length"], str(DRAWING_BYTES))
        self.assertEqual(body, drawing)

        for bad in (DRAWING_BYTES - 1, DRAWING_BYTES + 1):
            status, _, body = self.priv("PUT", "/api/drawing", body=b"x" * bad)
            self.assertEqual(status, 400, bad)
            self.assertIn("error", json.loads(body))

        status, _, body = self.priv("GET", "/api/drawing/999")
        self.assertEqual(status, 404)
        self.assertIn("error", json.loads(body))
        status, _, body = self.priv("GET", "/api/drawing/abc")
        self.assertEqual(status, 404)
        status, _, body = self.priv("GET", "/api/drawing/1" * 11)
        self.assertEqual(status, 404)

    def test_text_validation_errors(self):
        for payload in (
            {"text": "   "},
            {"text": "a" * 121},
            {"text": 5},
            {},
            [],
        ):
            status, _, body = self.priv(
                "POST",
                "/api/messages",
                body=json.dumps(payload).encode("utf-8"),
                headers={"Content-Type": "application/json"},
            )
            self.assertEqual(status, 400, payload)
            self.assertIsInstance(json.loads(body)["error"], str)
        status, _, body = self.priv("POST", "/api/messages", body=b"{bad")
        self.assertEqual(status, 400)
        self.assertIn("error", json.loads(body))
        self.assertEqual(self.fake.list(), [])

    def test_ack_unknown_is_204(self):
        status, _, body = self.pub("POST", "/shown/999")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")
        status, _, body = self.pub("GET", "/msg")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")

    def test_shown_rejects_bad_id_and_body(self):
        self.fake.add_text("ahoj")
        for path in ("/shown/abc", "/shown/", "/shown/" + "1" * 11):
            status, _, _ = self.pub("POST", path)
            self.assertEqual(status, 404, path)
        status, _, body = self.pub("POST", "/shown/1", body=b"x")
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")
        self.assertIsNone(self.fake.items[1]["shown"])
        status, _, _ = self.pub("POST", "/shown/1", body=b"")
        self.assertEqual(status, 204)
        self.assertIsNotNone(self.fake.items[1]["shown"])

    def test_private_write_needs_header(self):
        cases = [
            ("POST", "/api/messages", b'{"text":"ahoj"}'),
            ("PUT", "/api/drawing", b"x" * 10),
            ("DELETE", "/api/messages/1", None),
        ]
        for method, path, body in cases:
            status, _, response = self.priv(
                method, path, body=body, headers={"X-Display": ""}, csrf=False
            )
            self.assertEqual(status, 403, (method, path))
            self.assertIn("error", json.loads(response))
            status, _, _ = self.priv(method, path, body=body, csrf=False)
            self.assertEqual(status, 403, (method, path))
            status, _, _ = self.priv(
                method, path, body=body, headers={"X-Display": "0"}, csrf=False
            )
            self.assertEqual(status, 403, (method, path))
        self.assertEqual(self.fake.list(), [])

    def test_connection_survives_204(self):
        conn = http.client.HTTPConnection(
            "127.0.0.1", self.public.server_address[1], timeout=5
        )
        try:
            conn.request("GET", "/msg", headers={"X-Device-Key": KEY})
            resp = conn.getresponse()
            self.assertEqual(resp.status, 204)
            self.assertEqual(resp.read(), b"")

            conn.request("POST", "/shown/1", headers={"X-Device-Key": KEY})
            resp = conn.getresponse()
            self.assertEqual(resp.status, 204)
            self.assertEqual(resp.read(), b"")

            conn.request("GET", "/msg", headers={"X-Device-Key": KEY})
            resp = conn.getresponse()
            self.assertEqual(resp.status, 204)
            self.assertEqual(resp.read(), b"")
        finally:
            conn.close()

    def test_device_seen_and_stats(self):
        self.fake.add_text("ahoj")
        with mock.patch.object(app, "_now", return_value="2026-01-01T10:00:00Z"):
            self.store.seen("clock-1", 0)
        raw_stats = "hs=1\trq=2 " + "x" * 100
        with mock.patch.object(app, "_now", return_value="2026-01-01T10:05:00Z"):
            status, _, _ = self.pub("GET", "/msg", headers={"X-Stats": raw_stats})
        self.assertEqual(status, 200)
        status, _, body = self.priv("GET", "/api/messages")
        data = json.loads(body)
        self.assertEqual(data["device_seen"], "2026-01-01T10:05:00Z")
        expected = app.sanitize_version(raw_stats)
        self.assertEqual(data["stats"], expected)
        self.assertNotIn("\t", data["stats"])
        self.assertLessEqual(len(data["stats"]), 60)

        with mock.patch.object(app, "_now", return_value="2026-01-01T09:00:00Z"):
            self.pub("GET", "/msg")
        status, _, body = self.priv("GET", "/api/messages")
        data = json.loads(body)
        self.assertEqual(data["device_seen"], "2026-01-01T10:00:00Z")
        self.assertEqual(data["stats"], "")

    def test_error_mapping(self):
        cases = [
            (ValueError("wrong"), 400),
            (UnknownMessage("unknown"), 404),
            (AlreadyShown("already shown"), 409),
            (OSError("disk full"), 500),
        ]
        for exc, expected_status in cases:
            with mock.patch.object(self.fake, "add_text", side_effect=exc):
                status, _, body = self.post_text("ahoj")
            self.assertEqual(status, expected_status, exc)
            self.assertIsInstance(json.loads(body)["error"], str)
        with mock.patch.object(self.fake, "shown", side_effect=OSError("disk full")):
            status, headers, body = self.pub("POST", "/shown/1")
        self.assertEqual(status, 500)
        self.assertEqual(body, b"")
        self.assertEqual(headers["content-length"], "0")

    def test_clear(self):
        self.fake.add_text("ahoj")
        self.priv("PUT", "/api/demo/all")
        self.assertEqual(self.priv("POST", "/api/clear", csrf=False)[0], 403)
        self.assertEqual(self.priv("POST", "/api/clear")[0], 204)
        headers = self.pub("GET", "/msg")[1]
        self.assertEqual((headers["x-clear"], headers["x-demo"]), ("1", "0"))
        self.assertEqual(json.loads(self.priv("GET", "/api/messages")[2])["cleared"], 1)
        self.assertNotEqual(self.pub("POST", "/api/clear")[0], 204)

    def test_troll_mode(self):
        self.assertEqual(self.pub("GET", "/msg")[1]["x-troll"], "0")
        self.assertEqual(self.priv("PUT", "/api/troll/on", csrf=False)[0], 403)
        self.assertEqual(self.priv("PUT", "/api/troll/on")[0], 204)
        status, headers, _ = self.pub("GET", "/msg")
        self.assertEqual((status, headers["x-troll"]), (204, "1"))
        self.assertIs(json.loads(self.priv("GET", "/api/messages")[2])["troll"], True)
        self.fake.add_text("ahoj")
        status, headers, _ = self.pub("GET", "/msg")
        self.assertEqual((status, headers["x-troll"]), (200, "1"))
        self.fake.fail = True
        self.assertEqual(self.priv("PUT", "/api/troll/off")[0], 500)
        self.fake.fail = False
        self.assertEqual(self.priv("PUT", "/api/troll/off")[0], 204)
        self.assertEqual(self.pub("GET", "/msg")[1]["x-troll"], "0")
        self.assertEqual(self.pub("PUT", "/api/troll/on")[0], 404)

    def test_calendar_and_scene(self):
        def send(method, path, obj, **kw):
            return self.priv(method, path, body=json.dumps(obj).encode("utf-8"), **kw)

        season = mock.patch("planner.season", return_value=("", ""))  # the test runs on any day
        season.start()
        self.addCleanup(season.stop)
        today = datetime.now(ZONE).date()
        item = {"title": "Vienna", "date": (today + timedelta(days=5)).isoformat(), "repeat": "none",
                "kind": "trip", "ahead": 30}
        self.assertEqual(self.pub("GET", "/msg")[1]["x-scene"], "0;;0;0,0,0;")
        self.assertEqual(send("POST", "/api/events", item, csrf=False)[0], 403)
        self.assertEqual(send("POST", "/api/events", {**item, "date": "x"})[0], 400)
        status, _, body = send("POST", "/api/events", item)
        self.assertEqual(status, 201)
        listing = json.loads(self.priv("GET", "/api/messages")[2])
        self.assertEqual((listing["events"][0]["days"], listing["scene"]["note"]), (5, "Vienna in 5 days"))
        self.assertEqual(self.pub("GET", "/msg")[1]["x-scene"].encode("latin-1").decode("utf-8"), "0;;0;1,0,0;Vienna in 5 days")
        path = f"/api/events/{json.loads(body)['id']}"
        self.assertEqual(self.priv("DELETE", path, csrf=False)[0], 403)
        self.assertEqual(self.priv("DELETE", path)[0], 204)
        self.assertEqual(self.priv("DELETE", path)[0], 404)

        self.assertEqual(send("PUT", "/api/quick", ["Hello"])[0], 204)
        self.assertEqual(send("PUT", "/api/quick", None)[0], 400)
        self.assertEqual(json.loads(self.priv("GET", "/api/messages")[2])["quick"], ["Hello"])
        self.assertEqual(self.priv("PUT", "/api/demo/rain")[0], 204)
        self.assertEqual(self.pub("GET", "/msg")[1]["x-scene"], "3;12;0;0,0,0;")
        self.assertEqual(self.priv("PUT", "/api/demo/nic")[0], 400)

        plan = {"text": "Good morning", "art": "sit", "background": "hearts", "minutes": 30, "daily": True,
                "start": (datetime.now(ZONE) + timedelta(hours=5)).strftime("%Y-%m-%dT%H:%M")}
        self.assertEqual(send("POST", "/api/plans", plan)[0], 201)
        self.assertEqual(send("POST", "/api/plans", {**plan, "minutes": 0})[0], 400)
        for method, path in (("POST", "/api/events"), ("POST", "/api/plans"), ("PUT", "/api/quick")):
            self.assertEqual(self.pub(method, path, body=b"{}")[0], 404, path)

    def test_app_files_served(self):
        assets = Path(self.tmp.name) / "assets"
        assets.mkdir()
        expected = {
            "/sillcat": ("sillcat.html", "text/html"),
            "/scene.js": ("scene.js", "javascript"),
            "/sillcat-window.js": ("sillcat-window.js", "javascript"),
            "/sillcat-draw.js": ("sillcat-draw.js", "javascript"),
            "/icon.png": ("icon.png", "image/png"),
            "/widget": ("widget.html", "text/html"),
            "/sillcat.json": ("sillcat.json", "application/json"),
            "/sillcat.apk": ("sillcat.apk", "application/vnd.android.package-archive"),
        }
        for path, (name, _) in expected.items():
            (assets / name).write_bytes(b"obsah " + path.encode())
        with mock.patch.object(app, "ASSETS_DIR", assets):
            for path, (name, content_type) in expected.items():
                status, headers, body = self.priv("GET", path)
                self.assertEqual(status, 200, path)
                self.assertIn(content_type, headers["content-type"])
                self.assertEqual(headers["cache-control"], "no-cache")
                self.assertEqual(body, b"obsah " + path.encode())

            status, headers, body = self.priv("GET", "/manifest.webmanifest")
            self.assertEqual(status, 200)
            self.assertIn("manifest", headers["content-type"])
            self.assertEqual(headers["cache-control"], "no-cache")
            manifest = json.loads(body)
            self.assertEqual(manifest["name"], "Sillcat")
            self.assertEqual(manifest["short_name"], "Sillcat")
            self.assertEqual(manifest["start_url"], "/sillcat")
            self.assertEqual(manifest["scope"], "/")
            self.assertEqual(manifest["display"], "standalone")
            self.assertEqual(manifest["background_color"], "#14121f")
            self.assertEqual(manifest["theme_color"], "#14121f")
            self.assertEqual(manifest["lang"], "en")
            self.assertEqual(len(manifest["icons"]), 1)
            self.assertEqual(manifest["icons"][0]["src"], "/icon.png")
            self.assertEqual(manifest["icons"][0]["sizes"], "512x512")

            (assets / "scene.js").unlink()
            status, _, body = self.priv("GET", "/scene.js")
            self.assertEqual(status, 404)
            self.assertIn("error", json.loads(body))

    def test_app_files_not_public(self):
        paths = [
            "/sillcat",
            "/scene.js",
            "/sillcat-window.js",
            "/sillcat-draw.js",
            "/icon.png",
            "/widget",
            "/sillcat.json",
            "/sillcat.apk",
            "/manifest.webmanifest",
        ]
        for path in paths:
            self.assertEqual(self.pub("GET", path)[0], 404, path)
            self.assertEqual(self.pub("GET", path, key=None)[0], 404, path)

    def test_main_exits_on_corrupt_messages(self):
        env = {"DEVICE_KEY": KEY, "DATA_DIR": self.tmp.name}
        with mock.patch.dict(os.environ, env, clear=False):
            with mock.patch.object(app, "Messages", side_effect=ValueError("damaged")):
                self.assertEqual(app.main(), 1)

    def test_picture_and_night_over_http(self):
        self.priv("POST", "/api/messages", body='{"text":"morning"}'.encode())
        self.assertEqual(self.pub("GET", "/msg", headers={"X-Device-Key": KEY, "X-Night": "1"})[0], 204)
        self.priv("POST", "/api/messages", body='{"text":"hned","art":"heart","now":true,"background":"night","minutes":180}'.encode())
        status, headers, body = self.pub("GET", "/msg", headers={"X-Device-Key": KEY, "X-Night": "1"})
        self.assertEqual((status, headers["x-msg-art"], headers["x-msg-background"], headers["x-msg-minutes"], body),
                         (200, "5", "4", "180", b"hned"))
        self.assertEqual(self.priv("PUT", "/api/drawing?now=1&minutes=10", body=b"x" * DRAWING_BYTES)[0], 201)
        self.assertTrue(list(self.fake.items.values())[-1]["now"])
        self.assertEqual(list(self.fake.items.values())[-1]["minutes"], 10)


if __name__ == "__main__":
    unittest.main()
