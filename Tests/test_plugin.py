"""Processor and editor tests. Run python Tests/build.py first."""
import ctypes as ct
import unittest

import numpy as np

from keysnap import FP, ROOT, cents, note_to_hz, peak, pointer, sine, stereo

DLL = ROOT / "cmake-build-presto-clang-release/KeySnapPluginApi.dll"
RATE = 48000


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

    def test_key_mask_without_audio(self):
        with Plugin(scale=3) as p:
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 0b001010010101)
            p.set(mode=1)
            self.assertEqual(Plugin.api.kp_target_mask(p.handle), 0)


if __name__ == "__main__":
    unittest.main()
