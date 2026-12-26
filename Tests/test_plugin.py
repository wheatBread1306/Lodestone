"""Processor and editor tests. Run python Tests/build.py first."""
import ctypes as ct
import os
import pathlib
import re
import struct
import sys
import tempfile
import time
import unittest

import numpy as np

from lodestone import FP, ROOT, cents, note_to_hz, peak, pointer, sine, stereo

DLL = ROOT / "cmake-build-presto-clang-release/LodestonePluginApi.dll"
RATE = 48000
os.environ["LODESTONE_GPU"] = "0"      # no window
_presets = tempfile.TemporaryDirectory()
os.environ["LODESTONE_PRESETS"] = _presets.name     # keep out of the real Documents folder


def _load():
    api = ct.CDLL(str(DLL))
    host = ct.c_void_p
    for name, result, arguments in (
            ("kp_create", host, [ct.c_double, ct.c_int, ct.c_int, ct.c_int]),
            ("kp_destroy", None, [host]),
            ("kp_latency", ct.c_int, [host]),
            ("kp_target_mask", ct.c_int, [host]),
            ("kp_set", None, [host, ct.c_char_p, ct.c_float]),
            ("kp_get", ct.c_float, [host, ct.c_char_p]),
            ("kp_midi", None, [host, ct.c_char_p, ct.c_int, ct.c_int]),
            ("kp_process", None, [host, ct.POINTER(FP), ct.c_int, ct.c_int, ct.c_int]),
            ("kp_text", None, [host, ct.c_char_p, ct.c_float, ct.c_char_p, ct.c_int]),
            ("kp_value", ct.c_float, [host, ct.c_char_p, ct.c_char_p]),
            ("kp_set_contour", None, [host, ct.c_int, FP, ct.c_int]),
            ("kp_get_contour", ct.c_int, [host, ct.c_int, FP]),
            ("kp_load_contour_text", None, [host, ct.c_char_p, ct.c_char_p]),
            ("kp_mouse", None, [host, *[ct.c_float] * 4, ct.c_int, ct.c_int]),
            ("kp_type", None, [host, ct.c_char_p]),
            ("kp_close_menus", ct.c_int, []),
            ("kp_choose_in_menu", ct.c_int, [ct.c_int]),
            ("kp_snapshot_menu", ct.c_int, [ct.c_char_p, ct.c_float, ct.c_int]),
            ("kp_close_editor", None, [host]),
            ("kp_editor_width", ct.c_int, [host]),
            ("kp_editor_height", ct.c_int, [host]),
            ("kp_snapshot", None, [host, ct.c_char_p, ct.c_float]),
            ("kp_copy_state", None, [host, host]),
            ("kp_set_state", None, [host, ct.c_char_p, ct.c_int]),
            ("kp_get_state", ct.c_int, [host, ct.c_char_p, ct.c_int]),
            ("kp_preset_can_overwrite", ct.c_int, [host]),
            ("kp_preset_path", None, [host, ct.c_char_p, ct.c_int]),
            ("kp_preset_folder", None, [host, ct.c_char_p]),
            ("kp_preset_factory_written", ct.c_int, [host]),
            ("kp_preset_copy_own", None, [ct.c_char_p, ct.c_char_p]),
            ("kp_preset_save", ct.c_int, [host, ct.c_char_p]),
            ("kp_preset_load", ct.c_int, [host, ct.c_char_p]),
            ("kp_preset_init", None, [host]),
            ("kp_preset_name", None, [host, ct.c_char_p, ct.c_int])):
        function = getattr(api, name)
        function.restype, function.argtypes = result, arguments
    return api


class Plugin:
    api = None

    def __init__(self, rate=RATE, main=2, sidechain=0, **values):
        Plugin.api = Plugin.api or _load()
        self.main = main
        self.handle = self.api.kp_create(rate, 512, main, sidechain)
        if not self.handle:
            raise ValueError("unsupported layout")
        self.set(**values)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.api.kp_destroy(self.handle)
        self.handle = None

    def set(self, **values):
        for name, value in values.items():
            self.api.kp_set(self.handle, name.encode(), value)

    def get(self, name):
        return self.api.kp_get(self.handle, name.encode())

    def text(self, name, value):
        out = ct.create_string_buffer(64)
        self.api.kp_text(self.handle, name.encode(), value, out, 64)
        return out.value.decode()

    def drag(self, start, end, clicks=1, right=0):
        self.api.kp_mouse(self.handle, *start, *end, clicks, right)

    def hover(self, at):
        self.drag(at, at, clicks=0)

    def click(self, at):
        self.drag(at, at)

    def double_click(self, at):
        self.drag(at, at, clicks=2)

    def right_click(self, at):
        self.drag(at, at, right=1)

    def type(self, text):
        self.api.kp_type(self.handle, text.encode())

    def snapshot(self, path, scale=1.0):
        self.api.kp_snapshot(self.handle, str(path).encode(), scale)

    def preset_name(self):
        out = ct.create_string_buffer(256)
        self.api.kp_preset_name(self.handle, out, 256)
        return out.value.decode()

    def set_contour(self, stage, points):
        points = np.array(points, np.float32)
        self.api.kp_set_contour(self.handle, stage, pointer(points), len(points))

    def contour(self, stage):
        out = np.zeros((16, 2), np.float32)
        return out[:self.api.kp_get_contour(self.handle, stage, pointer(out))].copy()

    def process(self, x, midi=(), bypassed=False, block=512):
        """x: main, then sidechain channels. midi: (position, bytes). Returns the main output."""
        y = np.array(x, dtype=np.float32, order="C")
        for start in range(0, y.shape[1], block):
            count = min(block, y.shape[1] - start)
            for position, data in midi:
                if start <= position < start + count:
                    self.api.kp_midi(self.handle, data, len(data), position - start)
            channels = (FP * len(y))(*(pointer(c, start) for c in y))
            self.api.kp_process(self.handle, channels, len(y), count, int(bypassed))
        return y[:self.main]


