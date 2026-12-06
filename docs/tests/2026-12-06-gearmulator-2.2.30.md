# Gearmulator 2.2.30 migration · 2026-12-06

The candidate is based on `ec44d1e` with the local source changes in this checkout. Gearmulator is pinned to `451e71abb1bd4c7edb35d7fc7d514456270c7218`. See [source provenance](../../src/VENDORED.md) for the scope of the import.

The external Gearmulator dependency is pinned to 2.2.30. The Snow render queue, latency declaration, host tempo and MIDI fallback, and Linux Audio Send bridge use the existing MPC adapter.

## Local verification

- **Source integration.** The upstream comparison matched the existing DSP56300, mc68k and AsmJit revisions. The Git whitespace check passed.
- **BLD-02 · ARM64 module.** **Pass.** The Linux AArch64 candidate exports only `VSTPluginMain`, requires glibc up to 2.34, and has no RPATH or RUNPATH. Module SHA-256 `9f79f5d608953c9085c77deb2aa96eea96d5c1a1d726992c8f0d754dcdd4d5d5`.
- **SDK folder.** The repository validator passed with the candidate module and the declared resources.
- **BLD-03 · SDK archive.** Clean extraction verified the manifest, module hash and private data exclusion. `0-TK-OSTIRUS-0.2.0-mpc-arm64.zip` SHA-256 `979b8788cb00cd337eb58ad33a6d752b2a4f5c78e9c3978bbba09d6984a6afe4`.
- **Native checks.** The Windows x64 Snow interpreter probe booted, played and released a note, and tore down successfully. Its 44.1 kHz stereo WAV matched the 2.2.28 reference byte for byte (SHA-256 `d6554c1b37b9f2cdf18d86ada5aab10cc607c44f1b73b520eddf437399662600`). The Windows editor harness now waits for asynchronous favorite recall. All 57 checks passed on both the 2.2.28 baseline and the 2.2.30 candidate. CMake accepted the new checkout and rejected the previous version.

## MPC One Gen 2

**Not run.** The hardware session was deferred. On-device CPU, PSS and playable latency, saved-project recall, and Arrange Bounce to Audio Track (AUD-05) remain to be measured with the exact ARM64 module. For AUD-05, the bounced track must be verified after reopening with the source muted.
