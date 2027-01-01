#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Packs the built component for a release, and checks the packed file.

  cmake --install build --prefix build/stage
  python tools/package.py pack      build/stage dist
  python tools/package.py check     dist/<file>.zip
  python tools/package.py manifest  dist

`pack` writes dist/<id>-<version>-<platform>-<arch>.zip with the plug-in, the
HydroCoupleSDK library it was built against and the license texts. `check`
unpacks one and loads it in the released Python host. `manifest` writes the
registry's description of all the zip files in dist, and SHA256SUMS.

The fixed part of the description is in hydrocouple-component.json.
"""
import hashlib
import importlib.metadata
import json
import pathlib
import platform
import re
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SYSTEM = {"Linux": "linux", "Darwin": "macos"}
MACHINE = {"x86_64": "x86_64", "arm64": "arm64", "aarch64": "arm64"}


def version() -> str:
    text = (ROOT / "CMakeLists.txt").read_text()
    number = re.search(r"project\(\w+ VERSION ([0-9.]+)", text).group(1)
    return number + re.search(r'_VERSION_SUFFIX "([^"]*)"\)', text).group(1)


def description() -> dict:
    manifest = json.loads((ROOT / "hydrocouple-component.json").read_text())
    manifest["version"] = version()
    return manifest


def pack(stage: pathlib.Path, dist: pathlib.Path) -> None:
    import hydrocouplesdk

    manifest = description()
    system, machine = SYSTEM[platform.system()], MACHINE[platform.machine()]
    files = {path.name: path.read_bytes() for path in stage.rglob("*-component.so")}
    assert len(files) == 1, f"one plug-in expected in {stage}: {sorted(files)}"
    suffix = "dylib" if system == "macos" else "so"
    library = pathlib.Path(hydrocouplesdk.get_library_dir()) / f"libHydroCoupleSDK.{suffix}"
    files[library.name] = library.read_bytes()
    for name in ("LICENSE", "NOTICE", "PRIVACY.md", "README.md", "CHANGELOG.md"):
        files[name] = (ROOT / name).read_bytes()
    for path in importlib.metadata.files("hydrocouplesdk"):
        if "licenses" in path.parts:
            inside = path.parts[path.parts.index("licenses") + 1:]
            if len(inside) == 1:
                inside = ("HydroCoupleSDK", *inside)
            files["/".join(("licenses", *inside))] = path.locate().read_bytes()
    files["hydrocouple-component.json"] = json.dumps(manifest, indent=2).encode() + b"\n"

    dist.mkdir(parents=True, exist_ok=True)
    target = dist / f"{manifest['id']}-{manifest['version']}-{system}-{machine}.zip"
    with zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as archive:
        for name, data in sorted(files.items()):
            archive.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED)
    print(f"{target}: {target.stat().st_size / 1e6:.1f} MB, {len(files)} files")


def check(archive: pathlib.Path) -> None:
    from hydrocouple.loader import load

    folder = archive.with_suffix("")
    with zipfile.ZipFile(archive) as file:
        file.extractall(folder)
    (plugin,) = folder.glob("*-component.so")
    component, info, _library = load(str(plugin), require_stamp=True)
    assert info.version == version(), f"{info.version} is not {version()}"
    print(f"{archive.name}: loads as {info.id} {info.version}, {component.status}")


def write_manifest(dist: pathlib.Path) -> None:
    manifest = description()
    release = f"{manifest['url']}/releases/download/v{manifest['version']}"
    artifacts = []
    sums = {}
    for path in sorted(dist.glob(f"{manifest['id']}-{manifest['version']}-*.zip")):
        system, machine = path.stem.rsplit("-", 2)[1:]
        sums[path.name] = hashlib.sha256(path.read_bytes()).hexdigest()
        artifacts.append({"platform": system, "arch": machine, "url": f"{release}/{path.name}",
                          "sha256": sums[path.name], "size": path.stat().st_size})
    assert artifacts, f"no zip files of {manifest['version']} in {dist}"
    manifest["parts"][0]["artifacts"] = artifacts
    target = dist / "hydrocouple-component.json"
    target.write_text(json.dumps(manifest, indent=2) + "\n")
    sums[target.name] = hashlib.sha256(target.read_bytes()).hexdigest()
    (dist / "SHA256SUMS").write_text("".join(f"{s}  {n}\n" for n, s in sums.items()))
    print(f"{target}: {len(artifacts)} files")


if __name__ == "__main__":
    command, *paths = sys.argv[1:]
    {"pack": pack, "check": check, "manifest": write_manifest}[command](
        *(pathlib.Path(path) for path in paths))
