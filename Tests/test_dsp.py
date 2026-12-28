"""DSP tests. Run python Tests/build.py --dsp-only first.

python -m unittest discover -s Tests -v
"""
import unittest

import numpy as np

from lodestone import *

RATES = {44100: 4096, 48000: 4096, 88200: 8192, 96000: 8192, 176400: 16384, 192000: 16384}
NULL_LIMIT = 1e-6       # agreed limit: do not loosen


def db(x):
    return 20 * np.log10(np.maximum(x, 1e-30))


class FftTest(unittest.TestCase):
    def test_matches_numpy(self):
        rng = np.random.default_rng(1)
        for order in (12, 13, 14):
            n = 1 << order
            x = rng.uniform(-1, 1, n) + 1j * rng.uniform(-1, 1, n)
            for inverse in (0, 1):
                re, im = x.real.astype(np.float32), x.imag.astype(np.float32)
                expected = np.fft.ifft(re + 1j * im) * n if inverse else np.fft.fft(re + 1j * im)
                lib.ks_fft(pointer(re), pointer(im), order, inverse)
                error = np.sqrt(np.mean(np.abs(re + 1j * im - expected) ** 2) / np.mean(np.abs(expected) ** 2))
                with self.subTest(order=order, inverse=inverse):
                    self.assertLess(error, 1e-6)


