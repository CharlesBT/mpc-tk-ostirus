"""Assemble, validate and zip the ARM64 SDK package without private firmware."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("MPC_SDK", ROOT / "vendor/mpc-plugin-builder-sdk"))
sys.path.insert(0, str(SDK / "tools"))
sys.dont_write_bytecode = True
from gen_ui import Obj, button_data, dump_json, entry

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("module", type=Path)
parser.add_argument("gearmulator", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
manifest = json.loads((ROOT / "plugin.json").read_text(encoding="utf-8"))
name = manifest["name"]
folder = args.output / f"{manifest['manufacturer']} - VST - {name}"
folder.mkdir(parents=True, exist_ok=False)
binary_path = folder / manifest["file64"]
binary_path.parent.mkdir()
shutil.copyfile(args.module, binary_path)
shutil.copyfile(ROOT / "plugin.json", folder / "plugin.json")
shutil.copyfile(SDK / "LICENSE", folder / "MPC-Plugin-SDK-LICENSE.txt")
shutil.copyfile(args.gearmulator / "LICENSE.md", folder / "Gearmulator-LICENSE.md")
shutil.copyfile(ROOT / "src/pryonix/COPYING", folder / "GPL-3.0.txt")
shutil.copyfile(ROOT / "src/pryonix/LICENSE-vst-abi", folder / "Audio-Send-ABI-LICENSE.txt")
shutil.copyfile(ROOT / "src/VENDORED.md", folder / "SOURCE-NOTICES.md")
(folder / "version.xml").write_text(
    '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n'
    f"    <version>{manifest['version']}.0</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n",
    encoding="utf-8",
)
rom = folder / "ostirus/roms"
rom.mkdir(parents=True)
(rom / "README.txt").write_text("Place your Virus TI firmware.bin in this directory.\n", encoding="utf-8")

banks = folder / "ostirus/banks"
banks.mkdir()
(banks / "README.txt").write_text("The plug-in stores USER A-D slots here.\n", encoding="utf-8")

parameters = args.output / "skin-parameters.json"
layout = args.output / "skin-layout.json"
blocks = ("SnowControls.inc", "SnowParameters.inc", "SnowActions.inc")
pattern = re.compile(r'^SNOW_(CONTROL|PARAM)\(\w+, "([^"]+)", (.*), "([^"]+)"\)$')
entries = []
dynamic_text = {"Patch Name", "Status", "Output Clip"}
pad_label = "Pad Favourites"
pad_choices = ["OFF", "1-16", "17-32", "33-48", "49-64"]
for block in blocks:
    for line in (ROOT / "src" / block).read_text(encoding="utf-8").splitlines():
        if match := pattern.fullmatch(line):
            definition, label, values, page = match.groups()
            fields = values.split(", ")
            # Boolean replacement strings hide the plug-in's live text on MPC.
            kind = "int"
            if label == pad_label:
                kind = "choice"
            elif definition == "CONTROL" and fields[:2] == ["0", "1"] and label not in dynamic_text | {"Firmware"}:
                kind = "bool"
            entries.append((label, page, kind))
indices = {name: index for index, (name, _, _) in enumerate(entries)}
parameters.write_text(json.dumps({
    "params": [
        {"index": i, "name": label, "kind": kind,
         **({"choices": ["Off", "On"]} if kind == "bool" else {"choices": pad_choices} if kind == "choice" else {})}
        for i, (label, _, kind) in enumerate(entries)
    ],
}), encoding="utf-8")
spec = json.loads((ROOT / "ui.json").read_text(encoding="utf-8"))
program_links = spec.pop("programQLinks")
function_keys = {
    name: (key, sub)
    for key, pages in enumerate(spec.pop("functionKeys"))
    for sub, name in enumerate(pages)
}
display_only = {"Firmware", "Status", "Patch Name", "Input L", "Input R", "Output L", "Output R", "Output Clip"}
red_button_faces = {"PANIC": "panic-red.png", "RANDOM": "random-red.png",
                    "+FAV": "fav-add-red.png", "-FAV": "fav-remove-red.png"}
qlink_excluded = display_only | red_button_faces.keys() | {"Load Fav"}
for page in spec["pages"]:
    labels = page.get("controls", [label for label, tab, _ in entries if tab == page["name"]])
    page["controls"] = [
        {"param": label, "widget": "fader" if label in display_only else
         "switch" if entries[indices[label]][2] == "bool" else "knob",
         **({"overlay": "menu"} if label == pad_label else {})}
        for label in labels
    ]
layout.write_text(json.dumps(spec), encoding="utf-8")
skin = folder / "Plugin Skins"
subprocess.run([sys.executable, str(SDK / "tools/gen_ui.py"), "--params", str(parameters),
                "--ui", str(layout), "--out", str(skin)], check=True)
# Read objects as pairs so repeated SDK widget keys survive customization.
tui_path = skin / "TUI.json"
tui = json.loads(tui_path.read_text(encoding="utf-8"), object_pairs_hook=Obj)
tabs = dict(dict(tui)["pageData"])["tabs"]
if len(tabs) != len(spec["pages"]):
    raise RuntimeError("The generated UI did not expose one function slot per page.")
button_locations = set()
for tab in tabs:
    fields = dict(tab)
    tab_name = fields["tabName"]
    key, sub = function_keys[tab_name]
    tab[:] = [(name, {"fnKeyIndex": key, "fnKeySubIndex": sub}.get(name, value)) for name, value in tab]
    controls = dict(fields["componentDefinition"])["componentsData"]
    for index, control in enumerate(controls):
        control_fields = dict(control)
        label = dict(control_fields["componentData"])["name"]
        face = red_button_faces.get(label)
        if face is None:
            continue
        x, y, width, height = map(int, dict(control_fields["bounds"])["bounds"].split())
        button_width, button_height = 183, 84
        bounds = f"{x + (width - button_width) // 2} {y + (height - button_height) // 2} {button_width} {button_height}"
        # Use the lit face in both transient states. The red light identifies the action.
        controls[index] = entry(label, "Button", button_data(face, face, 1, 1), bounds,
                                "Yes", "Hide", "Always", remap=[("Data", f"Parameter {indices[label]}")])
        button_locations.add((tab_name, label))
if button_locations != {("PLAY", "PANIC")} | {("PRESETS", label) for label in red_button_faces}:
    raise RuntimeError("The red action buttons do not match the PLAY and PRESETS layouts.")
for face in red_button_faces.values():
    shutil.copyfile(ROOT / "skins" / face, skin / face)
tui_path.write_text(dump_json(tui) + "\n", encoding="utf-8")
qlink_path = skin / "Q-Links.json"
qlinks = json.loads(qlink_path.read_text(encoding="utf-8"))
for row, page in zip(qlinks["Screen Mode Q-Links"]["map"], spec["pages"]):
    key, sub = function_keys[page["name"]]
    row["Tab"], row["SubTab"] = key + 1, sub + 1
    for key, index in row["Q-Links"].items():
        if index < 0 or entries[index][0] in qlink_excluded:
            row["Q-Links"][key] = -1
qlinks["Program Mode Q-Links"] = {f"Q-Link {i}": indices[label] for i, label in enumerate(program_links, 1)}
qlink_path.write_text(json.dumps(qlinks, indent=2), encoding="utf-8")
# The eight-knob layout consumes the same full map in two banks.
(skin / "Q-Links - 8by1.json").write_text(json.dumps(qlinks, indent=2), encoding="utf-8")
subprocess.run([sys.executable, str(ROOT / "tools/validate_sdk.py"), str(folder), "--params", str(parameters)], check=True)
package = args.output / f"0-TK-OSTIRUS-{manifest['version']}-mpc-arm64.zip"
with ZipFile(package, "x", ZIP_DEFLATED) as archive:
    for path in sorted(folder.rglob("*")):
        if path.is_file():
            archive.write(path, path.relative_to(args.output).as_posix())
with ZipFile(package) as archive:
    if archive.testzip() is not None or archive.read(binary_path.relative_to(args.output).as_posix()) != args.module.read_bytes():
        raise RuntimeError("Archive integrity check failed")
print(package.resolve())
