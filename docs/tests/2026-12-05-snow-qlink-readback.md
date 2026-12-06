# OsTIrus Snow 0.2.0 · Q-Link readback

The candidate retains the fix for fractional host movement on stepped controls. An edit-buffer readback now sends a host display refresh only when the patch name or a displayed parameter changes. When the readback matches a host-originated edit, it leaves the normalized value and the host display alone. The Screen and Track assignments for the three affected controls retain their parameter indices.

| Target | Result |
|---|---|
| Windows editor harness, previous preset-build module | Positive and negative relative cutoff steps reached the DSP. The check for silent readback failed because the module issued a global display refresh. |
| Windows editor harness, candidate | Osc 1 Mode advanced on small positive steps and returned on negative steps. Eight positive steps raised Cutoff 1 and 2 from 47/63 to 55/71. Eight negative steps restored 47/63. The candidate passed the host display check and the existing editor suite. |
| ARM64 package | Zig Linux AArch64 Cortex-A55 Release, JIT enabled. SDK validation returned zero errors and zero warnings. Screen Q-Link 13 still maps to parameter 31. Track Q-Links 1 and 9 still map to 61 and 65. The four- and eight-knob files carry the same assignments. |

- Module SHA-256 `cf6b3c71d8ca196f360c931c2f633d34785b6079e03d8ba508c8674eddff8ce8`.
- Package SHA-256 `5e14eb1d01d47883f1abec9b9a5906164469c352140c72ff293abb4576f37bd3`.
- Firmware SHA-256 `8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.

## MPC One Gen 2

Ticket 79 loaded the exact ARM64 module in MPC OS 3.10.1.12 with the same Snow firmware. The package loaded and the OSC page displayed its controls and initial values. The user confirmed the first rotation, but the app had left OSC during that interval. The session was stopped before a controlled physical before/after comparison in Screen or Track mode. The queue records `REL-01` and the observed `UI-02` scope as Pass and `PAR-02` as Blocked. The optional ARM editor harness did not launch because the device lacked the `timeout` utility.

The test project was closed without saving. The temporary installation and staging directory were removed under the reservation. The app returned to Select Project and ticket 79 was closed. Evidence is under `.tmp/hardware/mpc-one-gen2/2026-12-05-ostirus-qlink-fix/` at the workspace root.
