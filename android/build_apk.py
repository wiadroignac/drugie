#!/usr/bin/env python3
"""Build the Android APK with the plain SDK tools (no Gradle, works offline).

Steps: NDK + CMake build libmain.so per ABI -> aapt2 (resources + manifest) ->
javac + d8 (DrugieActivity + SDL's Java classes) -> zip -> zipalign -> apksigner.

Usage:
    python android/setup_sdl.py           # once: SDL3 / SDL3_ttf for Android
    python android/build_apk.py [--abi arm64-v8a --abi armeabi-v7a] [--build-dir DIR] [--out FILE]

Environment (optional): ANDROID_HOME, JAVA_HOME, ANDROID_NDK_VERSION.
The APK is signed with the local debug key (~/.android/debug.keystore), so it
installs directly on a phone with "install unknown apps" enabled.
"""
import argparse
import os
import pathlib
import platform
import shutil
import subprocess
import sys
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
APP = HERE / "app" / "src" / "main"
SDK_PREFIX = HERE / "third_party" / "sdk"

PACKAGE = "com.drugie.app"
VERSION_CODE = "1"
VERSION_NAME = "0.1.0"
MIN_SDK = "26"
TARGET_SDK = "36"
NDK_VERSION = os.environ.get("ANDROID_NDK_VERSION", "27.0.12077973")
EXE = ".exe" if platform.system() == "Windows" else ""
BAT = ".bat" if platform.system() == "Windows" else ""


def run(cmd, **kw):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def find_sdk() -> pathlib.Path:
    for env in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        if os.environ.get(env):
            return pathlib.Path(os.environ[env])
    if platform.system() == "Windows":
        return pathlib.Path(os.environ["LOCALAPPDATA"]) / "Android" / "Sdk"
    if platform.system() == "Darwin":
        return pathlib.Path.home() / "Library" / "Android" / "sdk"
    return pathlib.Path.home() / "Android" / "Sdk"


def find_java_tool(name: str) -> str:
    candidates = []
    if os.environ.get("JAVA_HOME"):
        candidates.append(pathlib.Path(os.environ["JAVA_HOME"]) / "bin" / (name + EXE))
    if platform.system() == "Windows":
        candidates.append(pathlib.Path("C:/Program Files/Android/Android Studio/jbr/bin") / (name + EXE))
    for c in candidates:
        if c.exists():
            return str(c)
    found = shutil.which(name)
    if not found:
        sys.exit(f"{name} not found: set JAVA_HOME to a JDK 17+")
    return found


