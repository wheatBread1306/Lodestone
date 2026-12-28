"""ctypes wrapper for LodestoneDsp.dll (Tests/DspApi.cpp)."""
import ctypes as ct
import os
import pathlib

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent
DLL = pathlib.Path(os.environ.get("LODESTONE_DLL", ROOT / "cmake-build-presto-clang-release-dsp/LodestoneDsp.dll"))

FP = ct.POINTER(ct.c_float)
KEY, MIDI = 0, 1
HQ, LIVE = 0, 1
MAJOR, MINOR, HARMONIC_MINOR, MAJOR_PENTATONIC, MINOR_PENTATONIC, CHROMATIC = range(6)
SOFT, TANH, HARD, LINEAR, SINE = range(5)
GATE, COMP, SAT = range(3)
MAX_POINTS = 16
INPUT, OUTPUT, COMP_INPUT, GATE_GAIN, COMP_GAIN = range(5)
MAX_BINS = 8193


class Settings(ct.Structure):
    _fields_ = [("mode", ct.c_int), ("root", ct.c_int), ("scale", ct.c_int),
                ("amount", ct.c_float), ("lowHz", ct.c_float), ("highHz", ct.c_float), ("gateDb", ct.c_float),
                ("compOn", ct.c_int), ("compSidechain", ct.c_int),
                ("compThresholdDb", ct.c_float), ("compRatio", ct.c_float), ("compAttackMs", ct.c_float),
                ("compReleaseMs", ct.c_float), ("compMakeupDb", ct.c_float),
                ("satOn", ct.c_int), ("driveDb", ct.c_float), ("satShape", ct.c_int), ("satLevelDb", ct.c_float),
                ("mix", ct.c_float), ("outputDb", ct.c_float), ("gateDelta", ct.c_int), ("compDelta", ct.c_int),
                ("satDelta", ct.c_int), ("quality", ct.c_int)]


# Everything bypassed
NEUTRAL = dict(mode=KEY, root=0, scale=MAJOR, amount=0.0, lowHz=20.0, highHz=20000.0, gateDb=-120.0,
               compOn=0, compSidechain=0, compThresholdDb=0.0, compRatio=4.0, compAttackMs=20.0, compReleaseMs=150.0,
               compMakeupDb=0.0, satOn=0, driveDb=0.0, satShape=0, satLevelDb=0.0, mix=1.0, outputDb=0.0, gateDelta=0, compDelta=0, satDelta=0, quality=0)


def _load():
    lib = ct.CDLL(str(DLL))
    signatures = {
        "ks_create": (ct.c_void_p, [ct.c_double, ct.c_int]),
        "ks_destroy": (None, [ct.c_void_p]),
        "ks_latency": (ct.c_int, [ct.c_void_p]),
        "ks_flush": (None, [ct.c_void_p]),
        "ks_reset": (None, [ct.c_void_p]),
        "ks_note_on": (None, [ct.c_void_p, ct.c_int]),
        "ks_note_off": (None, [ct.c_void_p, ct.c_int]),
        "ks_held_mask": (ct.c_int, [ct.c_void_p]),
        "ks_settings": (None, [ct.c_void_p, ct.POINTER(Settings)]),
        "ks_contours": (None, [ct.c_void_p, ct.POINTER(ct.c_int), FP]),
        "ks_process": (None, [ct.c_void_p, FP, FP, FP, FP, ct.c_int]),
        "ks_feed_active": (None, [ct.c_void_p, ct.c_int]),
        "ks_feed_read": (ct.c_int, [ct.c_void_p, ct.c_int, FP]),
        "ks_track_peaks": (ct.c_int, [ct.c_void_p, ct.c_int, ct.c_float, ct.c_float, ct.c_float, FP]),
        "ks_tone_levels": (None, [ct.c_void_p, FP]),
        "ks_scale_mask": (ct.c_int, [ct.c_int, ct.c_int]),
        "ks_correction": (ct.c_float, [ct.c_float, ct.c_int]),
        "ks_has_non_finite": (ct.c_int, [FP, ct.c_int]),
        "ks_fft": (None, [FP, FP, ct.c_int, ct.c_int]),
    }
    for name, (result, arguments) in signatures.items():
        function = getattr(lib, name)
        function.restype, function.argtypes = result, arguments
    return lib


lib = _load()


def pointer(array, offset=0):
    return None if array is None else ct.cast(array.ctypes.data + 4 * offset, FP)


class Engine:
    def __init__(self, rate=48000.0, channels=2, **changes):
        self.rate, self.channels = rate, channels
        self.handle = lib.ks_create(rate, channels)
        self.set(**changes)

    def __enter__(self):
        return self

    def __exit__(self, *_):
        lib.ks_destroy(self.handle)

    @property
    def latency(self):
        return lib.ks_latency(self.handle)

    def set(self, **changes):
        self.values = {**getattr(self, "values", NEUTRAL), **changes}
        lib.ks_settings(self.handle, ct.byref(Settings(**self.values)))

    def contours(self, lines):
        """lines: {stage: [(Hz, dB), ...]}, from 20 Hz to 20 kHz."""
        counts, points = (ct.c_int * 3)(2, 2, 2), np.zeros((3, MAX_POINTS, 2), np.float32)
        points[:, 1, 0] = 1
        for stage, line in lines.items():
            counts[stage] = len(line)
            points[stage, :len(line)] = [(np.log10(hz / 20) / 3, level) for hz, level in line]
        lib.ks_contours(self.handle, counts, pointer(points))

    def note_on(self, note):
        lib.ks_note_on(self.handle, note)

    def note_off(self, note):
        lib.ks_note_off(self.handle, note)

    def process(self, x, sidechain=None, block=512):
        """x: (channels, samples). Returns the output."""
        y = np.array(x, dtype=np.float32, order="C", ndmin=2)
        s = None if sidechain is None else np.array(sidechain, dtype=np.float32, order="C", ndmin=2)
        right, sc_right = y.shape[0] - 1, 0 if s is None else s.shape[0] - 1
        for start in range(0, y.shape[1], block):
            count = min(block, y.shape[1] - start)
            lib.ks_process(self.handle, pointer(y[0], start), pointer(y[right], start) if right else None,
                           None if s is None else pointer(s[0], start),
                           None if s is None else pointer(s[sc_right], start), count)
        return y

    def feed(self, which):
        out = np.zeros(MAX_BINS, np.float32)
        return out[:lib.ks_feed_read(self.handle, which, pointer(out))].copy()


def sine(frequency, rate, seconds, amplitude=1.0):
    return (amplitude * np.sin(2 * np.pi * frequency * np.arange(int(rate * seconds)) / rate)).astype(np.float32)


def stereo(x):
    return np.stack([x, x])


def spectrum(x, rate):
    """Blackman-windowed (frequencies, magnitudes). A sine peaks at its amplitude."""
    window = np.blackman(len(x))
    size = 1 << int(np.ceil(np.log2(len(x))) + 2)
    return np.fft.rfftfreq(size, 1 / rate), np.abs(np.fft.rfft(x * window, size)) * 2 / window.sum()


def peak(x, rate):
    """(frequency, magnitude) of the largest component, by parabolic interpolation."""
    f, m = spectrum(np.asarray(x, dtype=np.float64), rate)
    i = int(np.argmax(m))
    a, b, c = np.log(m[i - 1:i + 2])
    return (i + 0.5 * (a - c) / (a - 2 * b + c)) * f[1], m[i]


def note_to_hz(note):
    return 440.0 * 2.0 ** ((note - 69) / 12)


def cents(f, reference):
    return 1200 * np.log2(f / reference)
