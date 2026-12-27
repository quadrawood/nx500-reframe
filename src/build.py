"""Build NX500 Reframe firmware and ARM components."""
import argparse
import hashlib
import importlib.util
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parent
SOURCES = ROOT / "components"
sys.path[:0] = [str(ROOT / "firmware"), str(SOURCES / "picture-wizard")]
from image import (APP, P7_SHA, RELEASE_SHA, RELEASE_VERSION, STOCK_LIBRARIES, STOCK_SHA, attributes,
                   digest, dump_member, firmware_file, install_files, make_candidate,
                   read_image, release_image, unpack_rootfs)

NATIVE = "/usr/lib/libnx500_native_features.so"
GALLERY = "/usr/lib/nx500-gallery"


def tool(value):
    found = shutil.which(str(value))
    if found is None:
        raise FileNotFoundError(f"Tool not found: {value}")
    return Path(found).resolve()


def staged_output(output):
    path = output.resolve()
    if path.exists():
        raise FileExistsError(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def build_lut(args):
    from build_cap147 import build_library, build_p7

    with tempfile.TemporaryDirectory(prefix="nx500-stock-", dir=args.out) as directory:
        source = firmware_file(args.factory, Path(directory))
        _, parts = read_image(source, "1.12", STOCK_SHA)
        _, p7 = build_p7(args.out, parts[5]["data"], args.zig,
                         night_nr_v4=getattr(args, "night_nr_v4", False))
    if hashlib.sha256(p7).hexdigest() != P7_SHA:
        print("P7 differs from the published image. Output is for offline development.")
    library = build_library(args.out, args.zig)
    source = SOURCES / "picture-wizard/probe_cap147_boot.c"
    subprocess.run([args.zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9",
                    "-marm", "-O2", "-static", "-Wall", "-Wextra", "-Werror", "-DNX500_CAP_ROM=1",
                    "-I", args.out, "-I", source.parent, source, "-o", args.out / "nx500_cap147.arm"],
                   check=True)
    subprocess.run([args.zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9",
                    "-marm", "-O2", "-static", "-Wall", "-Wextra", "-Werror",
                    SOURCES / "native-menu/shutter_state.c", "-o", args.out / "nxl-shutter-state"],
                   check=True)
    print(library)


def build_portrait(args):
    source = SOURCES / "portrait6"
    stock = args.out / "stock-libs"
    stock.mkdir(exist_ok=True)
    for name, version in (("libc", "6"), ("libdl", "2"), ("librt", "1"), ("libm", "6")):
        shutil.copyfile(args.stock_libs / f"{name}-2.13.so", stock / f"{name}.so.{version}")
    compiler_rt = args.out / "compiler-pic.a"
    subprocess.run([args.zig, "build-lib", args.zig.parent / "lib/compiler_rt.zig", "-target",
                    "arm-linux-gnueabi.2.13", "-mcpu", "cortex_a9", "-fPIC", "-O", "ReleaseSmall",
                    "-fno-strip", f"-femit-bin={compiler_rt}"], check=True)
    module("portrait", source / "build.py").build(
        args.zig, stock, compiler_rt, args.out / "nxl-portrait6.so", args.stock_libs / "ld-2.13.so")


def build_gallery(args):
    module("gallery", SOURCES / "wireless-gallery/build.py").build(
        args.zig, args.out, args.stock_libs, camera=args.camera)


COMPONENTS = {"lut": build_lut, "portrait": build_portrait, "gallery": build_gallery}


def build_firmware(args):
    output = staged_output(args.out)
    with tempfile.TemporaryDirectory(prefix="nx500-release-", dir=output.parent) as directory:
        scratch = Path(directory)
        stock = firmware_file(args.factory.resolve(strict=True), scratch)
        image = scratch / "nx500.bin"
        release_image(stock, image, tool(args.zstd))
        image.rename(output)
    print(f"{RELEASE_SHA}  {output}")


def build_candidate(args):
    if not re.fullmatch(r"1\.\d{2}", args.version) or args.version <= RELEASE_VERSION:
        raise ValueError(f"Choose a candidate version greater than {RELEASE_VERSION} in 1.xx format.")
    output = staged_output(args.out)
    zig, zstd, debugfs, e2fsck = map(tool, (args.zig, args.zstd, args.debugfs, args.e2fsck))
    with tempfile.TemporaryDirectory(prefix="nx500-candidate-", dir=output.parent) as directory:
        scratch = Path(directory)
        factory = firmware_file(args.factory.resolve(strict=True), scratch)
        base = release_image(factory, scratch / "reference.bin", zstd)
        root = scratch / "rootfs.img"
        unpack_rootfs(base[1][6]["data"], root)
        camera = scratch / "original-app"
        dump_member(debugfs, root, APP, camera)
        selected = args.component or list(COMPONENTS)
        stock_libs = scratch / "stock-libs"
        if any(item in selected for item in ("portrait", "gallery")):
            for member in STOCK_LIBRARIES:
                dump_member(debugfs, root, member, stock_libs / Path(member).name)
        replacements = {}
        p7 = None
        os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", str(output.parent / "zig-global"))
        for name in dict.fromkeys(selected):
            out = scratch / name
            out.mkdir()
            COMPONENTS[name](SimpleNamespace(factory=factory, zig=zig, stock_libs=stock_libs,
                                             out=out, camera=camera, night_nr_v4=args.night_nr_v4))
            if name == "lut":
                p7 = (out / "p7.147.bin").read_bytes()
                replacements.update({NATIVE: out / Path(NATIVE).name, "/usr/lib/nx-menu.so": out / Path(NATIVE).name})
                replacements[f"{GALLERY}/bin/nxl-shutter-state"] = out / "nxl-shutter-state"
                replacements[f"{GALLERY}/nx500-menu-config.sh"] = SOURCES / "native-menu/nx500-menu-config.sh"
            elif name == "portrait":
                replacements[GALLERY + "/portrait/nxl-portrait6.so"] = out / "nxl-portrait6.so"
            else:
                for entry in ("nxl-menu", "nxl-wifi-server", "nxl-wifi-radio", "nxl-region-cn"):
                    replacements[f"{GALLERY}/bin/{entry}"] = out / entry
                for entry in ("index.html", "app.js", "extra.js"):
                    replacements[f"{GALLERY}/wireless/web/{entry}"] = SOURCES / "wireless-gallery/web" / entry
                for entry in ("open-gallery", "wifi.sh"):
                    replacements[f"{GALLERY}/{entry}"] = SOURCES / "wireless-gallery" / entry
        if args.lut_icons:
            icons = args.lut_icons.resolve(strict=True)
            labels = (SOURCES / "picture-wizard/pw_labels143.h").read_text("utf-8")
            known = set(re.findall(r'"([^"\n]+\.png)"', labels))
            for icon in sorted(icons.rglob("*.png")):
                display, _, name = icon.relative_to(icons).as_posix().partition("/")
                if display not in ("lcd", "hdmi") or name not in known:
                    raise ValueError(f"Unrecognized native picture-wizard icon: {icon}")
                replacements[f"/usr/apps/com.samsung.di-camera-app/res/edje/images/{display}/{name}"] = icon
        expected = install_files(debugfs, e2fsck, root, replacements)
        candidate = scratch / "nx500.bin"
        unpack_rootfs(make_candidate(base, args.version, root, p7, candidate), root)
        for index, (member, source) in enumerate(replacements.items()):
            restored = scratch / f"readback-{index:02d}"
            dump_member(debugfs, root, member, restored)
            if digest(source) != digest(restored) or attributes(debugfs, root, member) != expected[member]:
                raise ValueError(f"Candidate rootfs readback mismatch: {member}")
        dump_member(debugfs, root, APP, scratch / "readback-app")
        if digest(scratch / "readback-app") != digest(scratch / "original-app"):
            raise ValueError("The original camera application changed unexpectedly in rootfs.")
        candidate.rename(output)
    print(f"{digest(output)}  {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="target", required=True)
    release = subparsers.add_parser("firmware", help="reproduce the official Reframe release from Samsung NX500 1.12")
    candidate = subparsers.add_parser("candidate", help="compile selected components and assemble a development image")
    for target in (release, candidate):
        target.add_argument("--factory", type=Path, required=True)
        target.add_argument("--out", type=Path, required=True)
        target.add_argument("--zstd", default="zstd")
    candidate.add_argument("--version", required=True)
    candidate.add_argument("--zig", required=True)
    candidate.add_argument("--debugfs", default="debugfs")
    candidate.add_argument("--e2fsck", default="e2fsck")
    candidate.add_argument("--component", choices=COMPONENTS, action="append")
    candidate.add_argument("--lut-icons", type=Path, help="Folder containing replacement LCD/HDMI LUT previews")
    candidate.add_argument("--night-nr-v4", action="store_true",
                           help="Apply verified night-v4 high-ISO chroma NR tables to P7")
    verify = subparsers.add_parser("verify", help=f"check the published V{RELEASE_VERSION} nx500.bin")
    verify.add_argument("image", type=Path)
    for target in COMPONENTS:
        part = subparsers.add_parser(target)
        part.add_argument("--zig", type=Path, required=True)
        part.add_argument("--out", type=Path, required=True)
        part.add_argument("--factory" if target == "lut" else "--stock-libs", type=Path, required=True)
        if target == "gallery":
            part.add_argument("--camera", type=Path, required=True, help="di-camera-app from the V1.70 image")
        if target == "lut":
            part.add_argument("--night-nr-v4", action="store_true",
                              help="Apply verified night-v4 high-ISO chroma NR tables to P7")
    args = parser.parse_args()
    if args.target == "firmware":
        build_firmware(args)
        return
    if args.target == "candidate":
        build_candidate(args)
        return
    if args.target == "verify":
        read_image(args.image, RELEASE_VERSION, RELEASE_SHA)
        print(f"{RELEASE_SHA}  {args.image}")
        return
    args.zig = args.zig.resolve(strict=True)
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", str(args.out / "zig-global"))
    COMPONENTS[args.target](args)


if __name__ == "__main__":
    main()
