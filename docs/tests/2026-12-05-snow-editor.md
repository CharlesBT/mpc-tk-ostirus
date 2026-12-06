# OsTIrus Snow 0.2.0 editor verification

The candidate uses MPC Plugin Builder SDK 1.1 and the pinned Gearmulator 2.2.28 engine. The VST identity is `OTSn`, with 128 host preset entries, 192 indexed parameters and stereo input and output.

| Check | Environment and result |
|---|---|
| Factory and USER browsing | Pass in the Windows VST harness. Factory names came from the ROM. Filtering USER by category found the stored patch, and Load Patch and the host preset menu selected USER D slot 128. |
| Named storage and patch transfer | Pass in a disposable Windows fixture. An unarmed write left the destination untouched. The confirmed write retained the name and cutoff. Both export formats decoded to the same patch. The import command loaded the Single, and the parser rejected a corrupt checksum. |
| Project state | Pass in the Windows VST harness. A chunk obtained from the 0.1.0 binary recalled the bank, program, pan and level. The 0.2.0 chunk recalled the same full edited Single after a program change. |
| Input and monitoring | Pass for direct stereo input monitoring and the post-level clip indication in the Windows VST harness. The ARM module includes the Linux Audio Send receiver. |
| Render at 44.1 and 48 kHz | The Windows interpreter passed 17 checks at each rate, including block sizes 32 and 512, chord rendering and all notes off. A local copy of the SDK harness excluded only the five live meter parameters from its project-state comparison. The unmodified harness flagged the natural decay of the output meters during its post-restore render. The adapted harness reported two warnings at each rate, for non-identical chunk bytes and interpreter timing. The dedicated editor harness verified equality of the full edited Single across save and restore. |
| ARM64 package and UI | Pass for ELF inspection and SDK static validation. AArch64 exports `VSTPluginMain`, its highest required GLIBC version is 2.34, and the validator returned zero errors and warnings. Checked 18 unique subpages under six function keys, matching screen maps, both Q-Link layouts and 16 Program assignments. ZIP integrity passed and the package contains no firmware or patches. |
| MPC One Gen 2 application | Pending physical checks for touch and Q-Link navigation, audio through the companion, real-time performance and `AUD-05` in the Arranger. |

ARM64 module SHA-256 `a56b34dbc763ea311289e662aab00a249faf0c5da83d5a75edd2ac6bbaeb9343`. SDK ZIP SHA-256 `ced7c9c9e507e9e84b219c93e7c6ba62f40eff3c6a0034bd63af1bbdd51fa7f9`.
