# OsTIrus Snow 0.2.0 on MPC One Gen 2

The shared queue reserved the MPC One Gen 2 running MPC OS 3.10.1.12. The instrument binary SHA-256 was `a56b34dbc763ea311289e662aab00a249faf0c5da83d5a75edd2ac6bbaeb9343`. The app loaded the temporary copy of the package and the disposable `OsTIrus 020 QA` project.

| Case | Ticket 57 result |
|---|---|
| UI-02 | Touch opened the instrument, navigated subpages and toggled audio controls. Patch Name and Status displayed `Off`. The skin's static boolean strings hid the text supplied by the plugin. |
| PAR-02 | Screen mode displayed the active Q-Link group. Touch selection moved between software Q-Link 1 and 2. Turning the physical encoders and testing the eight-knob layout remained unavailable. |
| AUD-02 | Pryonix Audio Send 1.0.1 in the bounced stereo track's insert fed the Snow. With Direct Sound on, both input and output meters showed signal in the MPC application. |
| AUD-05 | Bounce To Audio Track placed track 4 at tick zero. The saved 44.1 kHz PCM24 stereo file contained 352,800 frames (8 seconds) and had distinct left and right pan regions. The clip played after reopening, with source track 2 muted. The first frame above 0.001 full scale was 1,357, compared with 1,345 for the recorded 0.1.0 run of this fixture. |

The packaging correction omits static boolean replacement strings for Patch Name, Status and Output Clip. Only `TUI.json` changed in the archive. Ticket 58 passed the targeted application check. PLAY showed `Alead BC` and `OK`. Two touches opened FILES, where Scan Imports displayed `No import folder` and the switch returned to Off. The corrected archive SHA-256 is `5a1798f3bc22f74c69da6527854c5dce24dee100ccb220c719cacb26ef64f802`.

The application displayed a Low Memory warning while loading the test project in ticket 58. The shared filmstrip tmpfs was full. Entries predating these tests accounted for 1,861.9 MiB of allocated blocks. Entries dated during the sessions accounted for another 96.2 MiB, and 27 entries had zero length. These measurements do not isolate the individual plugins that created the cached files. The cache was left in place.

The temporary instrument, sender and project files were removed after each ticket. The application returned to its normal startup state. Both reservations were released.

## Ticket 59 · corrected package retest

Recompiled the instrument and linked the ARM64 module with Zig for `aarch64-linux-gnu.2.36`, Cortex-A55, Release and `DSP56K_FORCE_INTERPRETER=OFF`. The rebuilt module matched the corrected package byte for byte. The SDK validator returned zero errors and zero warnings. On the physical One Gen 2, the installed module and test firmware hashes matched the fixtures. The firmware SHA-256 was `8e3daea8552f9ecb1b7205bb5f81e7391dcf406e86af81fc7124dba00fb5cd6a`.

The named factory patch, USER D slot 128 with category filtering, full edited Single recall, `.syx` and `.mid` import/export, corrupt checksum rejection, direct stereo monitoring and the clip meter passed the separate Windows editor harness with the same firmware. The harness uses the Windows interpreter.

On the MPC, PLAY displayed `Alead BC` as the patch name and `OK` as the output clip status. Factory Browse selected `026 DualiTI BC`. Load Patch recalled it and returned to Off. FILES displayed `Ready`, then `No import folder` after Scan Imports. The momentary toggle returned to Off. Cutoff 1 changed from 23 to 99 by touch, was serialized as 99 and showed 99 after project reopen. Arrangement MIDI produced signal on both output meters with the Snow selected.

The new four-bar bounce played after reopening with the source track muted. The WAV contains 352,800 stereo PCM24 frames at 44.1 kHz. Full-scale RMS levels were L 0.0645 / R 0.0652 in the centered region, L 0.1003 / R 0.00392 in the left region and L 0.00390 / R 0.1046 in the right region. The saved clip starts at pulse zero with warp enabled. The first frame above 0.001 full scale was 1,325. WAV SHA-256 `c9967a318d0e9e0d6e5a1fc3b0f7fddb2b7a32a0c6df9153b747714b19fb53e5`.

Audio Send and Direct Sound passed with the Pryonix companion inserted on the bounced track. The INPUT page showed L/R input and output at 1% and 12%, respectively. The MOD FX and CONTROL pages opened and Screen group outlines followed the selected Q-Link group. Physical Q-Link encoders and the eight-knob layout remained unavailable. Ticket 59 recorded passes for `REL-01`, `AUD-01`, `AUD-02`, `AUD-05`, `UI-02` and `STA-04`. It recorded `PAR-02` as blocked for the physical controls.

The app reported low memory at 94% on project reopen. The bounce and project-state checks passed after dismissing the alert. No cache purge was performed. The temporary instrument, sender and project staging were removed before releasing the reservation. The ticket evidence is under `.tmp/hardware/mpc-one-gen2/2026-12-05-ostirus-020-recheck/` at the workspace root.

## Ticket 60 · physical Q-Links

The corrected package was loaded and verified on MPC OS 3.10.1.12. The OSC page showed the left Screen group. The four displayed values stayed at 1, 64, 0 and 92 throughout the capture sequence. No physical turn was confirmed, so the queue recorded `PAR-02` as blocked. The temporary installation was removed and the reservation was released.
