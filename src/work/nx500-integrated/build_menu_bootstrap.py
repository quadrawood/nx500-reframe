"""Compile and link the native loader inside the stock camera menu's text page."""
import hashlib
import io
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
sys.path.insert(0, str(WORK / 'native-tools'))
from elftools.elf.elffile import ELFFile

STOCK = WORK / 'factory-1.12/files/di-camera-app'
PREVIEW = HERE / 'di-camera-app.MENU_BOOTSTRAP_OFFLINE.elf'
DSO = HERE / 'libnx500_native_features.so'
ZIG = WORK / 'native-tools/ziglang/zig.exe'


def build():
    bridge = HERE / 'menu_bootstrap.elf'
    subprocess.run([
        str(ZIG), 'cc', '-target', 'arm-linux-gnueabi', '-mcpu=cortex_a9',
        '-mthumb', '-Oz', '-ffreestanding', '-fno-stack-protector',
        '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-fno-pic',
        '-fno-pie', '-nostdlib', '-static', '-Wl,-e,nx500_menu_switch',
        f'-Wl,-T,{(HERE / "menu_bootstrap.ld").as_posix()}',
        '-o', str(bridge), str(HERE / 'menu_bootstrap.S'),
        str(HERE / 'video_bitrate.S'), str(HERE / 'menu_choices.S'),
        str(HERE / 'menu_commit.S'), str(HERE / 'lens_popup.S'), str(HERE / 'focus_restore.S'),
        str(HERE / 'native_value.S'), str(HERE / 'video_quality.S'), str(HERE / 'size_submenu.S'),
        str(HERE / 'native_loader.c'),
    ], check=True)
    stock = STOCK.read_bytes()
    source = ELFFile(io.BytesIO(stock))
    compiled = ELFFile(io.BytesIO(bridge.read_bytes()))
    segments = [s for s in source.iter_segments()
                if s['p_type'] == 'PT_LOAD' and s['p_flags'] == 5]
    text, = segments
    result = bytearray(stock)
    assert compiled.header.e_entry == 0x32137c
    for section, first, last in (('.menu_commit', 0x1b901c, 0x1b90e8),
                                 ('.lens_popup', 0x1b9d78, 0x1b9e40),
                                 ('.video_bitrate', 0x1d9944, 0x1d99fc),
                                 ('.native_value', 0x1ff988, 0x1ffa14),
                                 ('.choice_live', 0x1ffb70, 0x1ffbd0),
                                 ('.choice_secondary', 0x1ffbd0, 0x1ffc18),
                                 ('.choice_default', 0x1ffc50, 0x1ffc94),
                                 ('.focus_restore', 0x26c210, 0x26c2e4),
                                 ('.video_quality', 0x27ae8c, 0x27aef8),
                                 ('.size_submenu', 0x3207fc, 0x32095c),
                                 ('.menu_switch', 0x32137c, 0x321548),
                                 ('.menu_loader', 0x3216f8, 0x3218cc),
                                 ('.menu_restore', 0x3218cc, 0x3218fc)):
        patch = compiled.get_section_by_name(section)
        assert patch['sh_addr'] == first and 0 < patch['sh_size'] <= last-first
        assert first >> 12 == (last - 1) >> 12
        offset = first - text['p_vaddr'] + text['p_offset']
        result[offset:offset + patch['sh_size']] = patch.data()
        print(f'{section} {first:#x}–{first + patch["sh_size"]:#x}')
    assert len(result) == len(stock)
    PREVIEW.write_bytes(result)
    print(f'{PREVIEW.name}  {hashlib.sha256(result).hexdigest()}')
    subprocess.run([
        str(ZIG), 'cc', '-target', 'arm-linux-gnueabi', '-mcpu=cortex_a9',
        '-marm', '-O2', '-ffreestanding', '-fPIC', '-fvisibility=hidden',
        '-fno-builtin', '-fno-stack-protector', '-fno-unwind-tables',
        '-fno-asynchronous-unwind-tables', '-Wall', '-Wextra', '-Werror',
        '-nostdlib', '-shared', '-DNX500_FIRMWARE_BUILD',
        '-Wl,-soname,libnx500_native_features.so',
        '-o', str(DSO), str(HERE / 'native_rows.c'), str(WORK / 'nx500_features_candidate.c'),
    ], check=True)
    print(f'{DSO.name}  {hashlib.sha256(DSO.read_bytes()).hexdigest()}')


if __name__ == '__main__':
    build()
