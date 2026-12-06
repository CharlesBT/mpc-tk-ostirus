# OsTIrus Snow Pad Favourites

## Operation

Stop the MPC transport. In Pad Perform, select Chromatic and set pad 1 to C0 and pad 2 to C#0. On PRESETS, turn Pad Favourites or double-tap it and select 1–16, 17–32, 33–48 or 49–64. The pads follow the existing Favorites list order. A pad with no corresponding favorite leaves the edit buffer in place. Select OFF to play notes. The mode returns to OFF on project load.

## Verification

| Case | Environment | Result |
|---|---|---|
| PAR-02 | Windows C++ routing test | Pass. All 64 positions, MIDI channel, presses and releases, normal notes and transport bypass. |
| PAR-02, CNT-02 | Windows VST host with Snow firmware | Pass. Pad 1 recalled a favorite file saved by an earlier build. Pads 1 and 2 recalled Factory and USER favorites and updated the selection. Empty positions, Off, running transport and offline processing kept the current preset. Existing Load Fav and favorite persistence passed. |
| STA-03 | Windows VST host with Snow firmware | Pass. A state chunk extracted from the older MPC project in `2026-12-05-release-followup-01/snow-saved.xpj` restored the complete Single byte for byte and set Pad Favourites to Off. A chunk from the original 0.1.0 module restored bank, program, pan and level. |
| STA-04 | Windows VST host with Snow firmware | Pass for the plugin state. Saving with an armed range and reloading restored the Single with Pad Favourites Off. |
| BLD-01, UI-01 | ARM64 Release candidate and SDK validator | Pass with zero errors and zero warnings. Identity OTSn and the previous 198 parameter definitions match the reference package. Only the unused PRESETS Screen Q-Link 3 was assigned to the selector. Program Q-Links match the reference. |
| UI-02, PAR-02, STA-04 | MPC One Gen 2 application | Not run on this candidate. Physical pad and touchscreen checks remain pending. |

The package uses MPC Plugin Builder SDK 1.1 and Gearmulator 2.2.28, built for AArch64 Cortex-A55 with Zig 0.17.1 and glibc target 2.36. The binary requires GLIBC 2.34.

- ZIP SHA-256 `35e914232bb7a4fc45102519f0799406c48b2ad2eda8f34941e716d73f42da9d`
- ARM64 module SHA-256 `36c41845ac4de9face3a3be331c46f2ec777bfa19316098a24e175d54f4cbb22`

The package is in `build/release-0.2.0-pad-favourites/`. Local logs are in `.tmp/runs/ostirus/2026-12-05-pad-favourites-01/logs/`.
