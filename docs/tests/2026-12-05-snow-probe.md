# Virus TI Snow native probe · 2026-12-05

Windows x64, CMake 4.4.5, Ninja 1.13.2 and MinGW GCC 11.2.0, Release with the DSP interpreter. The probe selects `DeviceModel::Snow`, uses Single mode and renders the main stereo pair at 44.1 kHz in blocks of up to 64 frames. The fixture is `firmware.bin` from the local `firmware_20231031.zip`.

| Input or artifact | Revision or SHA-256 |
| --- | --- |
| Gearmulator 2.2.28 | `70a8632284e8602c942336a83585394fd23d870e` |
| DSP56300 | `8b731966f9792789adc39fe180a8cf68508f816a` |
| AsmJit | `3577608cab0bc509f856ebf6e41b2f9d9f71acc4` |
| `firmware.bin` | `8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a` |
| `ostirus_snow_probe.exe` | `14281c9481e79f1add609bf249c0de7ede27f79451207cb3d9c13e716c17aae5` |
| `snow-note.wav` | `d6554c1b37b9f2cdf18d86ada5aab10cc607c44f1b73b520eddf437399662600` |

| Check | Result | Observation |
| --- | --- | --- |
| Snow boot | Pass | The interpreter completed device construction in 0.213407 s. The engine reported 44.1 kHz and 12 output channels. |
| `AUD-01` engine note and release | Pass | MIDI note 60 at velocity 100, preset `Alead   BC` (first bank, zero-based program 1). Both channels carry signal during the held note. The RMS returns below 1% of the held note after note-off. |
| Stereo WAV readback | Pass | Stereo PCM16, 44.1 kHz, 165,375 frames, 3.75 s. Independent decoding confirmed the panning ratios and quiet sections. |
| Engine teardown | Pass | The device destructor returned before the probe wrote the WAV and exited with status 0. |
| Windows MinGW JIT boot | Fail | The earlier JIT build stopped during boot. The debugger observed a segmentation fault in generated DSP code. |

## WAV measurements

| Segment | RMS left | RMS right |
| --- | ---: | ---: |
| Before note-on | 0.000000 | 0.000000 |
| Note held, pan at centre | 0.075310 | 0.076155 |
| Note held, pan left | 0.123045 | 0.004288 |
| Note held, pan right | 0.002611 | 0.123323 |
| After note-off and release | 0.000043 | 0.000043 |

The left pan yielded 28.70× more RMS on the left. The right pan yielded 47.23× more RMS on the right. The MinGW compatibility code uses local build copies and headers. The Gearmulator checkout and the firmware archive were read from their existing locations. The test scope is the native emulator. The MPC Plugin Builder SDK, ARM64 JIT and MPC application are pending.

Reproduce with the [native probe instructions](../../README.md#native-snow-probe). The workspace run directory contains the console output, independent WAV readback and recording.
