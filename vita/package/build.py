"""Build a gameplay VPK or the separate local shader baker with VitaSDK."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zipfile

import art


VITA = Path(__file__).resolve().parents[1]
VITA2D = "a8f15ab09d5233f0a4e4ad0e8f6ade0da888cbed"
# Only the shared display unit, its two headers and its notice are needed.
# The rest of libvita2d comes from the SDK's installed static library.
SOURCES = {
    "LICENSE": "bfcd754f76d4c3746c58b62e838becc8f36555b409cd0c1b9b6d665b9d184b68",
    "libvita2d/source/vita2d.c": "4a9e673c413182207b0b19b0c5dd3e6e9ea61d0eda08555a4d0e1755b8771191",
    "libvita2d/include/vita2d.h": "9711db79dc78a4264e3f467444423aee3d664b79fb713a1b5a1425269ea3a5d9",
    "libvita2d/include/utils.h": "06fa2a0ee0797d297c710b729c07fff82fac78e51f43133922cdea09458a288f",
}

# Gameplay settings from the 01.49 build. Keep diagnostic modes explicit.
ENABLED = """
    GAME BATCH CADENCE GROUND_LIGHT INLINE KEEP_CPU LIGHT_CONE LOOKAHEAD
    MIX_TILE MOVERS MSAA PARALLEL_SCENE PIPELINE POSE_JOB PREP ROAD SKIN
    STAGE TRACK_JOB TRACK_LEAD
"""
DISABLED = """
    BENCH BLOCKS CAPTURE CITY COMMAND_PAIR COMPARE CULL FENCES GXM_TRACE
    MENU_BENCH PAIR QUEUE RADIO_PROBE SHADER_PAIR
