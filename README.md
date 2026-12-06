# OSTIRUS for Akai MPC

Repository: `mpc-tk-ostirus`. Choose **OSTIRUS** in the MPC plugin browser after installing the matching package.

To upgrade a manual SDK installation from sd88me - VST - 0-TK-OSTIRUS, back up that folder outside VST2 Plugins, install TK - VST - OSTIRUS, and copy the old firmware to `ostirus/roms/firmware.bin` in the new folder before restarting MPC. For an update of TK - VST - OSTIRUS, merge the new folder into the existing one. On first load the plugin copies firmware from `VST/ostirus/roms/` and USER banks and favorites from the volume’s `OsTirusData/`. Source files remain available for rollback.

OsTIrus Snow is an MPC Plugin Builder SDK instrument for the One Gen 2. It runs Gearmulator's single-DSP Virus TI Snow in Single mode and exposes its main stereo output pair. Full Virus TI and TI2 support remains a later milestone. [OsTIrus](https://theusualsuspects.io/downloads/ostirus) · [Gearmulator](https://github.com/dsp56300/gearmulator)

## MPC instrument

Place the SDK package folder `TK - VST - OSTIRUS` in the volume's `VST2 Plugins` directory, then put your `firmware.bin` in `ostirus/roms/` inside that folder. Restart the MPC application and choose **OSTIRUS** from External Plugins. The package contains a placeholder with the firmware path.

**PLAY** provides Bank, Program, Pan and Level. Choose **Factory** or **USER A–D** in Library. The MPC preset menu lists the names in the selected bank. To browse by category, set Category, turn Browse to the desired match, and choose Load Patch. The edited Single is stored inside the MPC project, so it travels with the project even if the original USER slot or imported file is unavailable.

On **USER**, choose Store Bank and Store Slot. Use Name Position and Name Character to enter a name of up to ten characters. Set Patch Category 1 and 2, then use Arm Store followed by Confirm Store. Each of the four banks has 128 slots. The library lives under `ostirus/banks/` inside the plugin folder.

For patch exchange, create `OsTirusImport` and `OsTirusExport` on your USB or SD media, or on the drive containing the plugin. In **FILES**, use Scan Imports, choose a file and use Load File. Export Patch writes the current edited Single as both `.syx` and `.mid`. Import applies the sound to the current edit buffer. Store it separately to keep a reusable USER patch. One compatible Single per file is supported.

The editor gives direct access to oscillator, voice, filter, envelope, modulation, effects, and arpeggiator parameters. CONTROL assigns the destinations of the three Soft Knobs on PLAY. The skin includes Screen and Program Q-Link maps for both hardware layouts.

Tap **PANIC** on **PLAY** or **PRESETS** to stop sounding notes and release sustain. The selected patch and its edits are retained, and you can play new notes immediately.

Open **PRESETS** beside **FILES** for preset shortcuts. **RANDOM** loads a preset from the current bank and category and skips the current preset when another matches. **+FAV** adds the selected Factory or USER preset to **Favorites**. Select a favorite and tap **Load Fav** to recall it across banks. **-FAV** removes the currently loaded preset from the list. Favorites are saved in `ostirus/Favorites/` inside the plugin folder. They refer to bank slots, so a favorite USER slot follows any new patch you save there.

To recall favorites from the MPC pads, stop the transport and choose **Chromatic** in **Pad Perform**. Set pad 1 to **C0** and pad 2 to **C#0** using bank A and the octave controls as needed. On **PRESETS**, turn **Pad Favourites** or double-tap it to choose a range. The four ranges cover the first 64 entries in the **Favorites** list. Empty positions keep the current sound. Choose **OFF** to play those notes again. The mode returns to **OFF** when a project opens.

