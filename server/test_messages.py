import ast
import json
import tempfile
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest import mock

import messages

DRAWING = bytes((i * 7) % 256 for i in range(messages.DRAWING_BYTES))


def _eval_font_node(node, env):
    if isinstance(node, ast.Constant):
        return node.value
    if isinstance(node, ast.Name):
        return env[node.id]
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        return _eval_font_node(node.left, env) + _eval_font_node(node.right, env)
    if isinstance(node, ast.Call):
        func = node.func
        if (isinstance(func, ast.Attribute) and func.attr == "join"
                and isinstance(func.value, ast.Constant) and func.value.value == ""):
            call = node.args[0]
            if (isinstance(call, ast.Call) and isinstance(call.func, ast.Name)
                    and call.func.id == "map"):
                fn, rng = call.args
                if (isinstance(fn, ast.Name) and fn.id == "chr"
                        and isinstance(rng, ast.Call)
                        and isinstance(rng.func, ast.Name) and rng.func.id == "range"):
                    args = [ast.literal_eval(a) for a in rng.args]
                    return "".join(chr(i) for i in range(*args))
    raise AssertionError(ast.dump(node))


def _font_text():
    source_path = Path(__file__).resolve().parent.parent / "tools" / "make_fonts.py"
    tree = ast.parse(source_path.read_text(encoding="utf-8"))
    assigns = {
        node.targets[0].id: node.value
        for node in tree.body
        if isinstance(node, ast.Assign) and len(node.targets) == 1
        and isinstance(node.targets[0], ast.Name)
    }
    czech = ast.literal_eval(assigns["CZECH"])
    return _eval_font_node(assigns["TEXT"], {"CZECH": czech})


class MessagesTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.queue = messages.Messages(self.root)

    def test_fifo_until_acknowledged(self):
        first = self.queue.add_text("a")
        self.assertEqual(first["id"], 1)
        self.assertEqual(first["kind"], "text")
        self.assertEqual(first["sender"], "me")
        self.assertTrue(first["created"].endswith("Z"))
        self.assertIsNone(first["shown"])
        first["text"] = "changed"
        self.assertEqual(self.queue.list()[0]["text"], "a")
        self.queue.add_text("b")

        for _ in range(2):
            record, body = self.queue.next()
            self.assertEqual(record["id"], 1)
            self.assertEqual(body, b"a")
            record["text"] = "changed"
        self.queue.shown(1)
        for _ in range(2):
            record, body = self.queue.next()
            self.assertEqual(record["id"], 2)
            self.assertEqual(body, b"b")
        self.queue.shown(2)
        self.assertIsNone(self.queue.next())

    def test_shown_time_set_once(self):
        record = self.queue.add_text("a")
        with mock.patch.object(messages, "_now", return_value="2026-01-01T10:00:00Z"):
            self.queue.shown(record["id"])
        self.assertEqual(self.queue.list()[0]["shown"], "2026-01-01T10:00:00Z")
        with mock.patch.object(messages, "_now", return_value="2026-01-01T11:00:00Z"):
            self.queue.shown(record["id"])
        self.assertEqual(self.queue.list()[0]["shown"], "2026-01-01T10:00:00Z")

    def test_ack_unknown_is_ignored(self):
        record = self.queue.add_text("a")
        before = self.queue.list()
        self.queue.shown(999)
        self.queue.shown(True)
        self.assertEqual(self.queue.list(), before)
        self.assertEqual(self.queue.next()[0]["id"], record["id"])

    def test_text_limits(self):
        for bad in ("", "   ", " \n ", "x" * 121):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                self.queue.add_text(bad)
        record = self.queue.add_text("x" * 120)
        self.assertEqual(len(record["text"]), 120)
        self.assertEqual(self.queue.add_text("  ahoj \n")["text"], "ahoj")
        self.assertEqual(self.queue.add_text("line1\r\nline2")["text"], "line1\nline2")
        self.assertEqual(self.queue.add_text("e\u0301")["text"], "é")

    def test_unsupported_character_named(self):
        with self.assertRaises(ValueError) as caught:
            self.queue.add_text("ahoj 🙂")
        self.assertIn("🙂", str(caught.exception))
        self.assertEqual(self.queue.list(), [])
        record = self.queue.add_text("Příliš žluťoučký kůň")
        self.assertEqual(record["text"], "Příliš žluťoučký kůň")

    def test_allowed_characters_match_font(self):
        text = _font_text()
        expected = set(text) | {" ", "\n"}
        self.assertEqual(set(messages.ALLOWED), expected)
        chars = sorted(expected - {" ", "\n"})
        for start in range(0, len(chars), 60):
            self.queue.add_text("".join(chars[start:start + 60]))
        self.queue.add_text("a b\nc")
        for bad in ("🙂", "€", "\t", "\r", "\u00a0", "ō"):
            with self.subTest(bad=bad), self.assertRaises(ValueError) as caught:
                self.queue.add_text("a" + bad + "b")
            self.assertIn(bad, str(caught.exception))

    def test_drawing_roundtrip(self):
        record = self.queue.add_drawing(DRAWING)
        self.assertEqual(record["id"], 1)
        self.assertEqual(record["kind"], "draw")
        self.assertIsNone(record["text"])
        self.assertEqual(self.queue.drawing(1), DRAWING)
        shown, body = self.queue.next()
        self.assertEqual(shown["id"], 1)
        self.assertEqual(body, DRAWING)
        with self.assertRaises(ValueError):
            self.queue.add_drawing(DRAWING[:-1])
        self.assertEqual(self.queue.add_drawing(DRAWING)["id"], 2)
        with self.assertRaises(messages.UnknownMessage):
            self.queue.drawing(999)
        with self.assertRaises(messages.UnknownMessage):
            self.queue.drawing("1")

    def test_delete_only_waiting(self):
        first = self.queue.add_text("a")
        second = self.queue.add_drawing(DRAWING)
        self.queue.shown(first["id"])
        with self.assertRaises(messages.AlreadyShown):
            self.queue.delete(first["id"])
        with self.assertRaises(messages.UnknownMessage):
            self.queue.delete(999)
        self.queue.delete(second["id"])
        self.assertFalse((self.root / "draw" / f"{second['id']}.bin").exists())
        self.assertIsNone(self.queue.next())
        self.assertEqual([m["id"] for m in self.queue.list()], [first["id"]])

    def test_restart_keeps_queue(self):
        first = self.queue.add_text("a")
        drawing = self.queue.add_drawing(DRAWING)
        third = self.queue.add_text("b")
        self.queue.shown(first["id"])

        restarted = messages.Messages(self.root)
        records = restarted.list()
        self.assertEqual([m["id"] for m in records], [third["id"], drawing["id"], first["id"]])
        self.assertIsNotNone(records[2]["shown"])
        self.assertIsNone(records[1]["shown"])
        self.assertEqual(restarted.drawing(drawing["id"]), DRAWING)
        record, body = restarted.next()
        self.assertEqual(record["id"], drawing["id"])
        self.assertEqual(body, DRAWING)
        self.assertEqual(restarted.add_text("c")["id"], 4)

    def test_corrupt_queue_stops_startup(self):
        cases = [
            "not json",
            "",
            "[]",
            '{"messages": [], "next_id": 0}',
            '{"messages": {}, "next_id": 1}',
            '{"messages": [{"id": 1}], "next_id": 2}',
            '{"messages": [{"id": 1, "kind": "text", "text": "ahoj 🙂", '
            '"sender": "me", "created": "2026-01-01T00:00:00Z", "shown": null}], "next_id": 2}',
            '{"messages": [{"id": 2, "kind": "text", "text": "a", '
            '"sender": "me", "created": "2026-01-01T00:00:00Z", "shown": null}], "next_id": 2}',
        ]
        for content in cases:
            with self.subTest(content=content):
                (self.root / "messages.json").write_text(content, encoding="utf-8")
                with self.assertRaises(ValueError):
                    messages.Messages(self.root)

    def test_history_capped(self):
        first = self.queue.add_drawing(DRAWING)
        for i in range(2, messages.KEEP_SHOWN + 2):
            self.queue.add_text(f"message {i}")
        waiting = self.queue.add_text("waiting")
        for message_id in range(1, messages.KEEP_SHOWN + 2):
            self.queue.shown(message_id)

        records = self.queue.list()
        self.assertEqual(len(records), messages.KEEP_SHOWN + 1)
        self.assertEqual(records[0]["id"], waiting["id"])
        self.assertIsNone(records[0]["shown"])
        self.assertEqual(
            [m["id"] for m in records[1:]],
            list(range(messages.KEEP_SHOWN + 1, 1, -1)),
        )
        self.assertFalse((self.root / "draw" / f"{first['id']}.bin").exists())

        restarted = messages.Messages(self.root)
        self.assertEqual(len(restarted.list()), messages.KEEP_SHOWN + 1)

    def test_failed_save_keeps_memory_and_disk_in_sync(self):
        self.queue.add_text("a")
        self.queue.add_drawing(DRAWING)
        self.queue.shown(1)
        state_before = (self.root / "messages.json").read_bytes()
        records_before = self.queue.list()
        original_write = messages._write_atomic

        def fail_state_write(path, data):
            if Path(path) == self.queue.state_path:
                raise OSError("disk full")
            original_write(path, data)

        with mock.patch.object(messages, "_write_atomic", side_effect=fail_state_write):
            with self.assertRaises(OSError):
                self.queue.add_text("b")
            self.assertEqual(self.queue.list(), records_before)
            with self.assertRaises(OSError):
                self.queue.add_drawing(bytes(messages.DRAWING_BYTES))
            self.assertEqual(
                sorted(p.name for p in (self.root / "draw").iterdir()), ["2.bin"]
            )
            with self.assertRaises(OSError):
                self.queue.shown(2)
            with self.assertRaises(OSError):
                self.queue.delete(2)

        self.assertEqual((self.root / "messages.json").read_bytes(), state_before)
        self.assertEqual(self.queue.list(), records_before)
        self.assertTrue((self.root / "draw" / "2.bin").exists())
        record, body = self.queue.next()
        self.assertEqual(record["id"], 2)
        self.assertEqual(body, DRAWING)
        self.assertEqual(self.queue.add_text("b")["id"], 3)

    def test_picture_and_night(self):
        self.assertEqual(self.queue.add_text("morning")["art"], "sit")
        urgent = self.queue.add_text("hned", "heart", True)
        self.assertEqual(self.queue.next()[1], "morning".encode())
        self.assertEqual(self.queue.next(night=True)[0]["id"], urgent["id"])
        self.queue.shown(urgent["id"])
        self.assertIsNone(self.queue.next(night=True))
        with self.assertRaises(ValueError):
            self.queue.add_text("x", "pes")
        with self.assertRaises(ValueError):
            self.queue.add_text("x", background="space")
        for minutes in (0, 1441, True, None, "60", 1.5):
            with self.assertRaises(ValueError):
                self.queue.add_text("x", minutes=minutes)
        self.assertEqual(self.queue.add_drawing(b"x" * messages.DRAWING_BYTES, minutes=480)["minutes"], 480)

    def test_pictures_match_scene(self):
        scene = json.loads((Path(__file__).parent.parent / "tools/scene.json").read_text(encoding="utf-8"))
        self.assertEqual(tuple(a["sprite"] for a in scene["art"]), messages.ART)
        self.assertEqual(tuple(b["name"] for b in scene["backgrounds"]), messages.BACKGROUNDS)

    def test_troll_mode_survives_restart(self):
        self.assertFalse(self.queue.troll)
        self.queue.set_troll(True)
        self.queue.add_text("ahoj")
        self.assertTrue(messages.Messages(self.root).troll)

    def test_clear(self):
        shown = self.queue.add_text("first")["id"]
        self.queue.shown(shown)
        drawing = self.queue.add_drawing(bytes(messages.DRAWING_BYTES))["id"]
        self.queue.set_troll(True)
        self.queue.clear()
        self.assertEqual([m["id"] for m in self.queue.list()], [shown])
        self.assertFalse((self.root / "draw" / f"{drawing}.bin").exists())
        self.assertIsNone(self.queue.next())
        again = messages.Messages(self.root)
        self.assertEqual((again.cleared, again.troll), (drawing, False))
        self.assertGreater(again.add_text("new")["id"], again.cleared)

    def test_records_without_picture_still_load(self):
        self.queue.add_text("old")
        path = self.root / "messages.json"
        raw = json.loads(path.read_text(encoding="utf-8"))
        for record in raw["messages"]:
            del record["art"], record["now"], record["background"], record["minutes"]
        del raw["troll"], raw["cleared"]
        path.write_text(json.dumps(raw), encoding="utf-8")
        self.assertEqual(messages.Messages(self.root).list()[0]["art"], "sit")


class MoodTests(unittest.TestCase):
    def test_mood_follows_the_last_shown_message(self):
        with tempfile.TemporaryDirectory() as tmp:
            queue = messages.Messages(Path(tmp))
            self.assertEqual(queue.mood(), "")
            queue.add_text("Hello", minutes=60)
            now = datetime.now(timezone.utc)
            self.assertEqual(queue.mood(now + timedelta(days=9)), "")  # not shown yet
            queue.shown(1)
            for later, mood in ((timedelta(minutes=5), "happy"), (timedelta(minutes=69), "happy"),
                                (timedelta(minutes=72), ""), (timedelta(hours=47), ""), (timedelta(hours=49), "sad")):
                self.assertEqual(queue.mood(now + later), mood, later)
            queue.add_text("I am here", minutes=1)
            queue.shown(2)
            self.assertEqual(queue.mood(now + timedelta(minutes=5)), "happy")


if __name__ == "__main__":
    unittest.main()
