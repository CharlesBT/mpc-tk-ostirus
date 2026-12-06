# Changelog

## Unreleased

### Gearmulator

- Update to Gearmulator 2.2.30 and carry forward the Snow render queue, MIDI clock, latency reporting, and Audio Send bridge. [Local migration checks](docs/tests/2026-12-06-gearmulator-2.2.30.md)

### MPC installation folder

- Store firmware, USER banks and favorites under ostirus/ and recover the existing firmware and volume-level library. [Data upgrade checks](docs/tests/2026-12-06-tk-data-layout.md)

- Use TK - VST - OSTIRUS for the SDK package. The MPC browser displays OSTIRUS by TK. The VST identifier stays the same.

### Plugin name

- Set the MPC browser name to `0-TK-OSTIRUS` in the `mpc-tk-ostirus` copy. [Name and package metadata checks](docs/tests/2026-12-06-tk-plugin-name.md)

### Features

- Recall Factory and USER favorites from MPC pads with the optional Pad Favourites control on PRESETS. [Usage and verification](docs/tests/2026-12-05-pad-favourites.md)
- Add a PANIC button on PLAY to stop stuck notes and release sustain while retaining the edited patch.
- Add a PRESETS tab with random selection in the active bank and category, plus persistent favorites shared across Factory and USER banks.
- Match the momentary PANIC button on PLAY and PRESETS to the red-lit JE-8086 button.
- Give RANDOM, +FAV and -FAV the same red-lit momentary button style on PRESETS.
- Add named preset browsing, category filtering, four USER banks, full Single project recall, and `.syx` / `.mid` transfers. [USER, Q-Link and memory checks](docs/tests/2026-12-05-snow-user-ram.md)
- Expose Snow synthesis and performance editing, Screen and Program Q-Links, stereo input with Audio Send, and peak and clip monitoring. [MPC One Gen 2 test report](docs/tests/2026-12-05-snow-editor-one-gen2.md)

- Integrate the Virus TI Snow as a stereo MPC Plugin Builder SDK instrument with Bank, Program, Pan and Level controls and an ARM64 JIT build. [MPC One Gen 2 test report](docs/tests/2026-12-05-snow-sdk.md)
- Add a native Virus TI Snow probe that boots from local firmware and checks MIDI note rendering, panning and release on the main stereo pair. [Test report](docs/tests/2026-12-05-snow-probe.md)

### Fixes

- Refresh the MPC display only when Snow edit-buffer readback changes the name or a displayed parameter. [Q-Link readback tests](docs/tests/2026-12-05-snow-qlink-readback.md)
- Preserve small host encoder increments for stepped Snow controls, including OSC Screen Q-Link 13. [Q-Link regression](docs/tests/2026-12-05-snow-user-ram.md#q-link-13-follow-up)
- Finalize static C++ objects while the Zig-built ARM64 module is still mapped during unload. [ARM64 SDK checks](docs/tests/2026-12-05-snow-sdk.md#arm64-sdk-harness-on-mpc-one-gen-2)
- Close the firmware file after reading it and release the loader's copy once the engine owns its firmware. [Memory comparison and MPC application checks](docs/tests/2026-12-05-snow-sdk.md#firmware-buffer-lifetime)
