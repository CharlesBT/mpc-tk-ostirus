# 0-TK-OSTIRUS plugin name

Checked on Windows on 2026-12-06. Source snapshot copied from the original OsTIrus directory, which had no Git metadata. [Changelog](../../CHANGELOG.md)

| Case | Target | Status | Observation |
| --- | --- | --- | --- |
| Name metadata | Source | Pass | The manifest and SDK frontend declare `0-TK-OSTIRUS`. The SDK packaging script derives the install folder from the manifest name. Its Python source parses successfully. |
| BLD-02 | ARM64 | Blocked | The external Gearmulator 2.2.28 checkout required for the native frontend was unavailable. |
| BLD-03 | SDK package | Not run | Requires a linked ARM64 module from this checkout. |
| REL-01 | MPC application | Not run | Requires installation of the renamed package and verification in the browser. |

The VST UID and resource paths match the original checkout. Side-by-side installation with the original instrument has no validation for this change.
