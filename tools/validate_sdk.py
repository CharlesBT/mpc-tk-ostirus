"""Run the vendored SDK checks for the ARM64-only Snow instrument."""

import argparse
import os
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("MPC_SDK", ROOT / "vendor/mpc-plugin-builder-sdk"))
sys.path.insert(0, str(SDK / "tools"))
sys.dont_write_bytecode = True
import validate

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("folder")
parser.add_argument("--params")
args = parser.parse_args()
validate.REQUIRED_PLUGIN_KEYS = tuple(key for key in validate.REQUIRED_PLUGIN_KEYS if key != "file32")
raise SystemExit(validate.validate(args.folder, args.params, False))