class NullTest(unittest.TestCase):

    def check(self, x, rate, block, **settings):
        with Engine(rate, x.shape[0], **settings) as e:
            y = e.process(x, block=block)
            self.assertEqual(e.latency, RATES[rate] // (8 if settings.get("quality") else 1))
            n = e.latency
        delayed = np.concatenate([np.zeros((x.shape[0], n), np.float32), x[:, :-n]], axis=1)
        return float(np.abs(y - delayed).max())

    def test_null(self):
        rng = np.random.default_rng(2)
        worst = 0.0
        for rate, size in RATES.items():
            length = size * 4
            impulse = np.zeros((2, length), np.float32)
            impulse[0, size // 3], impulse[1, size + 17] = 1.0, -1.0
            signals = {
                "sine": np.stack([sine(997, rate, 1)[:length], sine(3001, rate, 1)[:length]]),
                "noise": rng.uniform(-1, 1, (2, length)).astype(np.float32),
                "impulse": impulse,
            }
            for name, x in signals.items():
                for block in (1, 64, 1000, 4096):
                    for channels in (1, 2):
                        for mode in (dict(amount=0.0), dict(mode=MIDI, amount=1.0), dict(amount=0.0, quality=LIVE)):
                            with self.subTest(rate=rate, signal=name, block=block, channels=channels, **mode):
                                error = self.check(x[:channels], rate, block, **mode)
                                worst = max(worst, error)
                                self.assertLessEqual(error, NULL_LIMIT)
        print(f"\n  null test: largest difference {worst:.3g} ({db(worst):.1f} dB)")

    def test_dry_is_exact(self):
        x = np.random.default_rng(3).uniform(-1, 1, (2, 20000)).astype(np.float32)
        for quality in (HQ, LIVE):
            with Engine(48000, mix=0.0, amount=1.0, quality=quality) as e:
                y = e.process(x, block=333)
                np.testing.assert_array_equal(y[:, e.latency:], x[:, :-e.latency])


class LiveTest(unittest.TestCase):
    def test_tones(self):
        worst = -200.0
        for rate in (44100, 48000, 96000, 192000):
            for source, target in [(61, 60), (61.3, 62), (69.39, 69), (49, 48), (85, 84), (97, 96), (64.4, 64)]:
                with self.subTest(rate=rate, source=source), Engine(rate, amount=1.0, quality=LIVE) as e:
                    y = e.process(stereo(sine(note_to_hz(source), rate, 2.5, 0.5)))[0, RATES[rate] * 3:]
                    frequency, amplitude = peak(y, rate)
                    self.assertLess(abs(cents(frequency, note_to_hz(target))), 1.0)
                    self.assertLess(abs(db(amplitude / 0.5)), 0.5)
                    f, m = spectrum(y, rate)
                    worst = max(worst, db(m[np.abs(f - frequency) > 8.0].max() / amplitude))
        print(f"\n  live: loudest sideband {worst:.1f} dB")
        self.assertLess(worst, -35.0)

    def test_switching_equals_a_fresh_start(self):
        x = np.random.default_rng(5).uniform(-0.5, 0.5, (2, 30000)).astype(np.float32)
        settings = dict(amount=1.0, gateDb=-50.0, compOn=1, compThresholdDb=-40.0, satOn=1, driveDb=12.0)
        for quality in (HQ, LIVE):
            with Engine(48000, quality=1 - quality, **settings) as e, Engine(48000, quality=quality, **settings) as fresh:
                e.process(x)
                e.set(quality=quality)
                np.testing.assert_array_equal(e.process(x), fresh.process(x))
                self.assertEqual(e.latency, fresh.latency)

    def test_times_match_hq(self):
        """Gate and Comp gains after the same time, on a bin centre."""
        k, rate = 100, 48000
        x = stereo(sine(k * rate / 4096, rate, 2, 0.5))
        for settings, which in ((dict(gateDb=-1.0), GATE_GAIN), (dict(compOn=1, compThresholdDb=-40.0, compAttackMs=100.0), COMP_GAIN)):
            gains = []
            for quality in (HQ, LIVE):
                with Engine(rate, quality=quality, compReleaseMs=1000.0) as e:
                    lib.ks_feed_active(e.handle, 1)
                    e.process(x[:, :20480])
                    e.set(**settings)
                    e.process(x[:, 20480:20480 + 2048])
                    gains.append(db(e.feed(which)[k]))
            self.assertAlmostEqual(*gains, delta=0.5)

    def test_comp_curve(self):
        """Per bin only: the level of the whole tone differs from HQ, since the output comes from the window's end."""
        k, rate = 100, 48000
        with Engine(rate, quality=LIVE, compOn=1, compThresholdDb=-40.0, compRatio=4.0) as e:
            lib.ks_feed_active(e.handle, 1)
            e.process(stereo(sine(k * rate / 4096, rate, 2, 0.1)))
            self.assertAlmostEqual(db(e.feed(COMP_GAIN)[k]), -15.0, delta=0.1)

    def test_levels_match_hq(self):
        k, rate = 100, 48000
        x = stereo(sine(k * rate / 4096, rate, 2, 0.1))
        for settings in (dict(satOn=1, driveDb=18.0), dict(gateDb=-60.0), dict(gateDb=-18.0)):
            levels = []
            for quality in (HQ, LIVE):
                with Engine(rate, quality=quality, **settings) as e:
                    levels.append(db(np.sqrt(np.mean(e.process(x)[0, -40000:] ** 2)) + 1e-4))
            with self.subTest(settings):
                self.assertAlmostEqual(*levels, delta=1.5)       # window shapes differ

    def test_gain_changes_are_smooth(self):
        x = np.full((2, 24000), 0.5, np.float32)
        for block in (1, 7, 480, 4096):
            with Engine(48000, quality=LIVE) as e:
                e.process(x[:, :12000 + block], block=block)
                e.set(outputDb=-24.0)
                y = e.process(x, block=block)[0]
                self.assertLess(np.abs(np.diff(y)).max(), 0.001)
                self.assertAlmostEqual(y[-1], 0.5 * 10 ** (-24 / 20), delta=1e-4)


class NoteTest(unittest.TestCase):
    def test_scale_masks(self):
        intervals = {MAJOR: [0, 2, 4, 5, 7, 9, 11], MINOR: [0, 2, 3, 5, 7, 8, 10], HARMONIC_MINOR: [0, 2, 3, 5, 7, 8, 11],
                     MAJOR_PENTATONIC: [0, 2, 4, 7, 9], MINOR_PENTATONIC: [0, 3, 5, 7, 10], CHROMATIC: range(12)}
        for scale, notes in intervals.items():
            for root in range(12):
                self.assertEqual(lib.ks_scale_mask(root, scale), sum(1 << (n + root) % 12 for n in notes))

    def test_correction(self):
        major, ceg = lib.ks_scale_mask(0, MAJOR), 0b10010001
        for note, mask, expected in [
            (60.0, major, 0.0), (60.3, major, -0.3), (59.8, major, 0.2),
            (61.0, major, -1.0), (61.02, major, -1.02), (61.2, major, 0.8),   # ties go down
            (62.0, ceg, 0.0), (61.0, ceg, -1.0), (63.0, ceg, 1.0), (62.5, ceg, 0.0),
            (71.0, ceg, 1.0), (60.0, 0, 0.0)]:
            with self.subTest(note=note, mask=mask):
                self.assertAlmostEqual(lib.ks_correction(note, mask), expected, places=4)


class SnapTest(unittest.TestCase):
    def snapped(self, note, rate=48000, seconds=2.5, notes=(), **settings):
        with Engine(rate, **{"amount": 1.0, **settings}) as e:
            for n in notes:
                e.note_on(n)
            y = e.process(stereo(sine(note_to_hz(note), rate, seconds, 0.5)))
            return y[0, e.latency * 3:]

    def check(self, y, rate, note, tolerance_cents=1.0):
        frequency, amplitude = peak(y, rate)
        self.assertLess(abs(cents(frequency, note_to_hz(note))), tolerance_cents)
        self.assertLess(abs(db(amplitude / 0.5)), 0.5)
        f, m = spectrum(y, rate)
        side = m[np.abs(f - frequency) > 8.0].max() / amplitude
        return db(side)

    def test_single_tones(self):
        worst = -200.0
        for rate in (44100, 48000, 96000, 192000):
            for source, target in [(61, 60), (61.3, 62), (69.39, 69), (49, 48), (85, 84), (97, 96), (64.4, 64)]:
                with self.subTest(rate=rate, source=source):
                    worst = max(worst, self.check(self.snapped(source, rate), rate, target))
        print(f"\n  snap: loudest sideband {worst:.1f} dB")
        self.assertLess(worst, -40.0)

    def test_amount_is_partial(self):
        self.check(self.snapped(61, amount=0.5), 48000, 60.5)

    def test_midi_targets(self):
        self.check(self.snapped(61, mode=MIDI, notes=(48, 64)), 48000, 60)
        self.check(self.snapped(62, mode=MIDI, notes=(48, 64)), 48000, 62)     # no target within 1 semitone

    def test_released_note_passes_through(self):
        with Engine(48000, mode=MIDI, amount=1.0) as e:
            e.note_on(60), e.note_on(60), e.note_off(60)
            self.assertEqual(peak(e.process(stereo(sine(note_to_hz(61), 48000, 2)))[0, 30000:], 48000)[0].round(0),
                             round(note_to_hz(60)))
            e.note_off(60)
            y = e.process(stereo(sine(note_to_hz(61), 48000, 2)))[0, 30000:]
            self.assertLess(abs(cents(peak(y, 48000)[0], note_to_hz(61))), 1.0)

    def test_two_tones_move_independently(self):
        rate = 48000
        x = sine(note_to_hz(73), rate, 2.5, 0.3) + sine(note_to_hz(88), rate, 2.5, 0.3)
        with Engine(rate, amount=1.0) as e:
            y = e.process(stereo(x))[0, 20000:]
        f, m = spectrum(y, rate)
        for note in (72, 88):
            self.assertGreater(m[np.abs(f - note_to_hz(note)) < 2].max(), 0.25)
        self.assertLess(m[np.abs(f - note_to_hz(73)) < 2].max(), 0.01)


class NoteTimingTest(unittest.TestCase):
    def test_first_note_after_rest_is_not_late(self):
        x = stereo(sine(note_to_hz(61), 48000, 1.5, 0.5))
        outputs = []
        for before in ((), (64,)):
            with Engine(48000, mode=MIDI, amount=1.0) as e:
                for n in before:
                    e.note_on(n)
                head = e.process(x[:, :20480])
                e.note_on(60)
                outputs.append(np.concatenate([head, e.process(x[:, 20480:])], axis=1)[0])
        np.testing.assert_allclose(outputs[0], outputs[1], atol=1e-3)
        delayed = np.concatenate([np.zeros(4096, np.float32), x[0, :-4096]])
        first = int(np.argmax(np.abs(outputs[0] - delayed) > 1e-3)) - 4096 - 20480     # input time since the note-on
        self.assertLess(abs(first), 1024)


class GainTest(unittest.TestCase):
    def test_changes_are_smooth_for_any_block_size(self):
        x = np.full((2, 24000), 0.5, np.float32)
        for block in (1, 7, 441, 480, 1021, 4096):
            with Engine(48000) as e, self.subTest(block=block):
                e.process(x[:, :12000 + block], block=block)
                e.set(outputDb=-24.0)
                y = e.process(x, block=block)[0]
                self.assertLess(np.abs(np.diff(y)).max(), 0.001)
                self.assertAlmostEqual(y[-1], 0.5 * 10 ** (-24 / 20), delta=1e-4)


class GateTest(unittest.TestCase):
    def test_closing_time_constant(self):
        """20 ms time constant: exp(-21.33 / 20) per hop."""
        k, rate = 100, 48000
        x = stereo(sine(k * rate / 4096, rate, 1, 0.5))
        with Engine(rate) as e:
            lib.ks_feed_active(e.handle, 1)
            e.process(x[:, :20480])
            e.set(gateDb=-1.0)
            gains = []
            for i in range(3):
                e.process(x[:, 20480 + 1024 * i:20480 + 1024 * (i + 1)])
                gains.append(e.feed(GATE_GAIN)[k])
        for i, gain in enumerate(gains, 1):
            self.assertAlmostEqual(gain, np.exp(-i * 1024 / 48000 / 0.02), delta=0.01)

    def test_removes_quiet_bins_only(self):
        rate = 48000
        loud, quiet = sine(1000, rate, 2, 0.5), sine(5000, rate, 2, 0.001)
        with Engine(rate, gateDb=-40.0) as e:
            f, m = spectrum(e.process(stereo(loud + quiet))[0, 40000:], rate)
        self.assertAlmostEqual(db(m[np.abs(f - 1000) < 5].max()), db(0.5), delta=0.1)
        self.assertLess(db(m[np.abs(f - 5000) < 50].max()), -110)


class CompressorTest(unittest.TestCase):
    RATE, BIN = 48000, 100

    def level(self, input_db, sidechain_db=None, seconds=3, **settings):
        f = self.BIN * self.RATE / 4096         # bin centre: amplitude = detected level
        x = stereo(sine(f, self.RATE, seconds, 10 ** (input_db / 20)))
        s = None if sidechain_db is None else stereo(sine(f, self.RATE, seconds, 10 ** (sidechain_db / 20)))
        with Engine(self.RATE, compOn=1, **settings) as e:
            return db(peak(e.process(x, s)[0, -40000:], self.RATE)[1])

    @staticmethod
    def curve(x, threshold, ratio):
        over = 0 if x - threshold < -3 else (x - threshold + 3) ** 2 / 12 if x - threshold <= 3 else x - threshold
        return -(1 - 1 / ratio) * over

    def detector_curve(self, x, threshold, ratio):
        """The neighbours (-6 dB) are compressed separately; the peak is the sum of 3 bins."""
        center = 10 ** (self.curve(x, threshold, ratio) / 20)
        side = 10 ** (self.curve(x - 6.0206, threshold, ratio) / 20)
        return center, side

    def test_static_curve_per_bin(self):
        for x in (-50, -33, -30, -27, -20, -10, 0):
            for ratio in (2.0, 4.0, 20.0):
                f = self.BIN * self.RATE / 4096
                with Engine(self.RATE, compOn=1, compThresholdDb=-30.0, compRatio=ratio) as e, \
                        self.subTest(x=x, ratio=ratio):
                    lib.ks_feed_active(e.handle, 1)
                    e.process(stereo(sine(f, self.RATE, 2, 10 ** (x / 20))))
                    gain = e.feed(COMP_GAIN)
                    center, side = self.detector_curve(x, -30.0, ratio)
                    self.assertAlmostEqual(db(gain[self.BIN]), db(center), delta=0.05)
                    self.assertAlmostEqual(db(gain[self.BIN + 1]), db(side), delta=0.05)

    def test_makeup(self):
        self.assertAlmostEqual(self.level(-40, compThresholdDb=0.0, compMakeupDb=12.0), -28, delta=0.05)

    def test_sidechain(self):
        settings = dict(compSidechain=1, compThresholdDb=-30.0, compRatio=20.0)
        self.assertLess(self.level(-40, 0, **settings), -60)
        self.assertAlmostEqual(self.level(-10, -80, **settings), -10, delta=0.05)
        # falls back to the main input
        self.assertAlmostEqual(self.level(-10, None, **settings),
                               self.level(-10, None, **{**settings, "compSidechain": 0}), delta=1e-3)

    def test_attack_and_release_direction(self):
        f = self.BIN * self.RATE / 4096
        def gain_after(seconds, **times):
            with Engine(self.RATE, compOn=1, compThresholdDb=-40.0, compRatio=20.0, **times) as e:
                lib.ks_feed_active(e.handle, 1)
                e.process(stereo(sine(f, self.RATE, seconds)))
                return e.feed(COMP_GAIN)[self.BIN]
        self.assertLess(gain_after(0.15, compAttackMs=1.0), gain_after(0.15, compAttackMs=200.0))


    def test_release_time(self):
        f = self.BIN * self.RATE / 4096
        x = stereo(np.concatenate([sine(f, self.RATE, 1, 1.0), np.zeros(self.RATE // 2, np.float32)]))
        gains = []
        for release in (20.0, 1000.0):
            with Engine(self.RATE, compOn=1, compThresholdDb=-40.0, compRatio=20.0, compReleaseMs=release) as e:
                lib.ks_feed_active(e.handle, 1)
                e.process(x)
                gains.append(e.feed(COMP_GAIN)[self.BIN])
        self.assertGreater(gains[0], 0.99)
        self.assertLess(gains[1], 0.1)


class SaturatorTest(unittest.TestCase):
    RATE, BIN = 48000, 100

    @staticmethod
    def curve(shape, u):
        return {SOFT: lambda: u / (1 + u), TANH: lambda: np.tanh(u), HARD: lambda: min(u, 1.0),
                LINEAR: lambda: 2 / np.pi * np.arcsin(np.sin(np.pi / 2 * u)),
                SINE: lambda: (lambda r: 4 * r * (1 - r) if r < 1 else -4 * (r - 1) * (2 - r))((u / 2) % 2)}[shape]()

    def output(self, x, seconds=1, **settings):
        """Magnitude of one bin and its sign relative to the input."""
        tone = sine(self.BIN * self.RATE / 4096, self.RATE, seconds, x)
        with Engine(self.RATE, satOn=1, **settings) as e:
            lib.ks_feed_active(e.handle, 1)
            y = e.process(stereo(tone))[0]
            return e.feed(OUTPUT)[self.BIN], np.dot(y[-16384:], tone[-16384 - 4096:-4096])

    def test_curves(self):
        for shape in (SOFT, TANH, HARD, LINEAR, SINE):
            for x in (0.0001, 0.01, 0.1, 0.9):
                for drive in (0.0, 12.0, 24.0, 48.0):
                    with self.subTest(shape=shape, x=x, drive=drive):
                        u = x * 10 ** (drive / 20)
                        self.assertAlmostEqual(self.output(x, satShape=shape, driveDb=drive)[0],
                                               abs(self.curve(shape, u)), delta=2e-4 * max(1, u))

    def test_tanh_never_exceeds_one(self):
        for x in (0.1, 1.0):
            self.assertAlmostEqual(self.output(x, satShape=TANH, driveDb=48.0)[0], 1.0, delta=2e-4)

    def test_fold_flips_the_phase(self):
        """A negative fold flips the phase. The neighbours (-6 dB) fold separately."""
        tone = sine(self.BIN * self.RATE / 4096, self.RATE, 1, 1.0)
        power = np.dot(tone[-16384:], tone[-16384:])
        for shape in (LINEAR, SINE):
            for u in (0.5, 1.5, 2.5, 3.0, 3.5, 4.5, 6.8):
                with self.subTest(shape=shape, u=u):
                    expected = (self.curve(shape, u) + self.curve(shape, u / 2)) / 1.5
                    self.assertAlmostEqual(self.output(u / 10, satShape=shape, driveDb=20.0)[1] / (power * u / 10),
                                           expected, delta=1e-3)

    def test_level(self):
        a, b = (self.output(0.5, driveDb=24.0, satLevelDb=level)[0] for level in (0.0, -20.0))
        self.assertAlmostEqual(db(a / b), 20.0, delta=0.01)

    def test_silence_stays_silent(self):
        for shape in range(5):
            with Engine(self.RATE, satOn=1, satShape=shape, driveDb=48.0) as e:
                self.assertEqual(np.abs(e.process(np.zeros((2, 16384), np.float32))).max(), 0.0)


class ContourTest(unittest.TestCase):
    RATE = 48000
    LINE = [(20, 0), (200, -12), (2000, 24), (20000, -24)]

    def bins(self):
        return np.arange(2, 1700)

    def expected(self, line=None):
        hz, level = zip(*(line or self.LINE))
        return np.interp(np.log2(self.bins() * self.RATE / 4096), np.log2(hz), level)

    def run_noise(self, contours, amplitude=0.5, seconds=2, **settings):
        x = np.random.default_rng(5).uniform(-amplitude, amplitude, (2, self.RATE * seconds)).astype(np.float32)
        with Engine(self.RATE, **settings) as e:
            lib.ks_feed_active(e.handle, 1)
            e.contours(contours)
            e.process(x)
            return [e.feed(i)[self.bins()].astype(np.float64) for i in (INPUT, OUTPUT, COMP_INPUT, GATE_GAIN, COMP_GAIN)]

    def test_flat_line_changes_nothing(self):
        x = np.random.default_rng(6).uniform(-1, 1, (2, 40000)).astype(np.float32)
        settings = dict(amount=1.0, gateDb=-60.0, compOn=1, compThresholdDb=-50.0, satOn=1, driveDb=12.0)
        outputs = []
        for lines in ({}, {s: [(20, 0), (500, 0), (20000, 0)] for s in (GATE, COMP, SAT)}):
            with Engine(self.RATE, **settings) as e:
                if lines:
                    e.contours(lines)
                outputs.append(e.process(x))
        np.testing.assert_array_equal(*outputs)

    def test_saturator_drive(self):
        """Below the Hard limit, output / input = Drive."""
        i, o, *_ = self.run_noise({SAT: self.LINE}, amplitude=0.001, satOn=1, satShape=HARD, driveDb=6.0)
        np.testing.assert_allclose(db(o / i), np.clip(6.0 + self.expected(), 0, 72), atol=0.02)

    def test_comp_threshold(self):
        """Derives the threshold from the reduction for a constant sidechain level."""
        frequencies = [45, 200, 700, 2000, 9000]
        for f in frequencies:
            k = round(f * 4096 / self.RATE)
            tone = stereo(sine(k * self.RATE / 4096, self.RATE, 2, 1.0))
            for sidechain in (None, tone):
                with Engine(self.RATE, compOn=1, compSidechain=1, compThresholdDb=-40.0, compRatio=2.0) as e, \
                        self.subTest(f=f, sidechain=sidechain is not None):
                    lib.ks_feed_active(e.handle, 1)
                    e.contours({COMP: self.LINE})
                    e.process(tone, sidechain)
                    offset = self.expected()[k - 2]
                    self.assertAlmostEqual(db(e.feed(COMP_GAIN)[k]), -(40.0 - offset) / 2, delta=0.05)

    def test_gate_threshold(self):
        for f, level, open_ in ((200, -50, True), (200, -54, False), (2000, -14, True), (2000, -18, False)):
            k = round(f * 4096 / self.RATE)
            with Engine(self.RATE, gateDb=-40.0) as e, self.subTest(f=f, level=level):
                lib.ks_feed_active(e.handle, 1)
                e.contours({GATE: self.LINE})
                e.process(stereo(sine(k * self.RATE / 4096, self.RATE, 2, 10 ** (level / 20))))
                gain = e.feed(GATE_GAIN)[k]
                self.assertGreater(gain, 0.999) if open_ else self.assertLess(gain, 1e-3)

    def test_gate_is_off_at_minus_infinity(self):
        line = [(20, 48), (20000, 48)]
        self.assertTrue((self.run_noise({GATE: line}, gateDb=-120.0)[3] == 1).all())
        # only the bins the contour moves to -120 dB open
        gain = self.run_noise({GATE: [(20, -48), (1000, -48), (1000, 48), (20000, 48)]}, amplitude=1e-5, gateDb=-80.0)[3]
        hz = self.bins() * self.RATE / 4096
        self.assertTrue((gain[hz < 1000] == 1).all())
        self.assertLess(gain[hz > 1000].max(), 1e-3)

    def test_line_changes_while_running(self):
        x = stereo(sine(1000, self.RATE, 1, 0.01))
        with Engine(self.RATE, satOn=1, satShape=HARD) as e:
            before = np.abs(e.process(x)[0, -4096:]).max()
            e.contours({SAT: [(20, 12), (20000, 12)]})
            self.assertAlmostEqual(db(np.abs(e.process(x)[0, -4096:]).max() / before), 12.0, delta=0.05)


class RangeTest(unittest.TestCase):
    def test_outside_is_untouched(self):
        rate = 48000
        outside = stereo(sine(note_to_hz(49), rate, 2, 0.5))        # C#3 = 139 Hz
        active = dict(amount=1.0, gateDb=-6.0, compOn=1, compThresholdDb=-60.0, satOn=1, driveDb=12.0)
        for low, high in ((2000.0, 8000.0), (8000.0, 2000.0)):      # either order
            with Engine(rate, lowHz=low, highHz=high, **active) as e:
                y = e.process(outside)
                n = e.latency
                f, m = spectrum((y[:, n:] - outside[:, :-n])[0], rate)
                self.assertLess(db(m[f < 1500].max()), -120)

    def test_only_inside_is_processed(self):
        rate = 48000
        x = stereo(sine(note_to_hz(61), rate, 2.5, 0.3) + sine(note_to_hz(97), rate, 2.5, 0.3))
        with Engine(rate, amount=1.0, lowHz=1000.0, highHz=20000.0) as e:
            f, m = spectrum(e.process(x)[0, 20000:], rate)
        self.assertGreater(m[np.abs(f - note_to_hz(61)) < 1].max(), 0.29)
        self.assertGreater(m[np.abs(f - note_to_hz(96)) < 1].max(), 0.27)


    def test_edges_use_the_peak_frequency(self):
        for low, high, frequency, moves in ((20.0, 1000.0, 1004.0, False), (20.0, 1000.0, 998.0, True),
                                            (1000.0, 20000.0, 996.0, False), (1000.0, 20000.0, 1002.0, True)):
            with Engine(48000, amount=1.0, lowHz=low, highHz=high) as e, self.subTest(low=low, f=frequency):
                y = e.process(stereo(sine(frequency, 48000, 2, 0.5)))[0, 20000:]
                expected = note_to_hz(83) if moves else frequency
                self.assertLess(abs(cents(peak(y, 48000)[0], expected)), 1.0)


class NonFiniteTest(unittest.TestCase):
    def test_detection(self):
        for value in (np.nan, -np.nan, np.inf, -np.inf):
            for position in (0, 6, 511):
                x = np.zeros(512, np.float32)
                x[position] = value
                self.assertEqual(lib.ks_has_non_finite(pointer(x), 512), 1)
        fine = np.array([0, -0.0, np.finfo(np.float32).max, -np.finfo(np.float32).max, 1e-45, 1], np.float32)
        self.assertEqual(lib.ks_has_non_finite(pointer(fine), len(fine)), 0)

    def test_recovers_after_flush(self):
        """Same steps as the processor: mute and flush."""
        rate, block = 48000, 512
        x = stereo(sine(note_to_hz(61), rate, 3, 0.5))
        for bad in (np.nan, np.inf):
            broken = x.copy()
            broken[0, 20000] = bad
            with Engine(rate, amount=1.0, mode=MIDI, compOn=1) as e:
                e.note_on(60)
                out, trapped = [], 0
                for start in range(0, broken.shape[1], block):
                    y = e.process(broken[:, start:start + block], block=block)
                    if any(lib.ks_has_non_finite(pointer(c), c.size) for c in y):
                        lib.ks_flush(e.handle)
                        y[:] = 0
                        trapped += 1
                    out.append(y)
                y = np.concatenate(out, axis=1)
            self.assertEqual(trapped, 1)
            self.assertTrue(np.isfinite(y).all())
            self.assertLess(abs(cents(peak(y[0, 60000:], rate)[0], note_to_hz(60))), 1.0)   # held notes survive


class DisplayTest(unittest.TestCase):
    MAJOR = 0b101010110101

    def tracks(self, x, rate=48000, mask=MAJOR, amount=1.0, low=20.0, high=20000.0, **settings):
        with Engine(rate, amount=amount, **settings) as e:
            lib.ks_feed_active(e.handle, 1)
            y = e.process(x)
            out = np.zeros((96, 4), np.float32)
            return out[:lib.ks_track_peaks(e.handle, mask, amount, low, high, pointer(out))], y

    def test_dots_match_the_sound(self):
        for rate, quality in ((44100, HQ), (96000, HQ), (44100, LIVE), (96000, LIVE)):
            for note in (45.3, 57.6, 69.2, 80.7, 97.4):
                with self.subTest(rate=rate, note=note, quality=quality):
                    dots, y = self.tracks(stereo(sine(note_to_hz(note), rate, 1, 0.3)), rate, amount=1.0, quality=quality)
                    self.assertEqual(len(dots), 1)
                    self.assertAlmostEqual(dots[0, 0], note, delta=0.03)
                    heard = peak(y[0, -rate // 2:], rate)[0]
                    self.assertLess(abs(cents(heard, note_to_hz(dots[0, 0] + dots[0, 2]))), 3.0)
                    self.assertAlmostEqual(dots[0, 3], 20 * np.log10(0.3), delta=1.5)

    def test_amount_range_and_empty_mask(self):
        x = stereo(sine(note_to_hz(61.4), 48000, 1, 0.3))
        for options, moved in ((dict(amount=0.5), 0.3), (dict(amount=0.0), 0.0), (dict(mask=0), 0.0), (dict(high=200.0), 0.0)):
            with self.subTest(options):
                dots, _ = self.tracks(x, **options)
                self.assertEqual(len(dots), 1)
                self.assertAlmostEqual(dots[0, 2], moved, delta=0.02)

    def test_quiet_or_many_peaks(self):
        self.assertEqual(len(self.tracks(np.zeros((2, 48000), np.float32))[0]), 0)
        noise = np.random.default_rng(9).uniform(-0.5, 0.5, (2, 48000)).astype(np.float32)
        self.assertLessEqual(len(self.tracks(noise)[0]), 96)

    def tone_levels(self, sidechain=None, x=None, **settings):
        with Engine(48000, **settings) as e:
            lib.ks_feed_active(e.handle, 1)
            e.process(stereo(sine(1000.0, 48000, 1, 0.1)) if x is None else x, sidechain)
            out = np.zeros((6, 240), np.float32)
            lib.ks_tone_levels(e.handle, pointer(out))
            return 20 * 1000 ** (np.arange(240) / 239), out, e.feed(COMP_GAIN)

    def test_tone_levels(self):
        hz, (entered, kept, before, after, saturated, reduction), _ = self.tone_levels()
        self.assertLess(abs(np.log2(hz[entered.argmax()] / 1000)), 0.1)
        self.assertAlmostEqual(entered.max(), -20, delta=1.5)       # smoothing keeps the peak level
        self.assertLess(entered[hz > 3000].max(), -80)
        np.testing.assert_allclose(kept, entered, atol=0.05)
        np.testing.assert_array_equal(after, before)
        np.testing.assert_array_equal(saturated, after)
        self.assertEqual(reduction.max(), 0)

    def test_reduction_is_the_real_gain(self):
        seen = []
        for ratio in (2.0, 20.0):
            hz, (_, _, before, after, _, reduction), gain = self.tone_levels(compOn=1, compThresholdDb=-40.0, compRatio=ratio, compMakeupDb=12.0)
            self.assertAlmostEqual(reduction.max(), -20 * np.log10(gain.min()), delta=0.03)
            self.assertLess(reduction[(hz < 700) | (hz > 1400)].max(), 0.1)
            self.assertAlmostEqual(before.max() - after.max(), reduction.max() - 12, delta=0.1)      # output includes makeup
            seen.append(reduction.max())
        self.assertGreater(seen[1], seen[0] + 5)

    def test_gated_sound_is_removed_from_the_shape(self):
        x = stereo(sine(300.0, 48000, 1, 0.3) + sine(3000.0, 48000, 1, 0.003))
        hz, (entered, kept, *_), _ = self.tone_levels(x=x, gateDb=-40.0)
        quiet = (hz > 2700) & (hz < 3300)
        self.assertGreater(entered[quiet].max(), -53)
        self.assertLess(kept[quiet].max(), -100)
        self.assertAlmostEqual(kept.max(), entered.max(), delta=0.1)

    def test_delta_output(self):
        x = stereo(sine(300.0, 48000, 1, 0.3) + sine(3000.0, 48000, 1, 0.003))
        hz, levels, _ = self.tone_levels(x=x, gateDb=-40.0, gateDelta=1)
        quiet = (hz > 2700) & (hz < 3300)
        self.assertAlmostEqual(levels[1][quiet].max(), levels[0][quiet].max(), delta=0.1)
        self.assertLess(levels[1][hz < 700].max(), -39)             # the peak passes the gate, its skirts do not

    def test_saturator_output(self):
        x = stereo(sine(300.0, 48000, 1, 0.9) + sine(3000.0, 48000, 1, 0.001))
        hz, (_, _, _, entered, left, *_), _ = self.tone_levels(x=x, satOn=1, satShape=HARD, driveDb=24.0, satLevelDb=-6.0)
        quiet = (hz > 2700) & (hz < 3300)
        self.assertAlmostEqual(left[quiet].max() - entered[quiet].max(), 18, delta=0.3)
        self.assertAlmostEqual(left.max(), -6, delta=1.0)

    def test_sidechain_shows_only_as_reduction(self):
        side = stereo(sine(5000.0, 48000, 1, 0.1))
        hz, (_, _, before, _, _, reduction), _ = self.tone_levels(side, compOn=1, compSidechain=1, compThresholdDb=-40.0)
        self.assertLess(abs(np.log2(hz[before.argmax()] / 1000)), 0.1)
        self.assertLess(abs(np.log2(hz[reduction.argmax()] / 5000)), 0.1)
        self.assertGreater(reduction.max(), 5)


class DeltaTest(unittest.TestCase):
    """A stage with delta on outputs what it would remove."""
    RATE, BIN = 48000, 100
    GATE_ON, COMP_ON = dict(gateDb=-45.0), dict(compOn=1, compThresholdDb=-50.0)

    def run_engine(self, x=None, **settings):
        if x is None:
            x = np.random.default_rng(12).uniform(-0.5, 0.5, (2, 40000)).astype(np.float32)
        with Engine(self.RATE, **settings) as e:
            return e.process(x)

    def tone(self, amplitude, **settings):
        """Output / input at the bin centre."""
        x = sine(self.BIN * self.RATE / 4096, self.RATE, 1, amplitude)
        y, dry = self.run_engine(stereo(x), **settings)[0, -16384:], self.run_engine(stereo(x))[0, -16384:]
        return np.dot(y, dry) / np.dot(dry, dry)

    def test_gate_and_comp_split_the_input(self):
        dry = self.run_engine()
        for name, settings in (("gateDelta", self.GATE_ON), ("compDelta", self.COMP_ON)):
            with self.subTest(name):
                delta = self.run_engine(**settings, **{name: 1})
                self.assertGreater(np.abs(delta).max(), 0.01)
                np.testing.assert_allclose(delta + self.run_engine(**settings), dry, atol=2e-6)

    def test_makeup_applies(self):
        delta = self.run_engine(**self.COMP_ON, compDelta=1)
        louder = self.run_engine(**self.COMP_ON, compDelta=1, compMakeupDb=12.0)
        np.testing.assert_allclose(louder, delta * 10 ** (12 / 20), rtol=2e-4, atol=1e-5)

    def test_later_stages_process_the_delta(self):
        delta = self.run_engine(**self.GATE_ON, gateDelta=1)
        for settings in (dict(satOn=1, satShape=HARD, driveDb=0.0, satLevelDb=-12.0),
                         dict(compOn=1, compThresholdDb=0.0, compMakeupDb=6.0)):
            chained = self.run_engine(**self.GATE_ON, gateDelta=1, **settings)
            gain = 10 ** ((settings.get("satLevelDb", 0) + settings.get("compMakeupDb", 0)) / 20)
            np.testing.assert_allclose(chained, delta * gain, atol=1e-4)

    def test_mix(self):
        settings = dict(**self.GATE_ON, gateDelta=1)
        wet, mixed, dry = self.run_engine(**settings), self.run_engine(**settings, mix=0.3), self.run_engine()
        np.testing.assert_allclose(mixed, 0.3 * wet + 0.7 * dry, atol=2e-6)

    def test_saturator_delta_leaves_out_the_drive(self):
        for shape in range(5):
            for drive in (0.0, 24.0):
                with self.subTest(shape=shape, drive=drive):
                    quiet = self.tone(1e-3 / 10 ** (drive / 20), satOn=1, satShape=shape, driveDb=drive, satDelta=1)
                    self.assertLess(abs(quiet), 2e-3)
        # u = 4 at the peak, 2 in the neighbours (-6 dB): 1 - 1/4 and 1 - 1/2
        loud = self.tone(0.4, satOn=1, satShape=HARD, driveDb=20.0, satDelta=1)
        self.assertAlmostEqual(loud, (0.75 + 0.5 / 2) / 1.5, delta=2e-3)
        halved = self.tone(0.4, satOn=1, satShape=HARD, driveDb=20.0, satDelta=1, satLevelDb=-20.0)
        self.assertAlmostEqual(loud / halved, 10, delta=0.01)

    def test_silent_where_nothing_is_removed(self):
        self.assertEqual(np.abs(self.run_engine(gateDelta=1)).max(), 0)
        x = stereo(sine(self.BIN * self.RATE / 4096, self.RATE, 1, 0.5))
        for settings in (dict(gateDb=-1.0, gateDelta=1), dict(**self.COMP_ON, compDelta=1), dict(satOn=1, driveDb=24.0, satDelta=1)):
            self.assertLess(np.abs(self.run_engine(x, lowHz=4000.0, **settings)[0, -8192:]).max(), 1e-4)


if __name__ == "__main__":
    unittest.main()
