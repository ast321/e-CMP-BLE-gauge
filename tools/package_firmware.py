import argparse
import hashlib
import json
import os
import re
import shutil
import struct
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
FLASH_SIZE = 0x400000
TABLE_ADDRESS = 0x8000
TABLE_SIZE = 0xC00
NVS_ADDRESS = 0x9000
NVS_SIZE = 0x5000
APP_ADDRESS = 0x10000
APP_SIZE = 0x140000
ESP32_C3_CHIP_ID = 5


def is_c3_image(data):
    return len(data) >= 24 and data[0] == 0xE9 and int.from_bytes(data[12:14], "little") == ESP32_C3_CHIP_ID


def package_notices(site, version, library_root):
    profile = (ROOT / "e-CMP-gauge/sketch.yaml").read_text(encoding="utf-8")
    notices = (ROOT / "THIRD-PARTY-NOTICES.md").read_text(encoding="utf-8")
    for name, number in re.findall(r"- (?:platform: )?([\w:-]+) \(([\d.]+)\)", profile):
        display_name = "Arduino ESP32 core" if name == "esp32:esp32" else name
        if f"{display_name} {number}" not in notices:
            raise ValueError(f"Update THIRD-PARTY-NOTICES.md for {name} {number}")

    licenses = {path.name: path for path in (ROOT / "licenses").glob("*.txt")}
    if library_root:
        # Arduino CLI installs isolated profile libraries under its data directory.
        for manifest in library_root.rglob("library.properties"):
            properties = dict(line.split("=", 1) for line in manifest.read_text(
                encoding="utf-8", errors="replace").splitlines() if "=" in line)
            name = properties.get("name")
            if f"- {name} ({properties.get('version')})" not in profile:
                continue
            for filename, destination in {
                "LovyanGFX": [("license.txt", "LovyanGFX.txt")],
                "NimBLE-Arduino": [("NOTICE", "NimBLE-NOTICE.txt"), ("LICENSE", "Apache-2.0.txt")],
                "ArduinoJson": [("LICENSE.txt", "ArduinoJson.txt")],
            }.get(name, []):
                licenses[destination] = manifest.parent / filename
        for name in ("LovyanGFX.txt", "NimBLE-NOTICE.txt", "ArduinoJson.txt"):
            if name not in licenses or not licenses[name].is_relative_to(library_root):
                raise ValueError(f"Missing release profile library for {name}")

    (site / "licenses").mkdir(exist_ok=True)
    for name, path in licenses.items():
        shutil.copyfile(path, site / "licenses" / name)
    (site / "THIRD-PARTY-NOTICES.txt").write_text(notices, encoding="utf-8")
    repo = "https://github.com/" + os.environ.get("GITHUB_REPOSITORY", "ast321/e-CMP-BLE-gauge")
    ref = os.environ.get("GITHUB_SHA") or ("main" if version == "preview" else version)
    source = (
        f"e-CMP Gauge {version}\n"
        f"Application source: {repo}/archive/{ref}.zip\n"
        f"Build instructions: {repo}/blob/{ref}/docs/build.md#build-a-preview-or-publish-a-release\n"
        f"Dependency sources: {repo}/blob/{ref}/THIRD-PARTY-NOTICES.md\n"
        "See THIRD-PARTY-NOTICES.txt and licenses/ in the firmware ZIP.\n"
    )
    if version == "preview" and ref == "main":
        source += "Local preview. The main branch may differ from your working copy.\n"
    (site / "SOURCE.txt").write_text(source, encoding="utf-8")
    return ["SOURCE.txt", "THIRD-PARTY-NOTICES.txt", *(f"licenses/{name}" for name in sorted(licenses))]


def package(version, install, update, library_root=None):
    app_end = APP_ADDRESS + len(update)
    if not is_c3_image(install) or not is_c3_image(update):
        raise ValueError("Both inputs must be ESP32-C3 flash images")
    if len(update) > APP_SIZE or len(install) > FLASH_SIZE or install[APP_ADDRESS:app_end] != update:
        raise ValueError("The merged image must contain the same app at 0x10000 and fit the 4 MB layout")
    if any(byte != 0xFF for byte in install[app_end:]):
        raise ValueError("The merged image contains data after the application")

    table = install[TABLE_ADDRESS:TABLE_ADDRESS + TABLE_SIZE]
    partitions = {}
    for offset in range(0, len(table), 32):
        magic, kind, subtype, address, size = struct.unpack_from("<HBBII", table, offset)
        if magic != 0x50AA:
            break
        partitions[kind, subtype] = (address, size)
    if partitions.get((0, 0x10)) != (APP_ADDRESS, APP_SIZE) or partitions.get((1, 2)) != (NVS_ADDRESS, NVS_SIZE):
        raise ValueError("Expected the standard 4 MB partition layout")
    if install[NVS_ADDRESS:NVS_ADDRESS + NVS_SIZE] != b"\xff" * NVS_SIZE:
        raise ValueError("The install image must clear the settings partition")

    output = ROOT / ".build" / "release" / version
    site = output / "site"
    firmware = site / "firmware"
    firmware.mkdir(parents=True, exist_ok=True)
    notice_files = package_notices(site, version, library_root)
    shutil.copyfile(ROOT / "LICENSE", site / "LICENSE.txt")
    shutil.copyfile(ROOT / "e-CMP-gauge" / "FONT-LICENSE.txt", site / "FONT-LICENSE.txt")
    for name in ("index.html", "installer.js"):
        shutil.copyfile(ROOT / "installer" / name, site / name)
    (site / "images").mkdir(exist_ok=True)
    shutil.copyfile(ROOT / "installer" / "images" / "gauge-soc.png", site / "images" / "gauge-soc.png")

    metadata = {"version": version, "partitionTableMd5": hashlib.md5(table).hexdigest()}
    for action, data in (("install", install[:app_end]), ("update", update)):
        name = f"e-CMP-gauge-{action}.bin"
        (firmware / name).write_bytes(data)
        metadata[action] = {
            "file": name,
            "bytes": len(data),
            "md5": hashlib.md5(data).hexdigest(),
            "sha256": hashlib.sha256(data).hexdigest(),
        }
    (firmware / "images.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")

    files = ("LICENSE.txt", "FONT-LICENSE.txt", "index.html", "installer.js",
             "images/gauge-soc.png", "firmware/images.json",
             "firmware/e-CMP-gauge-install.bin", "firmware/e-CMP-gauge-update.bin")
    archive = output / f"e-CMP-gauge-{version}-firmware.zip"
    temporary_archive = archive.with_suffix(".tmp")
    with ZipFile(temporary_archive, "w", ZIP_DEFLATED) as bundle:
        for name in (*files, *notice_files):
            bundle.write(site / name, name)
    temporary_archive.replace(archive)
    return archive


def main():
    parser = argparse.ArgumentParser(description="Package the Arduino merged and app ESP32-C3 images")
    parser.add_argument("version", help="Release tag or preview")
    parser.add_argument("merged_image", type=Path)
    parser.add_argument("app_image", type=Path)
    parser.add_argument("--library-root", type=Path, help="Collect notices from installed release libraries")
    args = parser.parse_args()
    if not re.fullmatch(r"preview|v\d+\.\d+\.\d+(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?", args.version, re.ASCII):
        parser.error("Use a version like v0.1.0, v0.1.0-beta.1, or preview")
    try:
        print(package(args.version, args.merged_image.read_bytes(), args.app_image.read_bytes(), args.library_root))
    except (OSError, ValueError) as error:
        parser.exit(1, f"Firmware packaging failed: {error}\n")


if __name__ == "__main__":
    main()
