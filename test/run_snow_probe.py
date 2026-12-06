"""Run the native Snow probe without extracting the firmware to disk."""

import argparse
import hashlib
from pathlib import Path
import subprocess
from zipfile import BadZipFile, ZipFile


def read_firmware(path):
    if path.suffix.lower() == ".zip":
        with ZipFile(path) as archive:
            return archive.read("firmware.bin")
    return path.read_bytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path, help="Compiled ostirus_snow_probe executable")
    parser.add_argument("firmware", type=Path, help="firmware.bin or a ZIP containing it")
    parser.add_argument("wav", type=Path, help="Path for the new stereo WAV")
    args = parser.parse_args()

    try:
        firmware = read_firmware(args.firmware)
        print(f"Firmware SHA-256: {hashlib.sha256(firmware).hexdigest()}", flush=True)
        result = subprocess.run(
            [str(args.probe.resolve()), str(args.wav.resolve())],
            input=firmware,
            timeout=120,
        )
    except (OSError, KeyError, BadZipFile, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"FAIL: {error}\n")
    if result.returncode:
        parser.exit(1, f"FAIL: probe exited with status {result.returncode}\n")
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
