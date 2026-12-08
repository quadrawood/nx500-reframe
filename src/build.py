"""Build the Reframe ARM components or reproduce the V1.53 rollback image."""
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
from zipfile import ZipFile

WORK = Path(__file__).resolve().parent / "work"
sys.path[:0] = [str(WORK), str(WORK / "nx500-pw-lut")]
from slp_tool import crc_jamcrc, parse

SHA_150 = "b36ac5d4f9d32cfe9526c38969652df5f759d21c263c7b4687a67bad39962077"
SHA_153 = "fba5e8bde46a79ffaa5034036c8bac828dbd6f2c6c205a605e2a981ea4fe456c"
SHA_P7 = "0f71424b46240834ed25fbbdb0788e13f57c03f58bb3c095daf3d049980f3de4"


def verify_image(path, expected_sha, expected_version):
    with path.open("rb") as source:
        digest = hashlib.sha256()
        for data in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(data)
    if digest.hexdigest() != expected_sha:
        raise ValueError(f"Unexpected firmware SHA-256: {path}")
    meta, parts = parse(path, verbose=False)
    if meta["version"] != expected_version or meta["project"] != "NX500" or len(parts) != 10:
        raise ValueError(f"Unexpected NX500 SLP header: {path}")
    if any(crc_jamcrc(part["data"]) != part["crc32"] for part in parts):
        raise ValueError(f"Unexpected partition CRC: {path}")


def rollback(baseline, output):
    if output.exists():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="nx500-rollback-", dir=output.parent) as directory:
        image = Path(directory) / "nx500.bin"
        if baseline.suffix.lower() == ".zip":
            with ZipFile(baseline) as archive, archive.open("nx500.bin") as source, image.open("wb") as target:
                shutil.copyfileobj(source, target)
        else:
            shutil.copyfile(baseline, image)
        verify_image(image, SHA_150, "1.50")
        with image.open("r+b") as target:
            target.seek(4)
            target.write(b"1.53")
        verify_image(image, SHA_153, "1.53")
        image.rename(output)
    print(f"{SHA_153}  {output}")


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def build_lut(args):
    from build_cap147 import build_library, build_p7

    meta, parts = parse(args.factory, verbose=False)
    if (meta["project"], meta["version"], len(parts)) != ("NX500", "1.12", 10):
        raise ValueError("Supply the official NX500 1.12 nx500.bin.")
    _, p7 = build_p7(args.out, parts[5]["data"], args.zig)
    if hashlib.sha256(p7).hexdigest() != SHA_P7:
        print("P7 differs from the published image. Output is for offline development.")
    library = build_library(args.out, args.zig)
    source = WORK / "nx500-pw-lut/probe_cap147_boot.c"
    subprocess.run([args.zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9",
                    "-marm", "-O2", "-static", "-Wall", "-Wextra", "-Werror", "-DNX500_CAP_ROM=1",
                    "-I", args.out, "-I", source.parent, source, "-o", args.out / "nx500_cap147.arm"],
                   check=True)
    print(library)


def build_portrait(args):
    source = WORK / "nx500-portrait136/portrait6"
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
    sys.path.insert(0, str(WORK / "nx500-gallery-127"))
    source_panel = WORK / "nx500-gallery-127-zh/panel-source"
    build = module("localize", WORK / "nx500-gallery-127/zh-Hans/localize.py")
    build.HERE = args.out
    build.ZIG = args.zig
    build.UPSTREAM = WORK / "nx500-portrait136"
    build.stock_library = lambda path: args.stock_libs / Path(path).name
    panel = args.out / "nxl-menu"
    with tempfile.TemporaryDirectory(prefix="reframe-panel-", dir=args.out) as directory:
        tree = Path(directory) / "panel"
        shutil.copytree(source_panel, tree)
        front = tree / "base/nx-lut-lite"
        menu = front / "src/menu_wifi.inc"
        text = menu.read_text(encoding="utf-8")
        if text.count("5 GHz 相簿（仅 CN）") != 1:
            raise ValueError("Unexpected Chinese panel source.")
        menu.write_bytes(text.replace("5 GHz 相簿（仅 CN）", "5 GHz 相簿").encode("utf-8"))
        build.compile_panel(panel, front)
    build.inspect_panel(panel)

    from build_wireless import fingerprint

    cc = [args.zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9", "-O2", "-static", "-s"]
    with tempfile.TemporaryDirectory(prefix="reframe-wifi-", dir=args.out) as directory:
        wifi = Path(directory) / "wifi"
        shutil.copytree(WORK / "nx500-lut138/wifi-src", wifi)
        server = args.out / "nxl-wifi-server"
        subprocess.run([*cc, wifi / "wifi-server.c", "-o", server], check=True)
        contract = wifi / "wifi_radio/trial-contract.h"
        contents = contract.read_text(encoding="utf-8")
        payload = server.read_bytes()
        contents, matched = re.subn(r"\b128844u,0x[0-9a-f]+u",
                                   f"{len(payload)}u,0x{fingerprint(payload):08x}u", contents)
        if matched != 1:
            raise ValueError("Unexpected Wi-Fi server identity contract.")
        contract.write_text(contents, encoding="utf-8")
        subprocess.run([*cc, wifi / "wifi-radio.c", "-o", args.out / "nxl-wifi-radio"], check=True)
    subprocess.run([*cc, "-Wall", "-Wextra", "-Werror", WORK / "nx500-gallery-127/region-cn.c",
                    "-o", args.out / "nxl-region-cn"], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="target", required=True)
    release = subparsers.add_parser("rollback", help="reproduce nx500.bin from verified V1.50")
    release.add_argument("baseline", type=Path)
    release.add_argument("output", type=Path)
    verify = subparsers.add_parser("verify", help="check the published V1.53 nx500.bin")
    verify.add_argument("image", type=Path)
    for target in ("lut", "portrait", "gallery"):
        part = subparsers.add_parser(target)
        part.add_argument("--zig", type=Path, required=True)
        part.add_argument("--out", type=Path, required=True)
        part.add_argument("--factory" if target == "lut" else "--stock-libs", type=Path, required=True)
    args = parser.parse_args()
    if args.target == "rollback":
        rollback(args.baseline, args.output)
        return
    if args.target == "verify":
        verify_image(args.image, SHA_153, "1.53")
        print(f"{SHA_153}  {args.image}")
        return
    args.zig = args.zig.resolve(strict=True)
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=True)
    os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", str(args.out / "zig-global"))
    {"lut": build_lut, "portrait": build_portrait, "gallery": build_gallery}[args.target](args)


if __name__ == "__main__":
    main()
