# Lodestone

Lodestone is a spectral pitch-correction effect. It splits the input into
partials with an FFT and moves each partial to the nearest note of a key, or of
the MIDI notes you hold. The notes of a chord can move by different amounts.

A gate, a compressor and a saturator run in the same FFT and act on each
frequency bin separately.

<img src="docs/snap.png" alt="Snap page" width="75%">

It builds as a VST3 plug-in and a standalone application.

## Signal flow

```text
input -> FFT -> Gate -> Snap -> Comp -> Sat -> inverse FFT -> Mix / Output
```

The FFT size follows the sample rate and is the same in both quality modes. HQ
has a latency of one FFT frame. Live outputs only the newest eighth of each
frame, which cuts the latency to 1/8 but uses more CPU and is less accurate. The
plug-in reports the latency to the host.

| Sample rate | FFT size | HQ latency | Live latency |
| --- | ---: | ---: | ---: |
| Up to 50 kHz | 4096 samples | 4096 samples | 512 samples |
| Up to 100 kHz | 8192 samples | 8192 samples | 1024 samples |
| Above 100 kHz | 16384 samples | 16384 samples | 2048 samples |

The main bus is mono or stereo. The optional sidechain bus feeds the compressor.

## Snap

A partial moves by at most one semitone. If no note of the key is that close, it
stays where it is. Tuning is fixed at A4 = 440 Hz.

| Control | Range | Default | Description |
| --- | ---: | ---: | --- |
| Key / MIDI | | Key | Take the notes from a key or from held MIDI notes |
| HQ / Live | | HQ | Live has 1/8 of the latency (see [Signal flow](#signal-flow)) |
| Root | C to B | C | Click a key on the keyboard, or the key name |
| Scale | 6 scales | Major | Major, Minor, Harmonic Minor, Major Pentatonic, Minor Pentatonic, Chromatic |
| Amount | 0 to 100 % | 100 % | How far each partial moves towards its note |

In MIDI mode, notes apply in every octave, and nothing moves while no note is held.

In the display, each row is an octave. A grey dot is a partial's original pitch
and the blue dot is where it ends up.

## Tone

<img src="docs/tone.png" alt="Tone page" width="75%">

The handles below the graph set the frequency range, 20 Hz to 20 kHz by default.
Snap and all three stages leave everything outside it untouched.

| Stage | Control | Range | Default |
| --- | --- | ---: | ---: |
| Gate (off) | Threshold | -inf to 0 dB | -inf |
| Comp (off) | Threshold | -80 to 0 dB | 0 dB |
| | Ratio | 1:1 to 20:1 | 4:1 |
| | Attack | 1 to 200 ms | 20 ms |
| | Release | 10 to 1000 ms | 150 ms |
| | Makeup | 0 to 24 dB | 0 dB |
| Sat (off) | Drive | 0 to 48 dB | 0 dB |
| | Level | -48 to 0 dB | 0 dB |
| | Shape | Soft, Tanh, Hard, Linear, Sine | Soft |

- Gate mutes the bins below its threshold.
- Comp has a fixed 6 dB knee. With Sidechain on, each bin is controlled by the same bin of the sidechain input.
- Sat applies its shape to the magnitude of each bin. Linear and Sine are wavefolders.
- Delta plays only what that stage removed or changed.

The white line offsets the stage's threshold (Drive for Sat) by frequency.
Click the line or double-click the graph to add a point, and right-click a point
to remove it. The end points stay; right-click or double-click one to reset it to
0 dB. A line holds up to 16 points and cannot be automated.

Mix (0 to 100 %) and Output (-24 to +12 dB) are at the top of both pages.

## Presets

Presets are `.lodestone` files. *Show Folder* in the preset menu opens their folder:

- Windows: `%APPDATA%\WheatBreadPlugins\Lodestone\Presets`
- macOS: `~/Library/Application Support/WheatBreadPlugins/Lodestone/Presets`

Versions up to 1.0.1 used `Documents/Lodestone/Presets`. Your presets are copied from
there the first time, and the old files stay.

Your own go in the `User` folder, and subfolders appear as submenus. A preset does not
store Key / MIDI, HQ / Live, Root or Scale, so loading one keeps the song's key and the
latency.

The read-only `Factory` folder has presets that show one component each, with the
others off: Init (Snap), Gate, Comp, Comp Sidechain (needs a sidechain input),
Sat (Soft) and Sat Fold (Sine). Every preset but Init draws a line;
the Tone page opens on the first stage that is on, or on the one you last clicked.

Click the logo or the name to change the window size.

## Building

You need:

- On Windows, Visual Studio with the C++ workload, a Windows SDK and the *C++ Clang tools for Windows* component
- CMake 3.28 or later, and Ninja
- Git and network access for the first configure, which downloads JUCE 9.0.0, [juce-webgpu](https://github.com/wheatBread1306/juce-webgpu) and wgpu-native

On Windows, run this from an *x64 Native Tools Command Prompt*:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DLODESTONE_BUILD_TESTS=OFF
cmake --build build
```

The results are in `build/Lodestone_artefacts/Release`. To install the plug-in,
copy `VST3/Lodestone.vst3` to `C:\Program Files\Common Files\VST3`.

The editor is drawn with WebGPU. If that does not work on your machine, set the
environment variable `LODESTONE_GPU=0` to draw with JUCE instead.

## License

Lodestone is licensed under the [GNU AGPLv3](LICENSE). JUCE is used under the
same license. The other components are listed in
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
