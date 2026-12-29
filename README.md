# openGlitchFX

A 32-step beat-synced multi-effect processor that routes 15 glitch, modulation, and time-domain effects across individual steps in a 4/4 bar.

[Download latest release](https://github.com/alanmarcero/openGlitchFX/releases/latest) | [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins](https://alanmarcero.com/plugins)

![openGlitchFX](docs/screenshots/preview.png)

## Features

The sequencer divides a 4/4 bar into 32 thirty-second-note steps with adjustable loop length (1 to 32 steps), pattern rate (`1/2x`, `1x`, `2x`), swing (0 to 100%), and per-step trigger chance (0 to 100%). Transport follows the host clock when `Host Sync` is enabled or runs on an internal 40 to 240 BPM clock.

Each step stores an on/off gate and a 15-bit per-effect routing mask. Paint across pads with the step brush, or right-click a step to solo, toggle, split, or copy its routing across the beat or full bar. Contiguous steps sharing an effect form a continuous span. Pattern utility buttons provide `ALL STEPS`, `LAST BEAT`, `LAST 1/8`, `LAST 1/32`, `BEATS 2 & 4`, `16TH OFFBEATS`, `INVERT`, `ALL FX`, `CLEAR`, and undoable `RANDOMIZE` at Light (35%), Medium (55%), or Wild (75%) density.

Dedicated detail panels configure `Buffer` (Stutter slice size from `KNOB` or `1/4` to `1/64`, Reverse `OFF`/`ALL`/`ALTERNATE`, Gate 5 to 100%, Pitch -12.0 to +12.0 st, Advance) and `Tape` (Direction `STOP`/`START`, Curve `SMOOTH`/`STEPPED`, Length `PAD SPAN` or `1/32` to `1 BAR`, Slip, LPF, and Fade). Four drawable modulation envelopes (`Volume`, `Pan`, `Filter`, `Pitch`) run across joined pad spans or synced note lengths (`1/32` to `1 BAR`) with adjustable depth.

A post-FX per-sample smoothed ZDF state-variable filter provides `Low-Pass` and `High-Pass` modes (20 Hz to 20 kHz, 0 to 100% resonance). `Keep Sub Bass` splits the signal with a 24 dB/oct Linkwitz-Riley (LR4) crossover at 95 Hz so sub frequencies remain dry. Trigger mode switches between `Sequencer` and `MIDI` (notes 60 to 74 solo individual effects; all other notes trigger active effects, with `FREE` or `SYNCED` MIDI start). Dry/wet mode supports `Insert` or `Parallel` blending alongside De-Click smoothing (0.5 to 25 ms), Wet Mix (0 to 100%), Output Gain (-18.0 to +18.0 dB), and Master bypass. Audio processing is stereo in/out with 0 samples of reported latency.

The plugin opens on `Club Stutter` and includes 36 factory patterns (exposed in both the editor and the DAW program list) covering stutters, gates, half-time, fills, tape stops, risers, drop chops, builds, and washes. Workflow tools include Undo/Redo (`Cmd/Ctrl+Z`, `Shift+Cmd/Ctrl+Z`), A/B slots (`A>B`, `B>A`), searchable user presets with favorites in `Documents/Alan Marcero/openGlitchFX/Presets`, right-click `Lock Param`, right-click MIDI CC (0-127) mapping on knobs and sequencer pads, UI scale selection, and four themes (`Cyber Neon`, `Industrial Amber`, `Acid Matrix`, `Arctic Glitch`).

## Signal path

Active steps run enabled effects through the rack with RMS loudness guards on nonlinear stages (Wavefold, Comb Reso, Saturation, and multi-FX combinations) and post-fader send gating on Ping-Pong and Comb Reso so tails decay naturally past disabled steps.

| Code | Effect | Processing |
| --- | --- | --- |
| `BC` | Bitcrush | 2x oversampled bit-depth and packet bitrate quantization |
| `DS` | Downsample | Anti-aliased PolyBLEP sample-and-hold clock divider |
| `ST` | Stutter | Dual-head overlap-add crossfading beat repeater |
| `TS` | Tape Stop | Circular varispeed ring buffer with polyphase sinc resampling |
| `RM` | Ring Mod | Sine-carrier harmonic ring modulator |
| `RV` | Reverse | Hermite-interpolated overlapping dual-grain reverse player |
| `CH` | Chopper | Tempo-synced rhythmic gate slicer across joined pads |
| `PG` | Pitch Glitch | WSOLA pitch-synchronous dual-grain octave and interval jumper |
| `CR` | Comb Reso | Short-delay damped feedback resonator with post-fader send tail |
| `WF` | Wavefold | Multi-stage harmonic wavefolder with DC blocker |
| `CO` | Chorus | Modulated stereo delay ensemble |
| `FL` | Flanger | Thiran fractional-delay feedback sweep |
| `PH` | Phaser | 12-stage ZDF allpass filter sweep |
| `PP` | Ping-Pong | Band-limited (120 Hz-7 kHz) tempo-synced stereo echo with send tail |
| `SA` | Saturation | Tanh drive stage with DC blocking |

## Installation

Install with [OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) (recommended) to download and place plugin binaries automatically.

For manual installation on Windows x64, download the archives you need from the [latest GitHub Release](https://github.com/alanmarcero/openGlitchFX/releases/latest) and extract them:

- VST3 (`openGlitchFX-VST3-Windows.zip` -> `openGlitchFX.vst3`): copy to `C:\Program Files\Common Files\VST3`
- Standalone (`openGlitchFX-Standalone-Windows.zip` -> `openGlitchFX.exe`): extract and run from any folder

If macOS release archives are published later, standard plugin folders are `/Library/Audio/Plug-Ins/VST3` and `/Library/Audio/Plug-Ins/Components` (AU). Rescan plugins in your DAW after copying files.

## Formats and platforms

`CMakeLists.txt` builds `VST3` on all platforms, `AU` on macOS, and `Standalone` on Windows and macOS (`OGFX_FORMATS`).

All plugins in this collection are in beta. Prebuilt GitHub releases currently ship Windows x64 binaries (`openGlitchFX-VST3-Windows.zip` and `openGlitchFX-Standalone-Windows.zip`), while macOS and Linux release builds are not yet kept up to date.

## Build from source

Requires CMake 3.22 or newer and a C++20 compiler. CMake fetches JUCE 8.0.9 and Catch2 v3.9.1 via `FetchContent`.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

On multi-config generators such as Visual Studio or Xcode, pass `-C Release` to `ctest`.

## License

GNU Affero General Public License v3.0 (AGPL-3.0). See [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). JUCE remains under its own license.
