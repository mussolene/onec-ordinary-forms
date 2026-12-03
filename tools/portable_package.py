#!/usr/bin/env python3
"""Package the portable CLI and check the same form on every target."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
from xml.etree import ElementTree as ET
from zipfile import ZIP_DEFLATED, ZipFile


ROOT = Path(__file__).resolve().parents[1]
TARGETS = ("windows-x86_64", "linux-x86_64", "macos-x86_64", "macos-arm64")
PICTURE = "Items/Логотип/Picture.bmp"
MODULE = "Form/Module.bsl"
OUTPUTS = ("Form.xml", MODULE, f"Form/{PICTURE}")
FIXTURE_XML = f"""<Form id="1" name="Portable" ordinaryFormVersion="2.1">
  <Caption>Проверка предпросмотра</Caption>
  <PictureAssets><PictureAsset id="42" relativePath="{PICTURE}" format="bmp"/></PictureAssets>
  <ChildItems><Button id="2" name="Логотип"><Position><Top>12</Top><Height>24</Height><Left>8</Left><Width>96</Width></Position><Picture>42</Picture></Button></ChildItems>
</Form>
"""


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def invoke(binary, *args):
    env = {key: value for key, value in os.environ.items()
           if not key.startswith(("DYLD_", "LD_", "ICU_", "VCPKG_"))}
    if os.name == "nt":
        root = Path(os.environ["SystemRoot"])
        env["PATH"] = os.pathsep.join(map(str, (root / "System32", root)))
    else:
        env["PATH"] = "/usr/bin:/bin"
    result = subprocess.run([binary.resolve(), *args], env=env, capture_output=True,
                            text=True, encoding="utf-8", check=False, timeout=60)
    if result.returncode:
        raise ValueError(f"oof returned {result.returncode}\n{result.stdout}{result.stderr}")
    return result.stdout.strip()


def conversion(binary, command, source, output):
    report = json.loads(invoke(binary, command, source, output, "--json"))
    if report.get("ok") is not True or report.get("command") != command or Path(report["output"]) != output:
        raise ValueError(f"Unexpected {command} JSON: {report!r}")


def fixture(binary, destination):
    destination = destination.resolve()
    destination.mkdir(parents=True, exist_ok=False)
    with TemporaryDirectory(prefix="oof-fixture-") as temporary:
        directory = Path(temporary)
        (directory / "Form.xml").write_bytes(FIXTURE_XML.encode())
        picture = directory / "Form" / PICTURE
        picture.parent.mkdir(parents=True)
        picture.write_bytes(struct.pack("<2sIHHI", b"BM", 58, 0, 0, 54)
                            + struct.pack("<IiiHHIIiiII", 40, 1, 1, 1, 24, 0, 4, 0, 0, 0, 0)
                            + b"\x11\x66\xcc\x00")
        (directory / MODULE).write_bytes("// Проверка модуля\n".encode())
        conversion(binary, "build", directory / "Form.xml", destination / "Form.bin")
        conversion(binary, "dump", destination / "Form.bin", destination / "Form.xml")
        for item in OUTPUTS[1:]:
            if (destination / item).read_bytes() != (directory / item).read_bytes():
                raise ValueError(f"Fixture lost bytes in {item}")
        asset = ET.parse(destination / "Form.xml").find("./PictureAssets/PictureAsset")
        if asset is None or asset.get("relativePath") != PICTURE:
            raise ValueError("Fixture lost the relative path of its picture")


def smoke(binary, common, version):
    actual_version = invoke(binary, "--version")
    if actual_version != f"oof {version}":
        raise ValueError(f"Unexpected CLI version: {actual_version}")
    with TemporaryDirectory(prefix="oof-smoke-") as temporary:
        root = Path(temporary).resolve()
        source = root / "Вход формы 漢字" / "Form.bin"
        output = root / "Выход формы 漢字" / "Form.xml"
        source.parent.mkdir()
        output.parent.mkdir()
        shutil.copyfile(common / "Form.bin", source)
        conversion(binary, "dump", source, output)
        for item in OUTPUTS:
            if sha256(common / item) != sha256(output.parent / item):
                raise ValueError(f"Platform output differs from fixture: {item}")
        rebuilt = root / "Собранная форма.bin"
        conversion(binary, "build", output, rebuilt)
        conversion(binary, "dump", rebuilt, output)
        for item in OUTPUTS:
            if sha256(common / item) != sha256(output.parent / item):
                raise ValueError(f"Readback output differs from fixture: {item}")
    print(json.dumps({"version": actual_version, "formSha256": sha256(common / "Form.bin"),
                      "outputs": {item: sha256(common / item) for item in OUTPUTS}}, ensure_ascii=False))


def package(binary, output, target, version, dependencies, licenses):
    expected_name = "oof.exe" if target.startswith("windows-") else "oof"
    if binary.name != expected_name:
        raise ValueError(f"Expected executable name {expected_name}")
    notices = sorted(license_file for license_file in licenses.iterdir() if license_file.is_file())
    if not notices:
        raise ValueError("Package requires third-party license notices")
    manifest = json.loads(dependencies.read_text(encoding="utf-8"))
    for key in ("libxml2", "zlib", "icu", "runtime"):
        if not manifest.get(key):
            raise ValueError(f"Dependency manifest is missing {key}")
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    manifest.update({"version": version, "target": target, "sourceCommit": commit})
    name = f"oof-{version}-{target}"
    output.mkdir(parents=True, exist_ok=True)
    archive_path = output / f"{name}.zip"
    with ZipFile(archive_path, "w", ZIP_DEFLATED, compresslevel=9) as archive:
        archive.write(binary, f"{name}/{expected_name}")
        archive.write(ROOT / "LICENSE", f"{name}/LICENSE")
        archive.writestr(f"{name}/DEPENDENCIES.json", json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
        for notice in notices:
            archive.write(notice, f"{name}/licenses/{notice.name}")
    archive_path.with_suffix(".zip.sha256").write_text(f"{sha256(archive_path)}  {archive_path.name}\n", encoding="ascii")
    print(archive_path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    seed = commands.add_parser("fixture")
    seed.add_argument("binary", type=Path)
    seed.add_argument("destination", type=Path)
    verify = commands.add_parser("smoke")
    verify.add_argument("binary", type=Path)
    verify.add_argument("common", type=Path)
    verify.add_argument("version")
    bundle = commands.add_parser("package")
    bundle.add_argument("binary", type=Path)
    bundle.add_argument("output", type=Path)
    bundle.add_argument("target", choices=TARGETS)
    bundle.add_argument("version")
    bundle.add_argument("dependencies", type=Path)
    bundle.add_argument("licenses", type=Path)
    args = vars(parser.parse_args())
    try:
        {"fixture": fixture, "smoke": smoke, "package": package}[args.pop("command")](**args)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
