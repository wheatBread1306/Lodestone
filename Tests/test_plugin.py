"""Processor and editor tests. Run python Tests/build.py first."""
import ctypes as ct
import os
import unittest

import numpy as np

from keysnap import FP, ROOT, cents, note_to_hz, peak, pointer, sine, stereo

DLL = ROOT / "cmake-build-presto-clang-release/KeySnapPluginApi.dll"
RATE = 48000
os.environ["KEYSNAP_GPU"] = "0"      # no window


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
            ("kp_snapshot", None, [host, ct.c_char_p, ct.c_float]),
            ("kp_copy_state", None, [host, host])):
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

    def click(self, at):
        self.drag(at, at)

    def double_click(self, at):
        self.drag(at, at, clicks=2)

    def right_click(self, at):
        self.drag(at, at, right=1)

    def snapshot(self, path, scale=1.0):
        self.api.kp_snapshot(self.handle, str(path).encode(), scale)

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
HEADING = {"GATE": (230, 446), "COMP": (332, 446), "SAT": (612, 446)}


def spectrum(hz, level):
    return 46 + 834 * np.log10(hz / 20) / 3, 48 + 322 * level / -120


def note_on(note):
    return bytes((0x90, note, 100))


def note_off(note):
    return bytes((0x80, note, 0))


class PluginTest(unittest.TestCase):
    def test_latency_and_layouts(self):
        for rate, latency in ((44100, 4096), (96000, 8192), (192000, 16384)):
            with Plugin(rate) as p:
                self.assertEqual(Plugin.api.kp_latency(p.handle), latency)
        for main, sidechain in ((1, 0), (1, 1), (1, 2), (2, 0), (2, 1), (2, 2)):
            with Plugin(main=main, sidechain=sidechain):
                pass

    def test_bypass_is_delayed_input(self):
        x = np.random.default_rng(1).uniform(-1, 1, (2, 40000)).astype(np.float32)
        with Plugin(amount=100, compOn=1, compThreshold=-60, output=6) as p:
            p.process(x)
            y = p.process(x, bypassed=True)
        np.testing.assert_array_equal(y[:, 8192:], x[:, 4096:-4096])     # skips the bypass crossfade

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
        values = dict(mode=1, root=7, scale=3, rangeLow=100, amount=40, gateThreshold=-50, compOn=1, compRatio=8, output=-6)
        with Plugin(**values) as a, Plugin() as b:
            Plugin.api.kp_copy_state(a.handle, b.handle)
            for name, value in values.items():
                self.assertAlmostEqual(b.get(name), value, delta=abs(value) * 1e-3 + 1e-3)

    def test_minus_infinity(self):
        with Plugin() as p:
            self.assertEqual(p.text("gateThreshold", -120), "-inf")
            self.assertEqual(p.text("gateThreshold", -119), "-119.0")
            self.assertEqual(Plugin.api.kp_value(p.handle, b"gateThreshold", b"-inf"), -120)
            self.assertAlmostEqual(Plugin.api.kp_value(p.handle, b"gateThreshold", b"-60"), -60, delta=1e-3)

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


class EditorTest(unittest.TestCase):

    def assertPoints(self, plugin, stage, expected):
        got = [(20 * 1000 ** x, y) for x, y in plugin.contour(stage)]
        self.assertEqual(len(got), len(expected), got)
        for (hz, level), (wanted_hz, wanted_level) in zip(got, expected):
            self.assertAlmostEqual(hz / wanted_hz, 1, delta=0.01)
            self.assertAlmostEqual(level, wanted_level, delta=0.3)

    def test_points(self):
        with Plugin(compThreshold=-40) as p:
            p.double_click(spectrum(200, -30))
            p.double_click(spectrum(2000, -60))
            p.double_click(spectrum(600, -40))
            self.assertPoints(p, 1, [(20, 0), (200, 10), (600, 0), (2000, -20), (20000, 0)])
            p.drag(spectrum(600, -40), spectrum(900, -20))
            self.assertPoints(p, 1, [(20, 0), (200, 10), (900, 20), (2000, -20), (20000, 0)])
            p.drag(spectrum(900, -20), spectrum(9000, -20))                      # stops at the neighbour
            self.assertPoints(p, 1, [(20, 0), (200, 10), (2000, 20), (2000, -20), (20000, 0)])
            p.right_click(spectrum(200, -30))
            p.right_click(spectrum(20, -40))                                     # end points stay
            self.assertPoints(p, 1, [(20, 0), (2000, 20), (2000, -20), (20000, 0)])
            p.drag(spectrum(20, -40), spectrum(300, -100))                       # vertical only, stops at -48 dB
            self.assertPoints(p, 1, [(20, -48), (2000, 20), (2000, -20), (20000, 0)])
            self.assertAlmostEqual(p.get("compThreshold"), -40, delta=0.01)

    def test_line_drag_moves_the_bar(self):
        with Plugin(compThreshold=-40) as p:
            p.double_click(spectrum(200, -30))
            p.drag(spectrum(20000 / 2 ** 3, -40 + 10 * 3 / np.log2(100)), spectrum(20000 / 2 ** 3, -60 + 10 * 3 / np.log2(100)))
            self.assertAlmostEqual(p.get("compThreshold"), -60, delta=0.1)
            self.assertPoints(p, 1, [(20, 0), (200, 10), (20000, 0)])

    def test_at_most_16_points(self):
        with Plugin(compThreshold=-40) as p:
            for i in range(20):
                p.double_click(spectrum(30 * 1.35 ** i, -20 - 60 * (i % 2)))
            self.assertEqual(len(p.contour(1)), 16)

    def test_saturator_line(self):
        def at(hz, level):
            return spectrum(hz, -60 + level * 60 / 72)
        with Plugin(satDrive=20, compThreshold=-45, gateThreshold=-70) as p:
            p.click(HEADING["SAT"])
            p.double_click(spectrum(200, -45))
            self.assertPoints(p, 2, [(20, 0), (200, -2), (20000, 0)])
            p.drag(at(200, 18), at(400, 80))
            self.assertPoints(p, 2, [(20, 0), (400, 24), (20000, 0)])
            self.assertEqual(len(p.contour(1)), 2)
            p.click(HEADING["GATE"])
            p.double_click(spectrum(200, -30))
            self.assertPoints(p, 0, [(20, 0), (200, 40), (20000, 0)])

    def test_unselected_line_moves_when_dragged(self):
        with Plugin(gateThreshold=-60, compThreshold=-30) as p:
            p.drag(spectrum(500, -60), spectrum(500, -50))
            self.assertAlmostEqual(p.get("gateThreshold"), -50, delta=0.1)
            p.double_click(spectrum(200, -90))
            self.assertEqual([len(p.contour(s)) for s in range(3)], [3, 2, 2])


if __name__ == "__main__":
    unittest.main()
