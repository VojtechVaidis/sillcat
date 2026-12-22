"""Tests for the generated scene files and app icon."""
import json
import struct
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(TOOLS))
import make_scene


def load_scene():
    return json.loads((TOOLS / "scene.json").read_text(encoding="utf-8"))


class SceneTests(unittest.TestCase):
    def test_scene_up_to_date(self):
        for path, text in make_scene.outputs().items():
            self.assertEqual(path.read_text(encoding="utf-8"), text, str(path))

    def test_poses_differ(self):
        sprites = load_scene()["sprites"]
        frames = [tuple(sprites[name]) for name in make_scene.CATS]
        self.assertEqual(len(set(frames)), len(make_scene.CATS))

    def test_poses_fit(self):
        sprites = load_scene()["sprites"]
        for name in make_scene.CATS:
            rows = sprites[name]
            self.assertLessEqual(len(rows[0]), 16, name)
            self.assertLessEqual(len(rows), 14, name)
            self.assertEqual(len({len(row) for row in rows}), 1, name)

    def test_server_knows_every_art(self):
        sys.path.insert(0, str(ROOT / "server"))
        from messages import ART
        self.assertEqual(list(ART), [a["sprite"] for a in load_scene()["art"]])

    def test_icon_size(self):
        data = (ROOT / "server/icon.png").read_bytes()
        self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
        width, height = struct.unpack(">II", data[16:24])
        self.assertEqual((width, height), (512, 512))
        self.assertIn(data[25], (0, 2))  # opaque: greyscale or RGB, no alpha


if __name__ == "__main__":
    unittest.main()