# Positions in the 900 x 560 editor
TAB = {"Snap": (207, 32), "Tone": (270, 32)}
HEADING = {"Gate": (66, 400), "Comp": (276, 400), "Sat": (650, 400)}
KEY = [44 + 836 * (n + 0.5) / 12 for n in range(12)]


def graph(hz, level, stage="Comp"):
    """Position of a contour level in the Tone graph."""
    top, height = (154, 180) if stage == "Comp" else (64, 270)
    return 44 + 836 * np.log10(hz / 20) / 3, top + height * (0.5 - level / 96)


def note_on(note):
    return bytes((0x90, note, 100))


def note_off(note):
    return bytes((0x80, note, 0))


def pump():
    """Dispatches pending window messages."""
    message = ct.create_string_buffer(64)
    for _ in range(20):
        while ct.windll.user32.PeekMessageW(message, None, 0, 0, 1):
            ct.windll.user32.DispatchMessageW(message)
        time.sleep(0.005)


class PluginTest(unittest.TestCase):
    def test_latency_and_layouts(self):
        for rate, latency in ((44100, 4096), (96000, 8192), (192000, 16384)):
            with Plugin(rate) as p:
                self.assertEqual(Plugin.api.kp_latency(p.handle), latency)
        for main, sidechain in ((1, 0), (1, 1), (1, 2), (2, 0), (2, 1), (2, 2)):
            with Plugin(main=main, sidechain=sidechain):
                pass

    def test_quality_changes_the_latency(self):
        x = np.random.default_rng(1).uniform(-1, 1, (2, 20000)).astype(np.float32)
        for rate, live in ((44100, 512), (96000, 1024), (192000, 2048)):
            with Plugin(rate, amount=0) as p:
                for quality, latency in ((1, live), (0, live * 8), (1, live)):
                    p.set(quality=quality)
                    self.assertEqual(Plugin.api.kp_latency(p.handle), latency)
                    y = p.process(x)
                    if latency < 10000:
                        np.testing.assert_allclose(y[:, latency:], x[:, :-latency], atol=1e-6)

    def test_live_bypass(self):
        x = np.random.default_rng(1).uniform(-1, 1, (2, 40000)).astype(np.float32)
        with Plugin(quality=1, compOn=1, compThreshold=-60) as p:
            p.process(x)
            y = p.process(x, bypassed=True)
        np.testing.assert_array_equal(y[:, 8192:], x[:, 8192 - 512:-512])

    def test_bypass_is_delayed_input(self):
        x = np.random.default_rng(1).uniform(-1, 1, (2, 40000)).astype(np.float32)
        with Plugin(amount=100, compOn=1, compThreshold=-60, output=6) as p:
            p.process(x)
            y = p.process(x, bypassed=True)
        np.testing.assert_array_equal(y[:, 8192:], x[:, 4096:-4096])     # skips the bypass crossfade

    def test_bypass_ignores_delta(self):
        x = np.random.default_rng(1).uniform(-1, 1, (2, 40000)).astype(np.float32)
        with Plugin(gateOn=1, gateThreshold=-40, delta=1) as p:
            p.process(x)
            y = p.process(x, bypassed=True)
        np.testing.assert_array_equal(y[:, 8192:], x[:, 4096:-4096])

    def test_delta_of_a_stage_that_is_off_does_nothing(self):
        x = np.random.default_rng(1).uniform(-0.1, 0.1, (2, 40000)).astype(np.float32)
        settings = dict(gateThreshold=-30, compThreshold=-60, satDrive=20)
        for delta, name in ((1, "gateOn"), (2, "compOn"), (3, "satOn")):
            outputs = []
            for value in (delta, 0):
                with Plugin(**settings, **{name: 0}, delta=value) as p:
                    outputs.append(p.process(x))
            np.testing.assert_array_equal(*outputs, name)
            self.assertGreater(np.abs(outputs[0]).max(), 0.001)

    def test_gate_switch(self):
        x = np.random.default_rng(1).uniform(-0.1, 0.1, (2, 40000)).astype(np.float32)
        outputs = []
        for settings in (dict(gateThreshold=-30), dict(), dict(gateThreshold=-30, gateOn=1)):
            with Plugin(amount=0, **settings) as p:
                outputs.append(p.process(x))
        np.testing.assert_array_equal(outputs[0], outputs[1])
        self.assertGreater(np.abs(outputs[2] - outputs[1]).max(), 0.01)

    def test_bypass_switches_smoothly(self):
        x = np.full((2, 20480), 0.5, np.float32)
        with Plugin(output=-24) as p:
            y = np.concatenate([p.process(x), p.process(x, bypassed=True), p.process(x)], axis=1)
        self.assertLess(np.abs(np.diff(y[:, 10000:])).max(), 0.001)

    def test_notes_are_tracked_during_bypass(self):
        x = stereo(sine(note_to_hz(61), RATE, 1, 0.5))
        with Plugin(mode=1) as p:
            p.process(x, midi=[(0, note_on(60))])
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 1)
            p.process(x, midi=[(100, note_off(60))], bypassed=True)
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 0)

    def test_midi_position_does_not_depend_on_blocks(self):
        x = stereo(sine(note_to_hz(61), RATE, 1, 0.5))
        midi = [(9000, note_on(60)), (9500, b"\xf0" + bytes(40) + b"\xf7"), (30000, note_off(60))]
        outputs = []
        for block in (64, 1000, 48000):
            with Plugin(mode=1) as p:
                outputs.append(p.process(x, midi=midi, block=block))
        np.testing.assert_array_equal(outputs[0], outputs[1])
        np.testing.assert_array_equal(outputs[0], outputs[2])
        self.assertLess(abs(cents(peak(outputs[0][0, 16000:28000], RATE)[0], note_to_hz(60))), 2.0)

    def test_sidechain_is_the_second_bus(self):
        f = 100 * RATE / 4096
        quiet, loud = sine(f, RATE, 2, 0.01), sine(f, RATE, 2, 1.0)
        settings = dict(amount=0, compOn=1, compSidechain=1, compThreshold=-30, compRatio=20)
        with Plugin(sidechain=2, **settings) as p:
            y = p.process(np.stack([quiet, quiet, loud, np.zeros_like(loud)]))     # left only
        self.assertLess(np.abs(y[0, -9000:]).max(), 0.001)
        self.assertAlmostEqual(np.abs(y[1, -9000:]).max(), 0.01, delta=1e-4)
        with Plugin(sidechain=1, **settings) as p:
            y = p.process(np.stack([quiet, quiet, loud]))                          # mono applies to both
        self.assertLess(np.abs(y[:, -9000:]).max(), 0.001)

    def test_non_finite_is_silenced_and_recovers(self):
        x = stereo(sine(note_to_hz(61), RATE, 3, 0.5))
        x[0, 20000] = np.nan
        with Plugin(mode=1) as p:
            y = p.process(x, midi=[(0, note_on(60))])
        self.assertTrue(np.isfinite(y).all())
        self.assertLess(abs(cents(peak(y[0, 60000:], RATE)[0], note_to_hz(60))), 1.0)     # held notes survive

    def test_state_round_trip(self):
        values = dict(quality=1, mode=1, root=7, scale=3, rangeLow=100, amount=40, gateThreshold=-50, compOn=1, compRatio=8, output=-6)
        with Plugin(**values) as a, Plugin() as b:
            Plugin.api.kp_copy_state(a.handle, b.handle)
            self.assertEqual(Plugin.api.kp_latency(b.handle), 512)
            for name, value in values.items():
                self.assertAlmostEqual(b.get(name), value, delta=abs(value) * 1e-3 + 1e-3)

    def test_minus_infinity(self):
        with Plugin() as p:
            self.assertEqual(p.text("gateThreshold", -120), "-inf")
            self.assertEqual(p.text("gateThreshold", -119), "-119.0")
            self.assertEqual(Plugin.api.kp_value(p.handle, b"gateThreshold", b"-inf"), -120)
            self.assertAlmostEqual(Plugin.api.kp_value(p.handle, b"gateThreshold", b"-60"), -60, delta=1e-3)

    def test_one_decimal_place(self):
        ranges = dict(rangeLow=(20, 20000), rangeHigh=(20, 20000), amount=(0, 100), gateThreshold=(-119, 0), compThreshold=(-80, 0),
                      compRatio=(1, 20), compAttack=(1, 200), compRelease=(10, 1000), compMakeup=(0, 24), satDrive=(0, 48),
                      satLevel=(-48, 0), mix=(0, 100), output=(-24, 12))
        with Plugin() as p:
            for name, (low, high) in ranges.items():
                for value in [low, high, *np.random.default_rng(1).uniform(low, high, 50), *([0.0, -0.03] if low < 0 < high else [])]:
                    p.set(**{name: value})
                    got = p.get(name)
                    self.assertAlmostEqual(got, round(got, 1), delta=1e-6 + abs(got) * 2.5e-7, msg=name)     # float error
                    self.assertAlmostEqual(got, value, delta=0.051 + abs(value) * 2e-6, msg=name)
                    self.assertEqual(p.text(name, got), f"{abs(got) if got == 0 else got:.1f}")

    def test_unreadable_text(self):
        with Plugin() as p:
            for text, expected in ((b"nan", 0), (b"inf", 0), (b"abc", 0), (b"", 0), (b"-12.5 dB", -12.5), (b" 6", 6)):
                self.assertAlmostEqual(Plugin.api.kp_value(p.handle, b"output", text), expected, delta=1e-3)
            self.assertAlmostEqual(Plugin.api.kp_value(p.handle, b"amount", b"nan"), 0)

    def test_contours_are_saved(self):
        lines = {0: [(0, -48), (1, 48)], 1: [(0, 1.5), (0.25, -12.345), (0.25, 7), (1, 0)],
                 2: [(i / 15, i - 7) for i in range(16)]}
        with Plugin(satShape=3, satLevel=-12, satDrive=40) as a, Plugin() as b:
            for stage, points in lines.items():
                a.set_contour(stage, points)
            Plugin.api.kp_copy_state(a.handle, b.handle)
            for stage, points in lines.items():
                np.testing.assert_allclose(b.contour(stage), points, atol=1e-3)
            self.assertEqual((b.get("satShape"), round(b.get("satLevel")), round(b.get("satDrive"))), (3, -12, 40))
            x = np.random.default_rng(4).uniform(-0.5, 0.5, (2, 20000)).astype(np.float32)
            for p in (a, b):
                p.set(satOn=1, compOn=1, compThreshold=-40)
            np.testing.assert_allclose(a.process(x), b.process(x), atol=1e-4)

    def test_broken_or_missing_contours(self):
        flat = [(0, 0), (1, 0)]
        for text, expected in ((b"", flat), (b"abc", flat), (b"0:nan;1:5", [(0, 0), (1, 5)]), (b"0:-inf;1:1e999", [(0, 0), (1, 0)]),
                               (b"0.4:99;0.6:1;0.2:2;0.9:-99", [(0, 48), (0.6, 1), (0.6, 2), (1, -48)]),
                               (b";".join([b"0:0"] * 40), [(0, 0)] * 15 + [(1, 0)])):
            with Plugin() as p, self.subTest(text=text):
                p.set_contour(1, [(0, 9), (1, 9)])
                Plugin.api.kp_load_contour_text(p.handle, b"compContour", text)
                np.testing.assert_allclose(p.contour(1), expected, atol=1e-3)

    def test_key_mask_without_audio(self):
        with Plugin(scale=3) as p:
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 0b001010010101)
            p.set(mode=1)
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 0)