"""


def toolchain(baker):
    sdk = os.environ.get("VITASDK")
    if sdk:
        root = Path(sdk).resolve()
    else:
        gcc = shutil.which("arm-vita-eabi-gcc")
        if not gcc:
            raise ValueError("Set VITASDK to your VitaSDK root or add its bin directory to PATH.")
        root = Path(gcc).resolve().parents[1]
    os.environ["VITASDK"] = root.as_posix()
    os.environ["PATH"] = str(root / "bin") + os.pathsep + os.environ.get("PATH", "")
    for tool in ("cmake", "ninja", "vita-pack-vpk", "vita-mksfoex"):
        if not shutil.which(tool):
            raise ValueError(f"{tool} missing from PATH. See vita/package/README.md.")
    if not baker and not (root / "arm-vita-eabi/lib/libvita2d.a").is_file():
        raise ValueError("Install the libvita2d package in VitaSDK.")
    return root / "share/vita.toolchain.cmake"


def display_sources(work):
    local = os.environ.get("DRIVE_VITA2D_SOURCE")
    root = work / ("libvita2d-" + VITA2D)
    if local:
        root = Path(local).resolve()
        if (root / "source/vita2d.c").is_file():
            root = root.parent
    for name, expected in SOURCES.items():
        path = root / name
        if local or path.exists():
            raw = path.read_bytes().replace(b"\r\n", b"\n")
        else:
            print(f"Fetching xerpi/libvita2d {name}", flush=True)
            url = f"https://raw.githubusercontent.com/xerpi/libvita2d/{VITA2D}/{name}"
            with urllib.request.urlopen(url, timeout=30) as response:
                raw = response.read(65536)
        if hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError(f"{path} does not match xerpi/libvita2d at {VITA2D}")
        if not local and not path.exists():
            path.parent.mkdir(exist_ok=True, parents=True)
            path.write_bytes(raw)
    return root


def shader_cache(work):
    override = os.environ.get("DRIVE_GXP")
    if override:
        cache = Path(override).resolve()
    else:
        cache = work / "gxp"
        if not cache.is_dir():
            cache = VITA.parent / "out/vita-gxp"
    if not cache.is_dir() or not any(cache.glob("vita-*.gxp")):
        raise ValueError("Missing shader cache. Build with --shader-tool, run Vita-Shaders.vpk "
                         "locally, then copy vita-*.gxp to WORK/gxp or set DRIVE_GXP. "
                         "See vita/package/README.md.")
    return cache


def check_shaders(header):
    # Check only the variants CMake selected by LF-normalized Cg source hash.
    # Older versions may coexist in the local cache.
    shaders = re.findall(r"\b(\w+)_gxp\[\]=\{([^}]+)\}", header.read_text("ascii"))
    if not shaders:
        raise ValueError("No compiled gameplay shaders found.")
    for stage, values in shaders:
        data = bytes.fromhex(values.replace("0x", "").replace(",", " "))
        length = int.from_bytes(data[8:12], "little")
        fragment = not stage.split("_")[0].endswith("v")
        if (len(data) < 128 or data[:4] != b"GXP\0" or
                ((length + 3) & ~3) != len(data) or (data[20] & 1) != fragment):
            raise ValueError(f"Bad or truncated {stage} shader. Rebuild the local shader cache.")
    print(f"Checked {len(shaders)} gameplay shaders.", flush=True)


def build(work, stage, baker):
    cmake = ["cmake", "-S", VITA, "-B", stage, "-G", "Ninja",
             "-DCMAKE_TOOLCHAIN_FILE=" + toolchain(baker).as_posix(),
             "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG"]
    if baker:
        cmake.append("-DDRIVE_SHADER_TOOL=ON")
    else:
        cache = shader_cache(work)
        source = display_sources(work)
        cmake.extend(["-DDRIVE_SHADER_TOOL=OFF", "-DDRIVE_GXP=" + cache.as_posix(),
                      "-DDRIVE_VITA2D_SOURCE=" + (source / "libvita2d").as_posix()])
        cmake.extend(f"-DDRIVE_{key}=ON" for key in ENABLED.split())
        cmake.extend(f"-DDRIVE_{key}=OFF" for key in DISABLED.split())
        shutil.copyfile(source / "LICENSE", stage / "libvita2d.txt")
    subprocess.run(cmake, check=True)
    if not baker:
        check_shaders(stage / "effects.h")
    os.environ.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", "6")
    subprocess.run(["cmake", "--build", stage, "--target", "eboot.bin-self"], check=True)


def check_identity(sfo, app, version):
    keys, values, count = struct.unpack_from("<III", sfo, 8)
    fields = {}
    for i in range(count):
        key, _, size, _, offset = struct.unpack_from("<HHIII", sfo, 20 + 16 * i)
        name = sfo[keys + key:].split(b"\0", 1)[0]
        fields[name] = sfo[values + offset:values + offset + size].rstrip(b"\0")
    if (sfo[:4] != b"\0PSF" or fields.get(b"TITLE_ID") != app.encode("ascii")
            or fields.get(b"APP_VER") != version.encode("ascii")):
        raise ValueError("Unexpected title ID or application version in param.sfo.")


def package(stage, output, baker):
    if baker:
        name, title, app, version = "Vita-Shaders.vpk", "Vita GXP Bake", "VITAGXP01", "01.00"
    else:
        name, title, app, version = "NFSU-Vita.vpk", "NFSU - Vita Drive", "NFSUT0001", "01.50"
    # Use relative paths here. The SDK CMake wrapper splits artwork paths on spaces.
    subprocess.run(["vita-mksfoex", "-s", f"APP_VER={version}", "-s", f"TITLE_ID={app}",
                    title, "param.sfo"], cwd=stage, check=True)
    files = {"param.sfo": "sce_sys/param.sfo", "eboot.bin": "eboot.bin"}
    pack = ["vita-pack-vpk", "-s", "param.sfo", "-b", "eboot.bin"]
    if not baker:
        art.prepare(stage, os.environ.get("DRIVE_ART"))
        shutil.copyfile(VITA / "template.xml", stage / "template.xml")
        extra = {"libvita2d.txt": "licenses/libvita2d.txt", "icon0.png": "sce_sys/icon0.png"}
        for asset in ("bg0.png", "startup.png", "template.xml"):
            extra[asset] = "sce_sys/livearea/contents/" + asset
        for src, dest in extra.items():
            pack.extend(["-a", src + "=" + dest])
        files.update(extra)
    subprocess.run([*pack, name], cwd=stage, check=True)
    with zipfile.ZipFile(stage / name) as vpk:
        if sorted(vpk.namelist()) != sorted(files.values()):
            raise ValueError("Unexpected VPK contents.")
        for src, dest in files.items():
            if vpk.read(dest) != (stage / src).read_bytes():
                raise ValueError(f"Corrupt VPK entry {dest}")
        if not vpk.read("eboot.bin").startswith(b"SCE\0"):
            raise ValueError("Invalid Vita executable.")
        check_identity(vpk.read("sce_sys/param.sfo"), app, version)
    output.mkdir(parents=True, exist_ok=True)
    # Publish only a complete, verified package, even across volumes.
    with tempfile.TemporaryDirectory(prefix="vita-", dir=output) as temp:
        copy = Path(temp) / name
        shutil.copyfile(stage / name, copy)
        copy.replace(output / name)
    print(f"Built {app} {version} at {output / name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True, help="Destination directory")
    parser.add_argument("--work", type=Path, required=True, help="Build and dependency cache directory")
    parser.add_argument("--shader-tool", action="store_true", help="Build Vita-Shaders.vpk only")
    args = parser.parse_args()
    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="vita-", dir=work) as temp:
        stage = Path(temp)
        build(work, stage, args.shader_tool)
        package(stage, args.output.resolve(), args.shader_tool)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, struct.error, subprocess.CalledProcessError, zipfile.BadZipFile) as error:
        sys.exit(f"Vita build failed: {error}")
