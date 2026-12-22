import hashlib
import http.client
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import unittest
from datetime import datetime
from unittest import mock
from pathlib import Path
from urllib.parse import quote

import app

BIN = b"\xe9" + b"x" * 100 + b"DISPLEJ-BASE-1"
BIN2 = b"\xe9" + b"y" * 50 + b"DISPLEJ-BASE-1"
NO_BASE = b"\xe9" + b"z" * 40
KEY = "tajny-klic-123"


def parse_iso_z(value):
    assert value.endswith("Z"), value
    return datetime.fromisoformat(value[:-1] + "+00:00")


class ServerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.store = app.Store(self.root)
        self.private, self.public = app.make_servers(
            self.store, KEY, ("127.0.0.1", 0), ("127.0.0.1", 0)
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

    def upload(self, data=BIN, name="hodiny-1", headers=None):
        hdrs = {"X-Displej": "1"}
        if headers is not None:
            hdrs.update(headers)
        return self.request(
            self.private, "PUT", f"/api/firmware?name={quote(name)}", body=data, headers=hdrs
        )

    def deploy(self, version, confirm=False, headers=None):
        hdrs = {"X-Displej": "1", "Content-Type": "application/json"}
        if headers is not None:
            hdrs.update(headers)
        return self.request(
            self.private,
            "POST",
            "/api/deploy",
            body=json.dumps({"version": version, "confirm": confirm}).encode(),
            headers=hdrs,
        )

    def public_get(self, path, deploy=None, version="hodiny-1", key=KEY):
        hdrs = {}
        if key is not None:
            hdrs["X-Device-Key"] = key
        if version is not None:
            hdrs["X-Version"] = version
        if deploy is not None:
            hdrs["X-Deploy"] = str(deploy)
        return self.request(self.public, "GET", path, headers=hdrs)

    def raw_exchange(self, server, payload):
        with socket.create_connection(
            ("127.0.0.1", server.server_address[1]), timeout=5
        ) as sock:
            sock.sendall(payload)
            sock.shutdown(socket.SHUT_WR)
            chunks = []
            while True:
                chunk = sock.recv(65536)
                if not chunk:
                    break
                chunks.append(chunk)
        return b"".join(chunks)

    def test_wrong_or_missing_key_is_404(self):
        status, _, body = self.public_get("/check", deploy=0, key=None)
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")
        status, _, body = self.public_get("/check", deploy=0, key="spatny")
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")
        status, _, body = self.public_get("/fw/1", key=None)
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")
        status, _, body = self.public_get("/fw/1", key="spatny")
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")
        self.assertIsNone(self.store.state()["device"])

    def test_public_server_has_no_admin_routes(self):
        hdrs = {"X-Device-Key": KEY}
        for method, path, body in [
            ("GET", "/", None),
            ("GET", "/api/state", None),
            ("PUT", "/api/firmware?name=x", BIN),
            ("POST", "/api/deploy", b'{"version":1,"confirm":true}'),
        ]:
            status, _, _ = self.request(self.public, method, path, body=body, headers=hdrs)
            self.assertIn(status, (404, 501))
        state = self.store.state()
        self.assertEqual(state["versions"], [])
        self.assertIsNone(state["device"])

    def test_upload_deploy_download(self):
        status, _, _ = self.public_get("/check", deploy=0)
        self.assertEqual(status, 204)

        status, _, body = self.upload()
        self.assertEqual(status, 201)
        version = json.loads(body)
        self.assertEqual(
            set(version), {"id", "name", "uploaded", "size", "md5", "has_base"}
        )
        self.assertEqual(version["name"], "hodiny-1")
        self.assertEqual(version["size"], len(BIN))
        self.assertEqual(version["md5"], hashlib.md5(BIN).hexdigest())
        self.assertTrue(version["has_base"])
        parse_iso_z(version["uploaded"])

        status, _, body = self.deploy(version["id"])
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {"deploy_id": 1})

        status, _, body = self.public_get("/check", deploy=0)
        self.assertEqual(status, 200)
        self.assertEqual(body.decode(), f"1 {version['md5']} {len(BIN)}")

        status, headers, data = self.public_get("/fw/1")
        self.assertEqual(status, 200)
        self.assertEqual(data, BIN)
        self.assertEqual(headers["x-md5"], version["md5"])
        self.assertEqual(headers["content-length"], str(len(BIN)))

        status, _, body = self.public_get("/fw/2")
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")

    def test_same_deploy_id_is_204_and_records_device(self):
        _, _, body = self.upload()
        vid = json.loads(body)["id"]
        self.deploy(vid)
        status, _, body = self.public_get("/check", deploy=1, version="hodiny-1")
        self.assertEqual(status, 204)
        self.assertEqual(body, b"")
        device = self.store.state()["device"]
        self.assertIsNotNone(device)
        self.assertEqual(device["version"], "hodiny-1")
        self.assertEqual(device["deploy_id"], 1)
        parse_iso_z(device["seen"])

    def test_redeploy_old_version_gets_new_id(self):
        v1 = json.loads(self.upload(BIN, "v1")[2])
        v2 = json.loads(self.upload(BIN2, "v2")[2])
        state = self.store.state()
        self.assertEqual([v["id"] for v in state["versions"]], [v2["id"], v1["id"]])

        self.assertEqual(json.loads(self.deploy(v1["id"])[2])["deploy_id"], 1)
        self.assertEqual(json.loads(self.deploy(v2["id"])[2])["deploy_id"], 2)
        self.assertEqual(json.loads(self.deploy(v1["id"])[2])["deploy_id"], 3)

        status, _, body = self.public_get("/check", deploy=0)
        self.assertEqual(status, 200)
        self.assertEqual(body.decode(), f"3 {v1['md5']} {len(BIN)}")
        self.assertEqual(self.public_get("/fw/1")[0], 404)
        status, _, data = self.public_get("/fw/3")
        self.assertEqual(status, 200)
        self.assertEqual(data, BIN)

        restarted = app.Store(self.root)
        self.assertEqual(restarted.deploy(v2["id"], False), 4)

    def test_bad_firmware_rejected(self):
        status, _, _ = self.upload(data=b"")
        self.assertEqual(status, 400)
        status, _, _ = self.upload(data=b"\xe8" + b"x" * 20)
        self.assertEqual(status, 400)

        with self.assertRaises(ValueError):
            self.store.add("velky", b"\xe9" + b"x" * app.MAX_SIZE)

        headers = (
            "PUT /api/firmware?name=velky HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "X-Displej: 1\r\n"
            f"Content-Length: {app.MAX_SIZE + 1}\r\n\r\n"
        ).encode()
        response = self.raw_exchange(self.private, headers)
        self.assertIn(b" 400 ", response.split(b"\r\n", 1)[0])
        self.assertEqual(self.store.state()["versions"], [])

    def test_bad_name_rejected(self):
        for name in ["", "   ", "a" * 61, "a\x07b"]:
            status, _, _ = self.upload(data=BIN, name=name)
            self.assertEqual(status, 400, name)
        status, _, body = self.upload(data=BIN, name="  Hodiny  ")
        self.assertEqual(status, 201)
        self.assertEqual(json.loads(body)["name"], "Hodiny")
        self.assertEqual(len(self.store.state()["versions"]), 1)

    def test_truncated_upload_rejected(self):
        payload = (
            "PUT /api/firmware?name=hodiny-1 HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "X-Displej: 1\r\n"
            f"Content-Length: {len(BIN) + 100}\r\n\r\n"
        ).encode() + BIN[:50]
        response = self.raw_exchange(self.private, payload)
        self.assertIn(b" 400 ", response.split(b"\r\n", 1)[0])
        self.assertEqual(self.store.state()["versions"], [])

    def test_upload_requires_content_length(self):
        base = (
            "PUT /api/firmware?name=x HTTP/1.1\r\n"
            "Host: localhost\r\n"
            "X-Displej: 1\r\n"
        )
        response = self.raw_exchange(
            self.private,
            (base + "Transfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n").encode(),
        )
        self.assertIn(b" 411 ", response.split(b"\r\n", 1)[0])
        response = self.raw_exchange(self.private, (base + "\r\n").encode())
        self.assertIn(b" 411 ", response.split(b"\r\n", 1)[0])
        self.assertEqual(self.store.state()["versions"], [])

    def test_deploy_without_base_needs_confirm(self):
        vid = json.loads(self.upload(NO_BASE, "cizi")[2])["id"]
        status, _, body = self.deploy(vid, confirm=False)
        self.assertEqual(status, 409)
        self.assertEqual(
            json.loads(body),
            {"error": "Soubor nemá náš základ. Nasazení je potřeba potvrdit."},
        )
        self.assertIsNone(self.store.state()["deploy"])
        status, _, body = self.deploy(vid, confirm=True)
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {"deploy_id": 1})

    def test_deploy_unknown_version_is_404(self):
        status, _, body = self.deploy(999)
        self.assertEqual(status, 404)
        self.assertIn("error", json.loads(body))

    def test_write_without_header_is_403(self):
        status, _, _ = self.upload(data=BIN, headers={"X-Displej": ""})
        self.assertEqual(status, 403)
        status, _, _ = self.request(
            self.private,
            "PUT",
            "/api/firmware?name=x",
            body=BIN,
            headers={},
        )
        self.assertEqual(status, 403)
        status, _, _ = self.request(
            self.private,
            "POST",
            "/api/deploy",
            body=b'{"version":1,"confirm":true}',
            headers={},
        )
        self.assertEqual(status, 403)
        state = self.store.state()
        self.assertEqual(state["versions"], [])
        self.assertIsNone(state["deploy"])
        self.assertIsNone(state["device"])

    def test_state_survives_restart(self):
        vid = json.loads(self.upload()[2])["id"]
        self.deploy(vid)
        self.public_get("/check", deploy=0)
        before = self.store.state()
        after = app.Store(self.root).state()
        self.assertEqual(after, before)
        self.assertTrue(after["versions"][0]["uploaded"].endswith("Z"))
        self.assertTrue(after["deploy"]["at"].endswith("Z"))
        self.assertTrue(after["device"]["seen"].endswith("Z"))

    def test_corrupt_state_stops_startup(self):
        target = self.root / "state.json"
        target.write_text("{tohle neni json", encoding="utf-8")
        with self.assertRaises(ValueError):
            app.Store(self.root)
        self.assertEqual(target.read_text(encoding="utf-8"), "{tohle neni json")
        target.write_text('{"versions": []}', encoding="utf-8")
        with self.assertRaises(ValueError):
            app.Store(self.root)
        self.assertEqual(target.read_text(encoding="utf-8"), '{"versions": []}')

    def test_bad_deploy_header_counts_as_zero(self):
        vid = json.loads(self.upload()[2])["id"]
        self.deploy(vid)
        for bad in ["abc", "", "-1", "1x"]:
            status, _, body = self.public_get("/check", deploy=bad)
            self.assertEqual(status, 200, bad)
            self.assertTrue(body.decode().startswith("1 "), bad)
        status, _, _ = self.public_get("/check", deploy=1)
        self.assertEqual(status, 204)

    def test_version_header_is_sanitized(self):
        vid = json.loads(self.upload()[2])["id"]
        self.deploy(vid)
        raw_version = "hodiny\t-1" + "x" * 100
        expected = ("hodiny-1" + "x" * 100)[:60]
        status, _, _ = self.public_get("/check", deploy=1, version=raw_version)
        self.assertEqual(status, 204)
        device = self.store.state()["device"]
        self.assertEqual(device["version"], expected)
        self.assertEqual(len(device["version"]), 60)
        self.assertNotIn("\t", device["version"])

    def test_main_exits_without_device_key(self):
        env = dict(os.environ, DEVICE_KEY="", DATA_DIR=self.tmp.name)
        result = subprocess.run(
            [sys.executable, str(Path(__file__).with_name("app.py"))],
            env=env,
            capture_output=True,
            timeout=5,
        )
        self.assertNotEqual(result.returncode, 0)

    def test_private_state_json(self):
        status, headers, body = self.request(self.private, "GET", "/api/state")
        self.assertEqual(status, 200)
        self.assertEqual(
            json.loads(body), {"versions": [], "deploy": None, "device": None}
        )
        self.assertIn("application/json", headers["content-type"])

    def _fail_state_save(self):
        real_write = app._write_atomic

        def write(path, data):
            if Path(path) == self.store.state_path:
                raise OSError("disk full")
            return real_write(path, data)

        return mock.patch.object(app, "_write_atomic", side_effect=write)

    def test_failed_save_keeps_memory_and_disk_in_sync(self):
        v1 = json.loads(self.upload(BIN, "v1")[2])
        before = self.store.state()
        with self._fail_state_save():
            with self.assertRaises(OSError):
                self.store.add("v2", BIN2)
            self.assertEqual(self.store.state(), before)
            self.assertIsNone(self.store.current())
            self.assertEqual(
                sorted(p.name for p in (self.root / "files").iterdir()), ["1.bin"]
            )
            with self.assertRaises(OSError):
                self.store.deploy(v1["id"], False)
            self.assertEqual(self.store.state(), before)
            self.assertIsNone(self.store.current())
            with self.assertRaises(OSError):
                self.store.seen("hodiny-1", 1)
            self.assertEqual(self.store.state(), before)
        self.assertEqual(app.Store(self.root).state(), before)

        v2 = json.loads(self.upload(BIN2, "v2")[2])
        self.assertEqual(v2["id"], 2)
        self.assertEqual(
            sorted(p.name for p in (self.root / "files").iterdir()),
            ["1.bin", "2.bin"],
        )
        self.assertEqual(self.deploy(v2["id"])[0], 200)
        self.assertEqual(self.store.current()[0], 1)

    def test_store_oserror_returns_500_json(self):
        vid = json.loads(self.upload()[2])["id"]
        before = self.store.state()
        with self._fail_state_save():
            status, _, body = self.upload(BIN2, "v2")
            self.assertEqual(status, 500)
            self.assertEqual(
                json.loads(body), {"error": "Uložení se nezdařilo."}
            )
            status, _, body = self.deploy(vid)
            self.assertEqual(status, 500)
            self.assertEqual(
                json.loads(body), {"error": "Uložení se nezdařilo."}
            )
        self.assertEqual(self.store.state(), before)
        self.assertEqual(
            sorted(p.name for p in (self.root / "files").iterdir()), ["1.bin"]
        )

    def test_seen_failure_still_serves_update(self):
        version = json.loads(self.upload()[2])
        self.deploy(version["id"])
        with mock.patch.object(self.store, "seen", side_effect=OSError("disk full")):
            status, _, body = self.public_get("/check", deploy=0)
        self.assertEqual(status, 200)
        self.assertEqual(
            body.decode(),
            f"1 {version['md5']} {len(BIN)}",
        )
        self.assertIsNone(self.store.state()["device"])

    def test_overlong_digit_values_do_not_crash(self):
        vid = json.loads(self.upload()[2])["id"]
        self.deploy(vid)
        huge = "1" * 5000
        status, _, body = self.public_get("/check", deploy=huge)
        self.assertEqual(status, 200)
        self.assertTrue(body.decode().startswith("1 "))
        self.assertEqual(self.store.state()["device"]["deploy_id"], 0)
        status, _, body = self.public_get("/fw/" + huge)
        self.assertEqual(status, 404)
        self.assertEqual(body, b"")


if __name__ == "__main__":
    unittest.main()
