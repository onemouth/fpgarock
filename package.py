#!/usr/bin/env python3
"""Package onemouth.PocketRock for Analogue Pocket using stock openfpgaOS os25 (no FPGA changes)."""
import json
import os
import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SDK = Path(os.environ.get("SDK_ROOT", str(ROOT / "deps" / "openfpgaSDK"))).resolve()
RUNTIME = SDK / "runtime" / "pocket"
TPL = SDK / "src" / "sdk" / "platforms" / "pocket" / "templates"
ELF = ROOT / "build" / "pocketrock.elf"
DIST = ROOT / "build" / "dist"
AUTHOR = "onemouth"
SHORT = "PocketRock"
PLATFORM = "pocketrock"
APP = "pocketrock"
BITSTREAM = "os25"
VERSION = "1.0.0"
DATE = "2026-04-20"
ZIP_OUT = ROOT / "build" / f"{AUTHOR}.{SHORT}-v{VERSION}.zip"


def render_tpl(name: str) -> str:
    txt = (TPL / name).read_text()
    for k, v in {
        "{{AUTHOR}}": AUTHOR,
        "{{SHORT}}": SHORT,
        "{{NAME}}": "PocketRock",
        "{{PLATFORM}}": PLATFORM,
        "{{APP}}": APP,
        "{{BITSTREAM}}": BITSTREAM,
        "{{VERSION}}": VERSION,
        "{{DATE}}": DATE,
        "{{YEAR}}": "2026",
    }.items():
        txt = txt.replace(k, v)
    return txt


def main() -> None:
    if not ELF.is_file():
        raise SystemExit(f"Missing {ELF}; run `make build` first.")

    if DIST.exists():
        shutil.rmtree(DIST)

    core_dir = DIST / "Cores" / f"{AUTHOR}.{SHORT}"
    plat_dir = DIST / "Platforms"
    asset_core = DIST / "Assets" / PLATFORM / f"{AUTHOR}.{SHORT}"
    asset_common = DIST / "Assets" / PLATFORM / "common"
    for d in (core_dir, plat_dir, asset_core, asset_common):
        d.mkdir(parents=True, exist_ok=True)

    # Stock os25 bitstream + loader + OS binary (unmodified upstream v1.0.0)
    shutil.copy2(RUNTIME / f"{BITSTREAM}.rbf_r", core_dir / f"{BITSTREAM}.rbf_r")
    shutil.copy2(RUNTIME / "loader.bin", core_dir / "loader.bin")
    shutil.copy2(RUNTIME / "os.bin", asset_common / "os.bin")
    shutil.copy2(ELF, asset_common / f"{APP}.elf")
    (asset_common / f"{APP}.ini").write_text("# RockboxOS on openfpgaOS\n")

    # Core JSON metadata
    for fn in ("core.json", "audio.json", "video.json", "input.json", "interact.json", "variants.json"):
        (core_dir / fn).write_text(render_tpl(fn))

    # data.json: add "img" extension to Data 1 (slot 4) so music.img loads directly
    data_cfg = json.loads(render_tpl("data.json"))
    for slot in data_cfg["data"]["data_slots"]:
        if slot.get("id") in (4, 5, 6) and "img" not in slot.get("extensions", []):
            slot["extensions"].append("img")
    (core_dir / "data.json").write_text(json.dumps(data_cfg, indent=4) + "\n")

    # Platform JSON (put under "Other" right next to Rockbox)
    plat_cfg = json.loads(render_tpl("platform.json"))
    plat_cfg["platform"]["category"] = "Other"
    (plat_dir / f"{PLATFORM}.json").write_text(json.dumps(plat_cfg, indent=4) + "\n")

    # Validate every generated JSON file before zipping
    for jf in sorted(DIST.rglob("*.json")):
        json.loads(jf.read_text())

    # Instance JSON: maps os.bin (slot 1), rockboxos.ini (slot 2), rockboxos.elf (slot 3),
    # music.img (slot 4), and save slots 10..11
    inst = {
        "instance": {
            "magic": "APF_VER_1",
            "data_slots": [
                {"id": 1, "filename": "os.bin"},
                {"id": 2, "filename": f"{APP}.ini"},
                {"id": 3, "filename": f"{APP}.elf"},
                {"id": 4, "filename": "music.img"},
                {"id": 10, "filename": f"{APP}_0.sav"},
                {"id": 11, "filename": f"{APP}_1.sav"},
            ],
        }
    }
    (asset_core / "RockboxOS.json").write_text(json.dumps(inst, indent=4) + "\n")

    if ZIP_OUT.exists():
        ZIP_OUT.unlink()
    with zipfile.ZipFile(ZIP_OUT, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for p in sorted(DIST.rglob("*")):
            if p.is_file():
                zf.write(p, p.relative_to(DIST))

    print(f"Packaged {DIST} -> {ZIP_OUT} ({ZIP_OUT.stat().st_size:,} bytes)")
    print("NOTE: Place a FAT32 music.img (<= 4 GiB) at Assets/pocketrock/common/music.img on SD.")


if __name__ == "__main__":
    main()
