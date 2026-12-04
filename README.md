# TechnoRumble

TechnoRumble is a techno kick-and-rumble instrument for Windows (VST3, JUCE 8). Play a MIDI note: it plays the **punch** (a kick) and builds a **rumble** from it with up to three effect chains. Then it ducks the rumble under the punch, blends the two and clips the result.

It shares its look with **MelodyMagic** and **Virus Delay**: the same black and orange palette, knobs, panels and LCDs, all drawn as vectors.

> "TechnoRumble" is a working name until the final one is chosen.

![Rumble chains](docs/chains.png)

## Installing

Every push to `main` builds the plugin on GitHub Actions and runs the unit tests and pluginval (strictness 10). It then commits a zipped build to the **`builds-windows`** branch.

1. Download `TechnoRumble-VST3-Windows-x64-build-<number>.zip` from that branch, or from the run's artifacts.
2. Unzip `TechnoRumble.vst3` into `C:\Program Files\Common Files\VST3\`.
3. Rescan plugins in your DAW, and load TechnoRumble as an instrument.

## Using it

The strip at the top shows the signal flow: **IN → RUMBLE CHAINS → BLEND → OUT**. Click a section to open its tab.

**Rumble chains.** Each card is one chain of modules fed by the punch. There are five module types: Reverb, Delay, Distortion, EQ/Filter and Gain.

* **RANDOM** builds a new chain. It always has a reverb, and it is loudness-matched to the others.
* **SPACE / DRIVE / TONE** are macros that move every module in the chain that responds to them. A macro is dimmed when nothing in the chain responds. **LEVEL** sets the chain's volume.
* The card's buttons are **S** (solo), **lock**, **power**, **remove**, and **…** (copy, paste, init).
* An empty slot shows **+ Add chain**.
* **EDIT**, or a click on the waveform or the FX strip, opens the chain editor. There you add, remove, bypass and tweak modules, and drag a module's title to reorder it.

![Chain editor](docs/chain-editor.png)

**Processing** acts on all the chains together. It has a low-pass (12 / 24 / 48 dB), bass mono below a frequency, stereo width above it, a low-shelf tone and drive. The display shows the rumble's spectrum, the live output and the processing curve.

**Blend tab.**

![Blend](docs/blend.png)

* **Volume shaping** ducks the rumble under the punch. Drag the points:
  * bottom-left: attack and depth
  * middle: hold
  * right: release
  * the line between them: the curve

  The **Shapes** menu has ready-made ones. In band mode, Low, Mid and High each get their own shape.
* **Solo view** (above the output display): hear everything, the punch, the rumble, or one chain alone.
* **Punch** comes from one of three sources:
  * the built-in kick synth
  * a loaded sample (WAV, AIFF or FLAC; you can also drop a file on the panel)
  * the **sidechain** input: route a kick from another track, and each detected hit triggers the rumble
* **Levels:** punch, rumble, blend balance, phase rotation and output.
* **Clipper:** 4x oversampled, with Hard, Soft, or a **Curve** you draw yourself.
* **Bands:** a 3-band split with minimum-phase (no latency) or linear-phase crossovers. Linear phase adds latency, which is reported to the host.

**Presets** come on four levels:

| Level  | Where it is       | What it holds                                  |
|--------|-------------------|------------------------------------------------|
| Global | top bar           | everything                                     |
| Chains | the strip         | the three chains and the processing stage      |
| Chain  | each card         | one chain                                      |
| Blend  | the strip         | the Blend tab                                  |

* **Lock** keeps a section as it is when a bigger preset loads.
* The **Library** (top bar) lists factory and user presets, with favourites, rename and delete.
* User presets are saved as files in `Documents/TechnoRumble/Presets/<Level>`, so you can copy and share them.

![Library](docs/library.png)

**Export.**

* Drag **MASTER** onto a DAW track to drop the kick as audio: one beat, at the grid set in the bottom bar.
* **STEMS** gives the punch, the rumble and each chain on its own.
* Right-click a drag button to save the WAV instead.

**Other controls.**

* **Knobs** move in whole steps of 1, whether you drag them or use the mouse wheel. Shift drags slower, and a double-click resets.
* **Undo / redo** are in the top bar (Ctrl+Z, Ctrl+Shift+Z).
* The **play button** auditions one hit.
* The **window** can be resized from 60 % to 200 %, by dragging the corner or with the zoom menu, and it remembers its size.
* The bottom bar shows what the control under the mouse does. **Tips** turns tooltips on or off, and **?** opens a quick help page.

## Building

You need CMake 3.22+ and Visual Studio 2022. JUCE 8.0.4 and Catch2 3.7.1 are downloaded automatically.

```bash
cmake -B build -A x64
```

```bash
cmake --build build --config Release --target TechnoRumble_VST3
```

```bash
cmake --build build --config Release --target TechnoRumbleTests
```

```bash
build/TechnoRumbleTests_artefacts/Release/TechnoRumbleTests.exe
```

Options:

* `-DJUCE_DIR=<path>` / `-DCATCH2_DIR=<path>`: use local checkouts.
* `-DRUMBLE_COPY_AFTER_BUILD=ON`: install the VST3 after building.
* `-DRUMBLE_BUILD_SCREENSHOT=ON`: builds a tool that renders the editor to the PNGs in `docs/`.

Code layout:

* `Source/DSP`: modules, chains, punch, processing, blend and the engine. Lock-free hand-over to the audio thread; no allocations while processing.
* `Source/State`: presets.
* `Source/UI`: the editor.
* `Tests`: the unit tests.
