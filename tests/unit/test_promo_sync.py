"""The promo narration and the promo scenes must follow the same durations.

manim, edge-tts, mutagen and ffmpeg are not installed in CI, so they are
replaced by stand-ins that record the timing.
"""
import ast
import builtins
import json
import os
import re
import runpy
import sys
import tempfile
import types
import unittest
from unittest import mock

_PROMO = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "promo")


class TestNarration(unittest.TestCase):
    def test_every_segment_is_padded_to_its_scene(self):
        async def save(filename):
            return None

        tts = types.ModuleType("edge_tts")
        tts.Communicate = lambda *args, **kwargs: types.SimpleNamespace(save=save)
        mp3 = types.ModuleType("mutagen.mp3")
        mp3.MP3 = lambda name: types.SimpleNamespace(info=types.SimpleNamespace(length=3.2))
        modules = {"edge_tts": tts, "mutagen": types.ModuleType("mutagen"), "mutagen.mp3": mp3}

        cwd = os.getcwd()
        with tempfile.TemporaryDirectory() as d:
            os.chdir(d)
            try:
                with mock.patch.dict(sys.modules, modules), \
                        mock.patch("subprocess.run") as run, mock.patch("builtins.print"):
                    runpy.run_path(os.path.join(_PROMO, "generate_audio.py"))
                with open("durations.json") as f:
                    durations = list(json.load(f).values())
            finally:
                os.chdir(cwd)
        command = " ".join(run.call_args.args[0])
        padded = [float(x) for x in re.findall(r"apad=whole_dur=([\d.]+)", command)]
        self.assertEqual(padded, durations)


class TestScenes(unittest.TestCase):
    def _run_scene(self):
        path = os.path.join(_PROMO, "promo_scene.py")
        with open(path, encoding="utf-8") as f:
            tree = ast.parse(f.read())
        manim = types.ModuleType("manim")
        for node in ast.walk(tree):
            if isinstance(node, ast.Name) and not hasattr(builtins, node.id):
                setattr(manim, node.id, mock.MagicMock())
        manim.Paragraph.return_value.scale.return_value.width = 5
        fade_out = object()
        manim.FadeOut = lambda *args: fade_out
        clock, scene_ends = [0.0], []

        class Scene:
            camera = types.SimpleNamespace()

            def play(self, *animations, run_time):
                clock[0] += run_time
                if fade_out in animations:
                    scene_ends.append(round(clock[0], 6))

            def wait(self, duration):
                clock[0] += duration

        manim.Scene = Scene
        with mock.patch.dict(sys.modules, {"manim": manim}):
            module = runpy.run_path(path)
        module["ProductPromo"]().construct()
        return module["DUR"], scene_ends + [round(clock[0], 6)]

    def test_every_scene_lasts_as_long_as_its_narration(self):
        durations, ends = self._run_scene()
        want, total = [], 0
        for name in ("intro", "f1", "f2", "f3", "arch", "cta"):
            total += durations[name]
            want.append(round(total, 6))
        self.assertEqual(ends, want)


if __name__ == "__main__":
    unittest.main()
