# TK data layout and upgrade

The SDK package stages ostirus/ beside plugin.json. The engine migrates VST/ostirus/roms/firmware.bin. The editor migrates OsTirusData USER slots and favorite references together.

| Case | Environment | Result |
| --- | --- | --- |
| REL-01, local filesystem | Windows x64, MinGW GCC 11.2.0, C++17 | Pass. The shared test ran against this repository's migration header. The fixture checks byte-for-byte copies, preservation of conflicting originals, retry after a blocked destination, two simultaneous loads in one host and persistence of a deleted favourite after relaunch. |
| BLD-02, BLD-03 | Zig 0.16.0, ARM64 Linux, glibc up to 2.36 | Pass. The ARM64 validator and clean archive extraction verified the ELF, the declared binary path and root ROM and bank folders. ZIP: TK-OSTIRUS-0.2.0-mpc-arm64.zip. SHA-256: `5911c0301214877a49c3e589be05985df7f4c8ec5499db55e8ce7510b9614d46`. |
| CNT-01, CNT-02, REL-01 | Windows x64 native VST harness, Snow interpreter | Pass. A genuine firmware and USER patch plus a fixture favorite migrated with identical SHA-256. The plugin booted, loaded the migrated USER patch, and rendered audio. A new process did not recreate the deleted favorite. |
| STA-01 and editor regression | Windows x64 native VST harness, new installation | Pass on a fresh fixture rerun. The first run failed at the pad 1 factory favorite assertion. The rerun passed that assertion, preset save/restore, USER slots, and import/export. |
| REL-01, STA-04 | MPC One Gen 2 application | Blocked. A physical update and project reopen have not been verified for this candidate. |

Reproduce the filesystem check from the MPC workspace, substituting a new, empty fixture path.

```powershell
g++ -std=c++17 -Wall -Wextra -Werror -I mpc-tk-ostirus/src test-tk-data-layout.cpp -o tk-data-layout-test.exe
./tk-data-layout-test.exe ./tk-data-layout-fixture
```
