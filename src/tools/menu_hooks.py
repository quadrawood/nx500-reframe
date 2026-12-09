"""Compile native menu compatibility code and fast-start hook ELFs for development."""
import argparse
from pathlib import Path
import shutil
import subprocess

from elftools.elf.elffile import ELFFile

MENU = Path(__file__).resolve().parents[1] / "components/native-menu"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", default="zig")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    zig = shutil.which(args.zig)
    if not zig:
        raise FileNotFoundError(args.zig)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    cc = [zig, "cc", "-target", "arm-linux-gnueabi", "-mcpu=cortex_a9"]
    directory = MENU / "fast-start"
    for name, symbol, section, address, size, defines in (
        ("resume_menu", "nx500_resume_menu", ".resume_menu", 0x2ad878, 0xd8, ()),
        ("menu_recovery_137", "nx500_recover_entry", ".menu_loader", 0x3216f8, 0x1d4,
         ("-DNX500_STABLE_MENU_PATH",)),
    ):
        elf_path = out / (name + ".elf")
        subprocess.run([*cc, "-marm", "-nostdlib", "-static", *defines,
                        f"-Wl,-T,{directory / (name + '.ld')}", f"-Wl,-e,{symbol}",
                        directory / (name + ".S"), "-o", elf_path], check=True)
        with elf_path.open("rb") as stream:
            hook = ELFFile(stream).get_section_by_name(section)
            if hook["sh_addr"] != address or not 0 < hook["sh_size"] <= size:
                raise ValueError(f"Hook exceeds the verified instruction region: {name}")
    subprocess.run([*cc, "-marm", "-nostdlib", "-static",
                    f"-Wl,-T,{MENU / 'shutter_hooks.ld'}", "-Wl,-e,nx500_focus_restore",
                    MENU / "shutter_focus_hook.S", MENU / "shutter_liveview_hook.S",
                    "-o", out / "shutter-hooks.elf"], check=True)
    legacy = MENU / "legacy"
    subprocess.run([*cc, "-marm", "-O2", "-ffreestanding", "-fPIC", "-fvisibility=hidden",
                    "-fno-builtin", "-fno-stack-protector", "-fno-unwind-tables",
                    "-fno-asynchronous-unwind-tables", "-Wall", "-Wextra", "-Werror",
                    "-nostdlib", "-shared", "-DNX500_FIRMWARE_BUILD",
                    "-Wl,-soname,libnx500_native_features.so",
                    legacy / "native_rows.c", legacy / "nx500_features_candidate.c",
                    "-o", out / "libnx500_native_features.so"], check=True)


if __name__ == "__main__":
    main()