def shown_stage(p):
    """On the Tone page. The panel of the shown stage is lighter."""
    from PIL import Image
    with tempfile.TemporaryDirectory() as folder:
        p.snapshot(f"{folder}/x.png")
        with Image.open(f"{folder}/x.png") as image:
            columns = [image.convert("RGB").getpixel((x, 500))[0] for x in (34, 244, 622)]
    assert columns.count(max(columns)) == 1, columns
    return columns.index(max(columns))


class EditorTest(unittest.TestCase):

    def tone(self, **values):
        p = Plugin(**values)
        self.addCleanup(p.__exit__)
        p.click(TAB["Tone"])
        p.click(HEADING["Comp"])
        return p

    def assertPoints(self, plugin, stage, expected):
        got = [(20 * 1000 ** x, y) for x, y in plugin.contour(stage)]
        self.assertEqual(len(got), len(expected), got)
        for (hz, level), (wanted_hz, wanted_level) in zip(got, expected):
            self.assertAlmostEqual(hz / wanted_hz, 1, delta=0.01)
            self.assertAlmostEqual(level, wanted_level, delta=0.3)

    def test_points(self):
        p = self.tone(compThreshold=-48)
        p.double_click(graph(200, 20))                                  # off the line
        p.drag(graph(632.5, 15), graph(2000, -20))                      # on the line: press and drag
        self.assertPoints(p, 1, [(20, 0), (200, 20), (2000, -20), (20000, 0)])
        p.click(graph(632.5, 0))                                        # a click also adds
        self.assertPoints(p, 1, [(20, 0), (200, 20), (632.5, 0), (2000, -20), (20000, 0)])
        p.drag(graph(632.5, 0), graph(9000, 5))                         # stops at the neighbour
        self.assertPoints(p, 1, [(20, 0), (200, 20), (2000, 5), (2000, -20), (20000, 0)])
        p.right_click(graph(200, 20))
        p.right_click(graph(21, 0))                                     # end points stay
        self.assertPoints(p, 1, [(20, 0), (2000, 5), (2000, -20), (20000, 0)])
        p.drag(graph(21, 0), graph(300, -90))                           # vertical only, stops at -48 dB
        self.assertPoints(p, 1, [(20, -48), (2000, 5), (2000, -20), (20000, 0)])
        self.assertAlmostEqual(p.get("compThreshold"), -48, delta=0.01)

    def test_end_points_reset(self):
        p = self.tone()
        for reset in (p.right_click, p.double_click):
            p.drag(graph(21, 0), graph(21, -20))
            p.drag(graph(19000, 0), graph(19000, 30))
            self.assertPoints(p, 1, [(20, -20), (20000, 30)])
            reset(graph(21, -20))
            self.assertPoints(p, 1, [(20, 0), (20000, 30)])
            reset(graph(19000, 30))
            self.assertPoints(p, 1, [(20, 0), (20000, 0)])

    def test_threshold_and_line_are_independent(self):
        p = self.tone(compThreshold=-40)
        p.drag(graph(500, 0), graph(500, 20))
        self.assertPoints(p, 1, [(20, 0), (500, 20), (20000, 0)])
        before = p.contour(1)
        p.drag((300, 438), (340, 438))
        self.assertAlmostEqual(p.get("compThreshold"), -24, delta=0.2)
        np.testing.assert_array_equal(p.contour(1), before)
        p.drag(graph(500, 20), graph(500, 10))
        self.assertPoints(p, 1, [(20, 0), (500, 10), (20000, 0)])

    def test_threshold_moves_nothing_in_the_graph(self):
        from PIL import Image
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            for stage, names in (("Gate", ["gateThreshold"]), ("Comp", ["compThreshold"]), ("Sat", ["satDrive"])):
                pictures = []
                for value in (0.2, 0.8):
                    low, high = dict(gateThreshold=(-120, 0), compThreshold=(-80, 0), satDrive=(0, 48))[names[0]]
                    p = self.tone(**{names[0]: low + (high - low) * value})
                    p.click(HEADING[stage])
                    p.double_click(graph(500, 12, stage))
                    path = f"{folder}/{stage}{value}.png"
                    p.snapshot(path)
                    with Image.open(path) as image:
                        pictures.append(np.array(image.convert("RGB"))[44:372])
                np.testing.assert_array_equal(*pictures, stage)

    def test_at_most_16_points(self):
        p = self.tone(compThreshold=-48)
        for i in range(20):
            p.double_click(graph(30 * 1.35 ** i, 25 - 50 * (i % 2)))
        self.assertEqual(len(p.contour(1)), 16)

    def test_reduction_area_adds_no_points(self):
        p = self.tone()
        p.double_click((400, 100))
        self.assertEqual(len(p.contour(1)), 2)

    def test_selecting_a_stage(self):
        p = self.tone(gateThreshold=-48)
        p.click(HEADING["Sat"])
        p.double_click(graph(200, 40, "Sat"))                                  # Sat is limited to 24 dB
        self.assertPoints(p, 2, [(20, 0), (200, 24), (20000, 0)])
        p.click(HEADING["Gate"])
        p.double_click(graph(200, -30, "Gate"))
        self.assertPoints(p, 0, [(20, 0), (200, -30), (20000, 0)])
        p.click(graph(120, 24 * np.log10(6), "Gate"))                           # other stages' contours are not hit
        p.click(graph(2000, 0, "Gate"))
        self.assertEqual([len(p.contour(s)) for s in range(3)], [3, 2, 3])
        p.double_click(graph(2000, -40, "Gate"))
        self.assertEqual([len(p.contour(s)) for s in range(3)], [4, 2, 3])

    def opened(self, **values):
        p = Plugin(**values)
        self.addCleanup(p.__exit__)
        p.click(TAB["Tone"])
        return p

    def test_opens_the_first_stage_that_is_on(self):
        for values, stage in ((dict(), 0), (dict(satOn=1), 2), (dict(compOn=1, satOn=1), 1), (dict(gateOn=1, satOn=1), 0)):
            self.assertEqual(shown_stage(self.opened(**values)), stage, values)

    def test_opens_the_stage_chosen_in_this_instance(self):
        p = self.opened(compOn=1)
        p.api.kp_close_editor(p.handle)
        p.set(compOn=0, satOn=1)                                        # nothing was chosen yet
        p.click(TAB["Tone"])
        self.assertEqual(shown_stage(p), 2)
        p.click(HEADING["Comp"])
        p.api.kp_close_editor(p.handle)
        p.click(TAB["Tone"])
        self.assertEqual(shown_stage(p), 1)
        self.assertEqual(shown_stage(self.opened(satOn=1)), 2)           # other instances are not affected

    def test_switching_a_stage_does_not_move_the_view(self):
        p = self.opened(compOn=1, satOn=1)
        p.set(compOn=0)
        self.assertEqual(shown_stage(p), 1)

    def test_switches(self):
        p = self.tone()
        self.assertEqual(p.get("gateOn"), 0)
        p.click((108, 398))
        self.assertEqual(p.get("gateOn"), 1)
        for x, wanted in ((190, 1), (568, 2), (866, 3), (866, 0)):      # only one at a time
            p.click((x, 398))
            self.assertEqual(p.get("delta"), wanted)

    def test_values(self):
        p = self.tone(compThreshold=-40, satOn=0)
        p.drag((300, 438), (300, 418))                                  # vertical works too
        self.assertAlmostEqual(p.get("compThreshold"), -32, delta=0.2)
        p.double_click((300, 438))
        self.assertAlmostEqual(p.get("compThreshold"), 0, delta=0.01)
        p.right_click((300, 438))
        p.type("-12.5\r")
        self.assertAlmostEqual(p.get("compThreshold"), -12.5, delta=0.01)
        p.right_click((300, 438))
        p.type("-70\x1b")                                               # Esc cancels
        self.assertAlmostEqual(p.get("compThreshold"), -12.5, delta=0.01)
        p.click((685, 398))
        self.assertEqual(p.get("satOn"), 1)
        p.click((857, 500))
        self.assertEqual(p.get("satShape"), 4)

    def test_points_have_one_decimal(self):
        p = self.tone(compThreshold=-48)
        for y in range(70, 330, 37):
            p.double_click((graph(30 + y, 0)[0], y))
        p.drag(graph(30 + 70, 0)[:1] + (73,), graph(30 + 70, 0)[:1] + (90,))
        for _, level in p.contour(1):
            self.assertAlmostEqual(level, round(float(level), 1), delta=1e-5)

    def test_range_handles(self):
        p = self.tone()
        p.drag((44, 340), graph(200, 0)[:1] + (340,))
        self.assertAlmostEqual(p.get("rangeLow") / 200, 1, delta=0.02)
        p.drag((880, 340), graph(5000, 0)[:1] + (340,))
        self.assertAlmostEqual(p.get("rangeHigh") / 5000, 1, delta=0.02)
        p.double_click(graph(200, 0)[:1] + (340,))
        self.assertAlmostEqual(p.get("rangeLow"), 20, delta=0.01)

    @unittest.skipUnless(sys.platform == "win32", "pumps Windows messages")
    def test_logo_and_name_change_the_size(self):
        with Plugin() as p:
            size = lambda: (p.api.kp_editor_width(p.handle), p.api.kp_editor_height(p.handle))
            for beside in ((175, 32), (3, 32)):
                p.click(beside)
                self.assertEqual(p.api.kp_close_menus(), 0)
            self.assertEqual(size(), (900, 560))
            p.click((21, 32))                                           # logo
            self.assertEqual(p.api.kp_choose_in_menu(1), 1)
            pump()
            self.assertEqual(size(), (675, 420))
            p.click((75, 24))                                           # name
            self.assertEqual(p.api.kp_choose_in_menu(2), 1)
            pump()
            self.assertEqual(size(), (900, 560))

    @unittest.skipUnless(sys.platform == "win32", "pumps Windows messages")
    def test_about_covers_the_editor_until_clicked(self):
        with Plugin() as p:
            p.click((21, 32))
            self.assertEqual(p.api.kp_choose_in_menu(-1), 1)
            pump()
            p.click((58, 520))                                          # closes it, no key menu
            self.assertEqual(p.api.kp_close_menus(), 0)
            p.click((58, 520))
            self.assertEqual(p.api.kp_close_menus(), 1)

    @unittest.skipUnless(sys.platform == "win32", "pumps Windows messages")
    def test_logos_are_drawn_at_every_size(self):
        from PIL import Image
        def drawn(p, x, y, side):
            s = p.api.kp_editor_width(p.handle) / 900
            with tempfile.TemporaryDirectory() as folder:
                p.snapshot(f"{folder}/x.png")
                with Image.open(f"{folder}/x.png") as image:
                    area = image.convert("RGB").crop([round(v * s) for v in (x, y, x + side, y + side)])
            return max(high - low for low, high in area.getextrema()) > 40
        widths = set()
        for change in range(-220, 420, 27):
            with Plugin() as p:
                p.drag((895, 555), (895 + change, 555 + change * 560 / 900))
                width = p.api.kp_editor_width(p.handle)
                widths.add(width)
                self.assertTrue(drawn(p, 9.5, 20, 24), width)
                p.click((21 * width / 900, 32 * width / 900))
                self.assertEqual(p.api.kp_choose_in_menu(-1), 1)
                pump()
                self.assertTrue(drawn(p, 402, 112, 96), width)
        self.assertGreater(len(widths), 15)

    def test_snap_page(self):
        with Plugin() as p:
            p.click((KEY[2], 430))
            self.assertEqual(p.get("root"), 2)
            p.click((KEY[6], 380))
            self.assertEqual(p.get("root"), 6)
            p.click((KEY[1], 430))                                      # gap below a black key
            self.assertEqual(p.get("root"), 6)
            p.drag((800, 520), (526, 520))                              # 548 px full range
            self.assertAlmostEqual(p.get("amount"), 50, delta=1)
            p.drag((526, 520), (526, 470))                              # horizontal only
            self.assertAlmostEqual(p.get("amount"), 50, delta=1)
            p.click((308, 520))
            self.assertEqual(p.api.kp_close_menus(), 0)
            p.click((58, 520))
            self.assertEqual(p.api.kp_close_menus(), 1)
            p.click((131, 479))
            self.assertEqual(p.get("mode"), 1)
            p.click((270, 479))
            self.assertEqual(p.get("quality"), 1)
            p.click((210, 479))
            self.assertEqual(p.get("quality"), 0)
            p.click((KEY[0], 430))                                      # ignored in MIDI mode
            self.assertEqual(p.get("root"), 6)
            p.drag((680, 32), (640, 32))
            self.assertAlmostEqual(p.get("mix"), 80, delta=1)


