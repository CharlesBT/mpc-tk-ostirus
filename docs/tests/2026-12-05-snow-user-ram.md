# OsTIrus Snow 0.2.0 · USER, patch transfer and memory

Ticket 61 reserved a physical MPC One Gen 2, product ACVA3, with MPC OS 3.10.1.12. The corrected ARM64 JIT module was `a56b34dbc763ea311289e662aab00a249faf0c5da83d5a75edd2ac6bbaeb9343`. The archive was `5a1798f3bc22f74c69da6527854c5dce24dee100ccb220c719cacb26ef64f802`. The device verified the original Snow firmware, SHA-256 `8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.

## Q-Links

Ticket 60 opened the OSC page and displayed the Screen group on the corrected package. No physical encoder rotation was confirmed in that run. Ticket 61 kept the reservation while the user turned the four physical encoders.

| Mode | Physical result |
|---|---|
| Screen, OSC | Osc 1 Pitch changed from 64 to 75, Osc 2 Width from 0 to 13, and Osc Level from 92 to 102. Osc 1 Mode stayed at 1 after the first sweep and after a confirmed half-turn of the top encoder, identified by the MPC as Q-Link 13. A touch drag changed Osc 1 Mode from 1 to 5. |
| Track, SDK Program assignments | All four active assignments reacted to rotation. Pan changed from 64 to 75, Cutoff 2 from 48 to 1, Osc Balance from 0 to 1, and Cutoff 1 from 60 to 1. The Cutoff reductions occurred after the requested clockwise sweep. This confirms routing and response. The expected direction and scale of the Cutoff changes remain unverified. |

Ticket 61 records supplemental `PAR-02` as Fail for the unresponsive Screen assignment. The eight-knob layout passed static validation in the package checks. A compatible physical model was unavailable. The original Screen mode was restored.

### Q-Link 13 follow-up

A host update smaller than the next integer step used to round to the current oscillator mode. The Snow edit-buffer readback then reset the normalized host value to that integer, so repeated small changes could never accumulate. The fix publishes the edit-buffer value only when the displayed integer actually changes. The standard and eight-knob maps are byte-identical to ticket 61 and both bind OSC Screen Q-Link 13 to parameter 31, `osc1Mode`.

The Windows VST regression sends ten separate increments of 1/127, reading the value back and processing audio between increments. The earlier module failed to advance from mode 1. The corrected module advanced to mode 2, then returned to mode 1 with negative increments. The same test passed on the MPC's ARM64 host harness using the exact ticket 72 module, SHA-256 `4eff5705f57991a09c7847ea2f0b027a296b2c24c708d070abc673fef6b7df7d`. The package validator reported zero errors and zero warnings. Evidence is in hardware session `2026-12-05-release-followup-01`.

The MPC application loaded the exact ARM64 module. On the OSC page, touch moved Osc 1 Mode from 1 to 7, then to 5. The other three parameters in the Screen group retained their values. After saving and reopening, the page displayed mode 5 and the track played stereo audio. REL-01, UI-02 and STA-04 passed. PAR-02 remains blocked for physical rotation in this remote session. The compatible physical eight-knob layout remains to be tested. The temporary package and project were removed under the reservation.

## Patch transfer and USER bank

The device had no removable volume mounted. The application exercised the internal-volume fallback with temporary `OsTirusImport` and `OsTirusExport` folders. The FILES page loaded `QA Snow.syx`, exported both formats, rejected a deliberately corrupted checksum as `Invalid Single`, and loaded `QA Snow.mid` after switching to the `DualiTI BC` factory patch. The exported SysEx and MIDI files decoded to the same 512-byte Single as the input fixture.

USER A slot 001 was empty at the start. Confirm Store displayed `Arm store first` while unarmed. Arm Store followed by Confirm Store created `001 QA Snow`. The resulting bank file decoded to the same Single as the test fixture. Single payload SHA-256 `94019ab13b4a0666cceb8dff8dbd1a5eb04707498ca526e1e8b83dbb48d89e09`. The project was closed without saving the imported edit buffer. A newly opened instance found `001 QA Snow` in USER A and Load Patch recalled it.

## Cold-start memory

Recorded the Linux boot ID before and after a device restart. Kept the same app process for the project comparisons. The three disposable 120 BPM projects used the same track layout, with zero, one or two Snow instruments and a matching MIDI phrase on each active Snow track. The mixer showed stereo playback on both Snow tracks in the two-instance project.

Measurements are in MiB, rounded. PSS and private hugetlb are reported separately. The available-memory column is system-wide and includes activity outside the Snow.

| Setup | Available RAM | App PSS | App private hugetlb | Filmstrip cache |
|---|---:|---:|---:|---:|
| Before device restart, project selector | 681 | 367 | 660 | 1,958 |
| After restart, project selector | 3,037 | 358 | 268 | 0 |
| Zero Snow instances, steady | 2,421 | 367 | 496 | 424 |
| One Snow instance, steady | 2,089 | 407 | 764 | 432 |
| Two Snow instances, steady | 1,769 | 445 | 1,044 | 432 |
| Return to zero instances after two | 2,377 | 386 | 520 | 424 |
| Return to zero after the warm transfer cycle, 60 seconds | 2,381 | 386 | 520 | 424 |

During loading, the lowest available memory was 2,040 MiB for one Snow and 1,708 MiB for two. The highest sampled PSS during two-instance playback was 477 MiB. The first return to the zero-instance project released the module mappings and returned the app to 44 threads and 59 descriptors, matching the first zero-instance project. Relative to that project it retained 18.5 MiB PSS and 24 MiB private hugetlb within the app process. Both residuals held at the same levels on the next removal. The counters do not identify their allocation owner. The low-memory dialog observed in ticket 59 did not recur in the cold-start run.

The three queued cases, `CNT-01`, `CNT-02` and `LIF-02`, passed. Removable-media routing remains untested. The temporary instrument, projects, transfer folders and USER A test slot were removed under the reservation. The application service was active at release. Ticket 61 is `done`.

Raw samples, captures, projects and copies of the test transfers are under `.tmp/hardware/mpc-one-gen2/2026-12-05-ostirus-020-lifecycle/` at the workspace root.
