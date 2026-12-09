"""Build the Reframe panel, WPA2 album service, radio, and region helper."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile

HERE = Path(__file__).resolve().parent
LINKER = HERE.parent / "portrait6/eye-af/src/nx500-arm-reloc.ld"


def fingerprint(data):
    result = 2166136261
    for byte in data:
        result = ((result ^ byte) * 16777619) & 0xffffffff
    return result


def compile_panel(zig, out, stock_libs, env):
    front = HERE / "panel/base/nx-lut-lite"
    flags = [zig, "cc", "-target", "arm-linux-gnueabi.2.13", "-mcpu=cortex_a9", "-marm", "-O0",
             "-fno-builtin", "-fno-stack-protector", "-fno-sanitize=all", "-fPIC", "-fomit-frame-pointer",
             "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-D_TIME_BITS=32",
             "-D_FILE_OFFSET_BITS=32", "-I", front / "vendor"]
    objects = []
    for name in ("menu.c", "crt0.S", "uidiv.c"):
        obj = out / (name + ".o")
        subprocess.run([*flags, "-c", front / "src" / name, "-o", obj], check=True, env=env)
        objects.append(obj)
    target = out / "nxl-menu"
    libraries = [stock_libs / name for name in ("libc-2.13.so", "libX11.so.6.3.0", "libXtst.so.6.1.0")]
    subprocess.run([zig, "ld.lld", "-m", "armelf_linux_eabi", "-e", "_start", "--strip-all",
                    "--hash-style=sysv", "-T", LINKER, "--dynamic-linker", "/lib/ld-linux.so.3",
                    "-z", "noexecstack", "--allow-shlib-undefined", "-o", target, *objects, *libraries],
                   check=True, env=env)
    with target.open("rb") as stream:
        elf = ELFFile(stream)
        tags = {tag.entry.d_tag: tag.entry for tag in elf.get_section_by_name(".dynamic").iter_tags()}
        if (elf["e_machine"] != "EM_ARM" or elf["e_type"] != "ET_EXEC"
                or any(p["p_type"] == "PT_LOAD" and p["p_flags"] & 3 == 3 for p in elf.iter_segments())
                or "DT_TEXTREL" in tags or tags["DT_REL"].d_ptr + tags["DT_RELSZ"].d_val != tags["DT_JMPREL"].d_ptr):
            raise ValueError("The album panel does not satisfy the NX500 loader ABI.")


def compile_services(zig, out, env, camera=None):
    cc = [zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9", "-O2", "-static", "-s"]
    with tempfile.TemporaryDirectory(prefix="reframe-wifi-", dir=out) as directory:
        wifi = Path(directory) / "service"
        shutil.copytree(HERE / "service", wifi)
        if camera is not None:
            identity = wifi / "wifi_hotspot_contract.h"
            text = identity.read_text(encoding="utf-8")
            payload = camera.read_bytes()
            text, matched = re.subn(r"(?m)^#define HOT_APP_FNV 0x[0-9a-f]+u$",
                                    f"#define HOT_APP_FNV 0x{fingerprint(payload):08x}u", text)
            if matched != 1 or f"#define HOT_APP_BYTES {len(payload)}u" not in text.splitlines():
                raise ValueError("Unexpected camera application identity contract.")
            identity.write_text(text, encoding="utf-8")
        server = out / "nxl-wifi-server"
        subprocess.run([*cc, wifi / "wifi-server.c", "-o", server], check=True, env=env)
        contract = wifi / "wifi_radio/trial-contract.h"
        text = contract.read_text(encoding="utf-8")
        payload = server.read_bytes()
        text, matched = re.subn(r'("/usr/lib/nx500-gallery/bin/nxl-wifi-server",)\d+u,0x[0-9a-f]+u',
                                rf"\g<1>{len(payload)}u,0x{fingerprint(payload):08x}u", text)
        if matched != 1:
            raise ValueError("Unexpected Wi-Fi server identity contract.")
        contract.write_bytes(text.encode("utf-8"))
        subprocess.run([*cc, wifi / "wifi-radio.c", "-o", out / "nxl-wifi-radio"], check=True, env=env)


def build(zig, out, stock_libs, *, camera):
    env = dict(os.environ, ZIG_LOCAL_CACHE_DIR=str(out / "zig-local"))
    compile_panel(zig, out, stock_libs, env)
    compile_services(zig, out, env, camera=camera)
    cc = [zig, "cc", "-target", "arm-linux.3.5-musleabi", "-mcpu=cortex_a9", "-O2", "-static", "-s"]
    subprocess.run([*cc, "-Wall", "-Wextra", "-Werror", HERE / "region-cn.c", "-o", out / "nxl-region-cn"],
                   check=True, env=env)