SONG = dict(quality=1, mode=1, root=5, scale=3)
SOUND = dict(rangeLow=100, rangeHigh=5000, amount=42.5, gateOn=0, gateThreshold=-60, compOn=1, compSidechain=1, compThreshold=-33.3,
             compRatio=7.5, compAttack=5, compRelease=321, compMakeup=3, satOn=1, satDrive=12, satShape=3, satLevel=-6, delta=2,
             mix=55.5, output=-4.5)
FACTORY = sorted(f.stem for f in (ROOT / "Source/Presets/Factory").glob("*.lodestone"))
LINES = [[(0, 3), (0.5, -20), (1, 5)], [(0, -48), (1, 48)], [(0, 0), (0.25, 24), (0.75, -24), (1, 1.5)]]


class PresetTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = pathlib.Path(temporary.name).resolve() / "Présets"

    def plugin(self, **values):
        p = Plugin(**values)
        self.addCleanup(p.__exit__)
        p.api.kp_preset_folder(p.handle, str(self.folder).encode())
        return p

    def save(self, p, name):
        return p.api.kp_preset_save(p.handle, str(self.folder / name).encode())

    def load(self, p, name):
        return p.api.kp_preset_load(p.handle, str(self.folder / name).encode())

    def filled(self):
        p = self.plugin(**SONG, **SOUND)
        for stage, line in enumerate(LINES):
            p.set_contour(stage, line)
        return p

    def assertSound(self, p, sound, lines):
        for name, value in sound.items():
            self.assertAlmostEqual(p.get(name), value, delta=1e-3 * max(1, abs(value)), msg=name)
        for stage, line in enumerate(lines):
            np.testing.assert_allclose(p.contour(stage), line, atol=1e-3)

    def test_round_trip_leaves_the_song_settings(self):
        p, q = self.filled(), self.plugin(mode=0, root=2, scale=1)
        self.assertEqual(self.save(p, "Bass/Größe 1.5.lodestone"), 1)
        self.assertEqual(p.preset_name(), "Größe 1.5")
        self.assertEqual(self.load(q, "Bass/Größe 1.5.lodestone"), 1)
        self.assertEqual(q.preset_name(), "Größe 1.5")
        self.assertSound(q, SOUND, LINES)
        self.assertSound(q, dict(mode=0, root=2, scale=1), [])

    def test_loading_opens_a_stage_that_is_on(self):
        p = self.plugin()
        p.click(TAB["Tone"])
        found = {}
        for _ in FACTORY:
            p.click((561, 32))
            found[p.preset_name()] = shown_stage(p)
        self.assertEqual({name: found[name] for name in ("Gate", "Comp", "Sat")}, {"Gate": 0, "Comp": 1, "Sat": 2})

    def test_projects_keep_the_gate_on(self):
        """The gate was on by default up to 1.0.1"""
        p, q = self.plugin(), self.plugin()
        size = p.api.kp_get_state(p.handle, None, 0)
        data = ct.create_string_buffer(size)
        p.api.kp_get_state(p.handle, data, size)
        self.assertIn(b'id="gateOn" value="0.0"', data.raw)             # defaults are saved too
        p.set(gateOn=1)
        p.api.kp_copy_state(p.handle, q.handle)
        self.assertEqual(q.get("gateOn"), 1)

    def test_modified_mark(self):
        p = self.filled()
        self.assertEqual(p.preset_name(), "Init *")
        self.save(p, "A.lodestone")
        self.assertEqual(p.preset_name(), "A")
        p.set(root=7)                                                   # not part of presets
        self.assertEqual(p.preset_name(), "A")
        p.set(mix=20)
        self.assertEqual(p.preset_name(), "A *")
        p.set(mix=SOUND["mix"])
        self.assertEqual(p.preset_name(), "A")
        p.set_contour(0, [(0, 0), (1, 0)])
        self.assertEqual(p.preset_name(), "A *")

    def test_init(self):
        p, fresh = self.filled(), self.plugin()
        p.api.kp_preset_init(p.handle)
        self.assertEqual(p.preset_name(), "Init")
        self.assertSound(p, {name: fresh.get(name) for name in SOUND}, [[(0, 0), (1, 0)]] * 3)
        self.assertSound(p, SONG, [])

    def test_broken_files_change_nothing(self):
        p = self.filled()
        self.save(p, "A.lodestone")
        good = (self.folder / "A.lodestone").read_text(encoding="utf-8")
        for text in ("", "text", "<Other/>", good[:len(good) // 2], good.replace('value="55.5', 'value="nan')):
            (self.folder / "B.lodestone").write_text(text, encoding="utf-8")
            if "nan" not in text:
                self.assertEqual(self.load(p, "B.lodestone"), 0, text[:20])
                self.assertEqual(p.preset_name(), "A")
            else:
                self.load(p, "B.lodestone")
                self.assertTrue(0 <= p.get("mix") <= 100)
                self.load(p, "A.lodestone")
        self.assertEqual(self.load(p, "missing.lodestone"), 0)
        self.assertSound(p, SOUND, LINES)

    def test_missing_items_get_defaults_and_values_are_limited(self):
        p = self.filled()
        (self.folder / "A.lodestone").write_text('<LodestonePreset><PARAM id="mix" value="999"/><PARAM id="root" value="1"/></LodestonePreset>')
        self.assertEqual(self.load(p, "A.lodestone"), 1)
        self.assertEqual((p.get("mix"), p.get("amount"), p.get("root")), (100, self.plugin().get("amount"), 5))

    def test_failed_save(self):
        self.folder.write_text("not a folder")
        p = self.filled()
        self.assertEqual(self.save(p, "A.lodestone"), 0)
        self.assertEqual(p.preset_name(), "Init *")
        self.assertEqual(p.api.kp_preset_factory_written(p.handle), 0)
        self.folder.unlink()
        self.assertEqual(p.api.kp_preset_factory_written(self.plugin().handle), 1)

    def test_own_presets_are_copied_once(self):
        old, new = self.folder / "old", self.folder / "new/Presets"
        copy = lambda: Plugin.api.kp_preset_copy_own(str(old).encode(), str(new).encode())
        files = lambda folder: {f.relative_to(folder).as_posix(): f.read_text() for f in folder.rglob("*") if f.is_file()}
        self.plugin()
        copy()                                                          # nothing to copy
        self.assertFalse(new.exists())
        own = {"User/A.lodestone": "a", "User/Größe/B.lodestone": "b", "Bass/C.lodestone": "c", "D.lodestone": "d"}
        for name, text in {**own, "Factory/Init.lodestone": "i"}.items():
            (old / name).parent.mkdir(parents=True, exist_ok=True)
            (old / name).write_text(text)
        copy()
        self.assertEqual(files(new), own)
        self.assertEqual(len(files(old)), 5)
        (new / "User/A.lodestone").write_text("changed")
        (new / "D.lodestone").unlink()
        copy()
        self.assertEqual(files(new), {**{k: v for k, v in own.items() if k != "D.lodestone"}, "User/A.lodestone": "changed"})

    def test_folders_are_made_and_factory_is_read_only(self):
        p = self.filled()
        self.assertEqual(sorted(str(f.relative_to(self.folder)).replace("\\", "/") for f in self.folder.rglob("*")),
                         sorted(["Factory", "Factory/Init.lodestone", "User", *(f"Factory/{n}.lodestone" for n in FACTORY)]))
        init = (self.folder / "Factory/Init.lodestone").read_bytes()
        for name in ("Factory/Init.lodestone", "Factory/New.lodestone"):
            self.assertEqual(self.save(p, name), 0)
        self.assertEqual((self.folder / "Factory/Init.lodestone").read_bytes(), init)
        self.assertFalse((self.folder / "Factory/New.lodestone").exists())
        self.assertEqual(self.load(p, "Factory/Init.lodestone"), 1)
        self.assertEqual(p.preset_name(), "Init")
        self.assertSound(p, {name: self.plugin().get(name) for name in SOUND}, [[(0, 0), (1, 0)]] * 3)

    def load_state(self, p, xml):
        text = xml.encode()
        data = struct.pack("<II", 0x21324356, len(text)) + text + b"\0"
        p.api.kp_set_state(p.handle, data, len(data))

    def test_bad_numbers_in_a_session(self):
        names = [*SONG, *SOUND]
        for bad in ("nan", "-nan", "inf", "-inf", "1e999", "1e30", "-1e30", "", "x"):
            p = self.plugin()
            self.load_state(p, "<Lodestone>" + "".join(f'<PARAM id="{n}" value="{bad}"/>' for n in names) + "</Lodestone>")
            self.assertTrue(np.isfinite([p.get(n) for n in names]).all(), bad)
            self.assertTrue(0 <= p.get("root") <= 11 and 0 <= p.get("mix") <= 100, bad)
            self.assertTrue(np.isfinite(p.process(stereo(sine(440, RATE, 0.2)))).all(), bad)

    def test_repeated_attributes_in_a_session(self):
        p, q = self.plugin(), self.plugin()
        self.load_state(p, "<Lodestone>" + "".join(f'<PARAM id="{n}" value="1" value="nan"/>' for n in [*SONG, *SOUND]) + "</Lodestone>")
        self.assertEqual([p.get(n) for n in ("root", "scale", "mix")], [1, 1, 1])
        p.api.kp_copy_state(p.handle, q.handle)
        self.assertSound(q, {n: p.get(n) for n in [*SONG, *SOUND]}, [])

    def test_dtd_and_deep_nesting_are_refused(self):
        p = self.filled()
        self.save(p, "A.lodestone")
        outside = self.folder.parent / "outside.dtd"
        outside.write_text('<!ENTITY m "37">')
        deep = "<a>" * 100000 + "</a>" * 100000
        for head, body in ((f'<!DOCTYPE x SYSTEM "{outside}">', '<PARAM id="mix" value="&m;"/>'),
                           ('<!doctype x [<!ENTITY m "37">]>', '<PARAM id="mix" value="&m;"/>'), ("", deep)):
            (self.folder / "B.lodestone").write_text(f"{head}<LodestonePreset>{body}</LodestonePreset>")
            self.assertEqual(self.load(p, "B.lodestone"), 0)
            self.load_state(p, f"{head}<Lodestone>{body}</Lodestone>")
        (self.folder / "B.lodestone").write_text("<LodestonePreset/>" + " " * (1 << 20))
        self.assertEqual(self.load(p, "B.lodestone"), 0)
        self.assertSound(p, {**SONG, **SOUND}, LINES)

    def test_a_session_does_not_choose_what_save_overwrites(self):
        p = self.plugin()
        for path, allowed in (("User/A.lodestone", 1), ("A.lodestone", 1), ("User/A.txt", 0), ("Factory/A.lodestone", 0),
                              ("../A.lodestone", 0), ("User/../../A.lodestone", 0), (str(self.folder.parent / "A.lodestone"), 0)):
            self.load_state(p, f'<Lodestone preset="{path}"/>')
            self.assertEqual(p.api.kp_preset_can_overwrite(p.handle), allowed, path)
            self.assertEqual(p.preset_name(), "A")
        self.save(p, "../B.lodestone")                                  # chosen by the user
        self.assertEqual(p.api.kp_preset_can_overwrite(p.handle), 1)

    def test_factory_presets(self):
        p = self.plugin(**SONG)
        self.assertGreater(len(FACTORY), 0)
        rng = np.random.default_rng(0)
        noise = np.repeat(rng.normal(0, 0.1, (1, RATE)), 2, axis=0)
        for name in FACTORY:
            with self.subTest(name):
                source = (ROOT / f"Source/Presets/Factory/{name}.lodestone").read_bytes()
                self.assertEqual((self.folder / f"Factory/{name}.lodestone").read_bytes(), source)
                self.assertEqual(self.load(p, f"Factory/{name}.lodestone"), 1)
                self.assertEqual(p.preset_name(), name)
                self.assertSound(p, {**SONG, "delta": 0}, [])
                items = dict(re.findall(r'id="(\w+)" value="([^"]+)"', source.decode()))
                self.assertEqual(sorted(items), sorted(SOUND))
                self.assertSound(p, {k: float(v) for k, v in items.items()}, [])
                y = p.process(noise)[:, RATE // 2:]
                self.assertLess(abs(10 * np.log10((y ** 2).mean() / 0.01)), 12)

    def test_changed_factory_files_are_kept(self):
        self.plugin()
        file = self.folder / f"Factory/{FACTORY[0]}.lodestone"
        file.write_text("<LodestonePreset/>")
        self.plugin()
        self.assertEqual(file.read_text(), "<LodestonePreset/>")

    def test_project_remembers_the_preset(self):
        p = self.filled()
        self.save(p, "Bass/A.lodestone")
        for change, name in ((SOUND["mix"], "A"), (20, "A *")):
            p.set(mix=change)
            q = self.plugin()
            (self.folder / "Bass/A.lodestone").unlink(missing_ok=True)  # name and sound survive a missing file
            p.api.kp_copy_state(p.handle, q.handle)
            self.assertEqual(q.preset_name(), name)
            self.assertSound(q, {**SONG, **SOUND, "mix": change}, LINES)

    def test_arrows_follow_the_menu_order(self):
        p = self.plugin()
        for i, name in enumerate(("B 10", "B 2", "A/Z", "A/Broken", "User/U")):
            p.set(mix=i)
            self.save(p, name + ".lodestone")
        (self.folder / "A/Broken.lodestone").write_text("x")
        p.api.kp_preset_init(p.handle)
        first = ["Init", *sorted(FACTORY, key=str.lower)]
        order = [*first[first.index("Init") + 1:], "U", "Z", "B 2", "B 10", *first[:first.index("Init") + 1]]
        for at, names in ((561, order), (351, [*order[-2::-1], "Init"])):
            for name in names:
                p.click((at, 32))
                self.assertEqual(p.preset_name(), name)
            p.api.kp_preset_init(p.handle)

    @unittest.skipUnless(sys.platform == "win32", "pumps Windows messages")
    def test_menu(self):
        p = self.plugin()
        for i, name in enumerate(("A", "B")):
            p.set(mix=10 * (i + 1))
            self.save(p, name + ".lodestone")
        p.api.kp_preset_init(p.handle)

        def choose(steps):
            p.click((456, 32))
            self.assertEqual(p.api.kp_choose_in_menu(steps), 1)
            pump()

        choose(2)                                                       # Factory is first, the empty User is skipped
        self.assertEqual((p.preset_name(), round(p.get("mix"))), ("A", 10))
        p.set(mix=70)
        p.click((456, 32))
        p.api.kp_close_menus()
        pump()
        self.assertEqual(p.preset_name(), "A *")


if __name__ == "__main__":
    unittest.main()