def latest(dir_: pathlib.Path) -> pathlib.Path:
    versions = sorted(p for p in dir_.iterdir() if p.is_dir())
    if not versions:
        sys.exit(f"nothing installed in {dir_}")
    return versions[-1]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--abi", action="append", help="ABI(s) to build (default: arm64-v8a, armeabi-v7a, x86_64)")
    ap.add_argument("--build-dir", default=str(REPO / "build-android"))
    ap.add_argument("--out", default=None)
    ap.add_argument("--debug", action="store_true", help="unoptimised native code")
    args = ap.parse_args()
    abis = args.abi or ["arm64-v8a", "armeabi-v7a", "x86_64"]
    build = pathlib.Path(args.build_dir).resolve()
    out_apk = pathlib.Path(args.out).resolve() if args.out else build / "drugie.apk"

    if not (SDK_PREFIX / "lib" / "cmake" / "SDL3").exists():
        sys.exit("SDL for Android missing: run python android/setup_sdl.py first")

    sdk = find_sdk()
    ndk = sdk / "ndk" / NDK_VERSION
    if not ndk.exists():
        ndk = latest(sdk / "ndk")
    cmake_bin = latest(sdk / "cmake") / "bin"
    build_tools = latest(sdk / "build-tools")
    android_jar = sdk / "platforms" / f"android-{TARGET_SDK}" / "android.jar"
    if not android_jar.exists():
        android_jar = latest(sdk / "platforms") / "android.jar"
    javac = find_java_tool("javac")
    keytool = find_java_tool("keytool")
    # d8/apksigner are .bat/.sh wrappers that run "java" from JAVA_HOME / PATH:
    # make them use the same JDK 17+ instead of an older system Java.
    jdk_bin = pathlib.Path(javac).parent
    os.environ["JAVA_HOME"] = str(jdk_bin.parent)
    os.environ["PATH"] = str(jdk_bin) + os.pathsep + os.environ.get("PATH", "")

    # 1. Native code: libmain.so per ABI.
    native = {}
    for abi in abis:
        bdir = build / "native" / abi
        run([cmake_bin / ("cmake" + EXE), "-S", REPO, "-B", bdir, "-G", "Ninja",
             f"-DCMAKE_MAKE_PROGRAM={cmake_bin / ('ninja' + EXE)}",
             f"-DCMAKE_TOOLCHAIN_FILE={ndk / 'build' / 'cmake' / 'android.toolchain.cmake'}",
             f"-DANDROID_ABI={abi}", f"-DANDROID_PLATFORM=android-{MIN_SDK}", "-DANDROID_STL=c++_static",
             f"-DCMAKE_BUILD_TYPE={'Debug' if args.debug else 'Release'}",
             "-DDRUGIE_BUILD_TESTS=OFF",
             f"-DSDL3_DIR={SDK_PREFIX / 'lib' / 'cmake' / 'SDL3'}",
             f"-DSDL3_ttf_DIR={SDK_PREFIX / 'lib' / 'cmake' / 'SDL3_ttf'}"])
        run([cmake_bin / ("cmake" + EXE), "--build", bdir, "--target", "main", "-j", str(os.cpu_count() or 4)])
        native[abi] = [bdir / "apps" / "mobile" / "libmain.so",
                       SDK_PREFIX / "lib" / abi / "libSDL3.so",
                       SDK_PREFIX / "lib" / abi / "libSDL3_ttf.so"]

    # 2. Resources + manifest (aapt2). The Gradle manifest has no package
    #    attribute (Gradle injects it), so add it here.
    gen = build / "apk"
    shutil.rmtree(gen, ignore_errors=True)
    (gen / "res").mkdir(parents=True)
    manifest = (APP / "AndroidManifest.xml").read_text(encoding="utf-8")
    manifest = manifest.replace(
        'xmlns:android="http://schemas.android.com/apk/res/android">',
        f'xmlns:android="http://schemas.android.com/apk/res/android" package="{PACKAGE}">', 1)
    manifest = manifest.replace('android:name=".DrugieActivity"', f'android:name="{PACKAGE}.DrugieActivity"')
    manifest = manifest.replace("<application", '<application android:extractNativeLibs="true"', 1)
    (gen / "AndroidManifest.xml").write_text(manifest, encoding="utf-8")

    aapt2 = build_tools / ("aapt2" + EXE)
    run([aapt2, "compile", "--dir", APP / "res", "-o", gen / "res.zip"])
    run([aapt2, "link", "-o", gen / "base.apk", "-I", android_jar, "--manifest", gen / "AndroidManifest.xml",
         "--min-sdk-version", MIN_SDK, "--target-sdk-version", TARGET_SDK,
         "--version-code", VERSION_CODE, "--version-name", VERSION_NAME, gen / "res.zip"])

    # 3. Java -> dex.
    sdl_jar = SDK_PREFIX / "share" / "java" / "SDL3" / "SDL3.jar"
    classes = gen / "classes"
    classes.mkdir()
    sources = list((APP / "java").rglob("*.java"))
    run([javac, "--release", "11", "-encoding", "UTF-8", "-nowarn", "-classpath",
         os.pathsep.join([str(android_jar), str(sdl_jar)]), "-d", classes, *sources])
    class_files = list(classes.rglob("*.class"))
    run([build_tools / ("d8" + BAT), "--release", "--min-api", MIN_SDK, "--lib", android_jar,
         "--output", gen, *class_files, sdl_jar])

    # 4. Assemble: resources APK + classes.dex + native libraries.
    unsigned = gen / "unsigned.apk"
    shutil.copy(gen / "base.apk", unsigned)
    with zipfile.ZipFile(unsigned, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(gen / "classes.dex", "classes.dex")
        for abi, libs in native.items():
            for lib in libs:
                z.write(lib, f"lib/{abi}/{lib.name}")

    # 5. Align and sign with the debug key.
    aligned = gen / "aligned.apk"
    run([build_tools / ("zipalign" + EXE), "-f", "-p", "4", unsigned, aligned])
    keystore = pathlib.Path.home() / ".android" / "debug.keystore"
    if not keystore.exists():
        keystore.parent.mkdir(parents=True, exist_ok=True)
        run([keytool, "-genkeypair", "-v", "-keystore", keystore, "-storepass", "android", "-alias",
             "androiddebugkey", "-keypass", "android", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
             "-dname", "CN=Android Debug,O=Android,C=US"])
    out_apk.parent.mkdir(parents=True, exist_ok=True)
    run([build_tools / ("apksigner" + BAT), "sign", "--ks", keystore, "--ks-pass", "pass:android",
         "--key-pass", "pass:android", "--ks-key-alias", "androiddebugkey", "--out", out_apk, aligned])
    run([build_tools / ("apksigner" + BAT), "verify", out_apk])
    print(f"\nAPK ready: {out_apk} ({out_apk.stat().st_size / 1e6:.1f} MB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
