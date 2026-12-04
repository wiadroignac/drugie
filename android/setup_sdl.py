#!/usr/bin/env python3
"""Prepare SDL3 + SDL3_ttf for the Android build.

Downloads the official prebuilt Android packages from the libsdl-org GitHub
releases (unless already present in third_party/downloads) and unpacks them
into an SDK prefix the CMake build can use:

    third_party/sdk/include/...
    third_party/sdk/lib/<abi>/libSDL3.so, libSDL3_ttf.so
    third_party/sdk/lib/cmake/SDL3/SDL3Config.cmake (+ SDL3_ttf)
    third_party/sdk/share/java/SDL3/SDL3.jar      (SDLActivity & co.)

Usage:  python android/setup_sdl.py
"""
import io
import json
import pathlib
import re
import sys
import urllib.request
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
THIRD_PARTY = HERE / "third_party"
DOWNLOADS = THIRD_PARTY / "downloads"
SDK = THIRD_PARTY / "sdk"

PACKAGES = [
    ("SDL3", "3.4.22", "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-android.zip"),
    ("SDL3_ttf", "3.2.2", "https://github.com/libsdl-org/SDL_ttf/releases/download/release-3.2.2/SDL3_ttf-devel-3.2.2-android.zip"),
]

RE_LIB = re.compile(r"prefab/modules/[A-Za-z0-9_-]+/libs/android\.(?P<arch>[a-zA-Z0-9_-]+)/(?P<file>lib[A-Za-z0-9_]+\.(?:so|a))$")
RE_INC = re.compile(r"prefab/modules/[A-Za-z0-9_-]+/include/(?P<header>[a-zA-Z0-9_./-]+\.h)$")
RE_CMAKE = re.compile(r"cmake/(?P<file>[^/]+\.cmake)$")


def write(path: pathlib.Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def fetch(name: str, version: str, url: str) -> bytes:
    zip_path = DOWNLOADS / url.rsplit("/", 1)[1]
    if not zip_path.exists():
        print(f"Downloading {url}")
        DOWNLOADS.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(url) as resp:
            zip_path.write_bytes(resp.read())
    with zipfile.ZipFile(zip_path) as outer:
        return outer.read(f"{name}-{version}.aar")


def unpack(name: str, aar_bytes: bytes) -> None:
    with zipfile.ZipFile(io.BytesIO(aar_bytes)) as aar:
        desc = json.loads(aar.read("description.json"))
        for info in aar.infolist():
            p = info.filename
            if m := RE_LIB.match(p):
                write(SDK / "lib" / m["arch"] / m["file"], aar.read(p))
            elif m := RE_INC.match(p):
                write(SDK / "include" / m["header"], aar.read(p))
            elif m := RE_CMAKE.match(p):
                write(SDK / "lib" / "cmake" / desc["name"] / m["file"], aar.read(p))
            elif p == "classes.jar":
                data = aar.read(p)
                # SDL3Config.cmake checks for the versioned name; Gradle uses the plain one.
                write(SDK / "share" / "java" / desc["name"] / f"{desc['name']}-{desc['version']}.jar", data)
                write(SDK / "share" / "java" / desc["name"] / f"{desc['name']}.jar", data)
    print(f"Unpacked {name} into {SDK}")


def main() -> int:
    for name, version, url in PACKAGES:
        unpack(name, fetch(name, version, url))
    return 0


if __name__ == "__main__":
    sys.exit(main())