In **INPUT**, enable Audio Send to receive stereo audio from [Pryonix Audio Send 1.0.1](https://github.com/dnkkit/OsTirusMPC/releases/tag/v1.0.0) on a track or pad. Input Mode and Input Select control the Virus input. Direct Sound switches the output to the stereo input for monitoring. Input and output meters show peak level, and the output clip indication holds for one second. The companion bridge serves one receiving instance per MPC process.

MIDI channel messages are routed to the Snow's Single part. The adapter forwards host tempo and transport through Gearmulator and uses incoming MIDI clock when host tempo and position are unavailable. A worker boots the engine and renders into a bounded queue. The shared library reports 1,280 samples of latency at the engine's native rates, including the 1,024-sample worker reserve.

Build the SDK module with an AArch64 Linux toolchain targeting the MPC firmware. Set `GEARMULATOR_ROOT` to the [pinned source checkout](src/VENDORED.md), including submodules. `MPC_SDK` can override the default vendored SDK in CMake and in the packaging tool.

```sh
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=/path/to/aarch64-toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release -DGEARMULATOR_ROOT=/path/to/gearmulator \
  -DOSTIRUS_MPC_PLUGIN=ON -DDSP56K_FORCE_INTERPRETER=OFF
cmake --build build --target ostirus_mpc ostirus_host_sim
python tools/package_sdk.py build/ostirus-arm64.so /path/to/gearmulator build/package
```

## Starting point

The committed [Osirus port](../mpc-vst-osirus/) at `6e75a65` provided the MPC packaging and SDK reference. The Snow instrument uses the SDK state and audio contracts, with a VST dispatcher for the live preset menu and Gearmulator [2.2.28](https://github.com/dsp56300/gearmulator/releases/tag/2.2.28) as its engine. For future updates, compare applicable patches against [Gearmulator 2.2.29](https://github.com/dsp56300/gearmulator/releases/tag/2.2.29), including MIDI clock behaviour at playback start, seeks and loops.

The existing `virusLib` includes `DspSingleSnow` and `DspMultiTI`. Reuse the DSP library and relevant MPC adapter patterns. Give OsTIrus its own plugin UID, state format version and resource paths. Adapt firmware selection, sample rates, stereo output routing and preset handling for the TI family. The Osirus adapter selects A/B/C firmware and hard-codes a 46,875 Hz engine rate. Use rates supported by the selected TI-family engine and account for resampling when the host rate differs.

Keep firmware and private banks as local fixtures. Stage the firmware as `ostirus/roms/firmware.bin` in the local test installation and record its SHA-256 in the test report. Package the ARM64 module, MPC manifest, original MPC skin and applicable license notices.

## Native Snow probe

Use the Gearmulator source snapshot at `451e71abb1bd4c7edb35d7fc7d514456270c7218` with its recursively initialized submodules, a C++17 toolchain, CMake 3.18 or newer, and Python 3. From this directory, configure a Release build and build the probe:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGEARMULATOR_ROOT=/path/to/gearmulator
cmake --build build --config Release --target ostirus_snow_probe
```

Pass the executable, local firmware ZIP or `firmware.bin`, and the path for a new WAV to the runner. Adjust the executable path for the generator, for example `build/ostirus_snow_probe.exe` with Ninja on Windows.

```sh
python test/run_snow_probe.py build/ostirus_snow_probe /path/to/firmware.zip snow-note.wav
```

The probe boots Gearmulator's Snow device in Single mode at 44.1 kHz, selects zero-based program 1 from the first bank, and plays MIDI note 60. It moves the held note from centre to left to right, then sends note-off. It checks the signal on both channels and the response to panning and release. A passing run writes the main stereo pair as a 16-bit PCM WAV. The runner passes the firmware to the probe in memory and bounds execution to 120 seconds.

The probe defaults to the DSP interpreter for functional checks. `-DDSP56K_FORCE_INTERPRETER=OFF` enables the native JIT for a separate run. The MinGW build applies Windows header compatibility and adapts the legacy debugger thread-name notification in the build directory.

## Firmware check

On 2026-12-05, the supplied `firmware_20231031.zip` passed its ZIP integrity check. Gearmulator 2.2.28's `ROMUnpacker` extracted a 1 MiB DSP payload for each of Snow, TI and TI2, plus two, one and two preset blocks respectively. The native Snow interpreter probe then booted the DSP and rendered the note and release to a verified stereo WAV. [Test report](docs/tests/2026-12-05-snow-probe.md)

The same probe also passed with the ARM64 JIT on an MPC One Gen 2 running MPC OS 3.10.1.12. The queued run confirmed Snow boot, the main stereo pair and note release. [ARM64 hardware report](docs/tests/2026-12-05-snow-arm64-jit.md)

## Milestones

1. **Engine probe.** Identify the Snow image with Gearmulator's firmware loader, boot the device and render a note to stereo. Check both channels, note-off and clean shutdown. Record the firmware hash, DSP rate, and audio onset. Use a known patch and compare against the upstream desktop instrument with the same model and firmware.
2. **MPC instrument.** Add a small MPC interface for firmware status, bank and preset selection, and essential sound controls. Test save and reload, sample offsets for MIDI, tempo and transport for a tempo-synced patch, and stability with two instances. Build and validate the ARM64 module and manifest locally.
3. **One Gen 2 qualification.** Submit the package, hashes and test project through the [shared queue](../mpc-one-gen2-queue.md). Measure cold boot, note onset, sustained-chord CPU, memory, dropouts, and teardown. Check [Bounce to Audio Track `AUD-05`](../akai-mpc-plugin-bounce/references/validation.md#application-mpc--aud-05) in the MPC app. Confirm that the clip plays on the audio track after reopening the project with the source muted, and check live playback after rendering.
4. **TI and TI2.** Qualify the dual-DSP paths with their own firmware selections, routing tests, and measurements. Evaluate multitimbral mode, extra outputs and OsTIrusFX after the instrument milestones.
