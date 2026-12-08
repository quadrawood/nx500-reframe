"""Verify the stock ARM routes and package the read-only SD sampler."""
import hashlib
import io
import os
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
ROOT = WORK.parent
sys.path.insert(0, str(WORK/'native-tools'))
from elftools.elf.elffile import ELFFile

BASE = WORK/'nx500-portrait136'
FACTORY = WORK/'factory-1.12'
APP = BASE/'di-camera-app.131'
ZIG = WORK/'native-tools/ziglang/zig.exe'
SHELL = Path('C:/Program Files/Git/bin/sh.exe')


def word(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def verify_routes():
    app = APP.read_bytes()
    file = FACTORY/'files/libuser-spec.so'
    user = file.read_bytes()
    p7 = next((FACTORY/'segments').glob('part05_*.bin')).read_bytes()
    assert hashlib.sha256(p7).hexdigest() == 'f8e417cb5b55768851ba7e2b8017d3a98dc0b0c8444cc0a5061265cc08dbbf7f'
    assert word(app, 0x47f8a0-0x10000) == 0x404808     # Classic, stock menu row 2.
    assert word(app, 0x47f8c4-0x10000) == 0x404ec4     # Vivid, stock menu row 3.
    assert word(app, 0x495634-0x10000) == 0x404808     # Classic, stock PW gadget.
    assert word(app, 0x495650-0x10000) == 0x404ec4
    assert b'MULTI_MENU_EQUALISER_CLASSIC\0' in app and b'PB_SLIDE_SHOW_EFFECT_VIVID\0' in app
    assert word(user, 0x6c38) == 0xe2800e17           # ADD r0, r0, #0x170.
    assert 0x4930+word(user,0x572c)+word(user,0x6e5c) == 0x37330
    with file.open('rb') as stream:
        elf = ELFFile(stream)
        symtab = elf.get_section_by_name('.dynsym')
        sym, = symtab.get_symbol_by_name('_m_us_data_info')
        assert sym['st_value'] == 0x37364
        rel, = (r for r in elf.get_section_by_name('.rel.dyn').iter_relocations() if r['r_offset']==0x37330)
        assert symtab.get_symbol(rel['r_info_sym']).name == sym.name
    assert word(p7,0x61b08+(0xda-1)*4) == 0x8006390c
    assert word(p7,0x63914) == 0xe2800e17
    assert word(p7,0x63914-0xa84) == 0x8141ce04
    elf = ELFFile(io.BytesIO(app))
    syms = elf.get_section_by_name('.dynsym')
    copy, = (r for r in elf.get_section_by_name('.rel.dyn').iter_relocations()
             if r['r_info_type'] == 20 and syms.get_symbol(r['r_info_sym']).name == '_m_us_data_info')
    address = copy['r_offset']
    assert address == 0x49d0f8
    assert any(seg['p_type']=='PT_LOAD' and seg['p_flags']==6 and
               seg['p_vaddr']<=address<=seg['p_vaddr']+seg['p_memsz']-4 for seg in elf.iter_segments())
    signatures = [0x11620,0x6390c,0x11e20c,0x11e678,0x3837f0,0x382c5c,0x382b00]
    ep = HERE/'samsung-ep'
    assert b'SYSTEM_BASE\t\t\t\t(0x00000000)' in (ep/'map.h').read_bytes()
    assert b'DRIME5_PA_EP\t\t\t(SYSTEM_BASE + 0x20820000)' in (ep/'map.h').read_bytes()
    assert b'D5_EP_INTR_STATUS_JPEG\t\t0x10D8' in (ep/'d5_ep_regs.h').read_bytes()
    assert b'EP_K_INT_ACC_3DLUT_RD_FINISH = 7' in (ep/'d5_ep_type.h').read_bytes()
    driver=(ep/'d5_ep_intr.c').read_bytes()
    assert b'status = READ_EP_REG(D5_EP_INTR_STATUS_JPEG);' in driver
    assert b'WRITE_EP_REG(D5_EP_INTR_CLEAR_JPEG,' in driver
    guards = [f'#define APP_PREFERENCE_COPY 0x{address:08x}u', '#define RTOS_PREF_POINTER 0x8141ce04u',
              '#define EP_ACC_STATUS 0x208210d8u', '#define EP_LUT_RD_FINISH (1u << 7)',
              'static const unsigned char getter_guard[] = {'+
              ', '.join(f'{x:#04x}' for x in user[0x6c2c:0x6c40])+ '};',
              'static const uint32_t rtos_guards[][3] = {']
    for offset in signatures:
        guards.append(f'    {{0x{0x80000000+offset:08x}u, 0x{word(p7,offset):08x}u, 0x{word(p7,offset+4):08x}u}},')
    guards += ['};', 'static const uint32_t menu_guards[][2] = {']
    for point in (0x2ad878,0x2ad8d0,0x32137c,0x321384,0x3214d8,0x3214f4,0x321504,0x3216f8,0x1b901c,0x1ff988,0x3207fc):
        guards.append(f'    {{0x{point:08x}u, 0x{word(app,point-0x8000):08x}u}},')
    (HERE/'observe_guard.h').write_bytes(('\n'.join(guards+['};'])+'\n').encode('ascii'))


def main():
    verify_routes()
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(WORK/'nx500-upstream/zig-global'),
               ZIG_LOCAL_CACHE_DIR=str(HERE/'zig-local'))
    helper = HERE/'nx500_pw.arm'
    subprocess.run([ZIG, 'cc', '-target', 'arm-linux.3.5-musleabi', '-mcpu=cortex_a9',
                    '-O2', '-static', '-s', '-Wall', '-Wextra', '-Werror', HERE/'observe.c',
                    '-o', helper], env=env, check=True)
    with helper.open('rb') as stream:
        elf = ELFFile(stream)
        assert elf['e_machine'] == 'EM_ARM'
        assert all(seg['p_type'] != 'PT_INTERP' and (seg['p_flags'] & 3) != 3 for seg in elf.iter_segments())
    autoexec = (HERE/'autoexec.sh').read_bytes().replace(b'\r\n', b'\n')
    subprocess.run([SHELL, '-n'], input=autoexec, check=True)
    previous, = (ROOT/'outputs').glob('NX500_1.36_CN_YuNet_*_SD刷机测试包.zip')
    result = ROOT/'outputs/NX500_A18_DMA与菜单恢复_实机只读探针_r7.zip'
    with zipfile.ZipFile(previous) as old, zipfile.ZipFile(result, 'w', zipfile.ZIP_DEFLATED) as new:
        for name in ('info.tg', 'nx_cs.adj'):
            new.writestr(name,old.read('首刷诊断/'+name))
        new.writestr('autoexec.sh', autoexec)
        new.write(helper, helper.name)
        new.write(HERE/'诊断说明.txt', '诊断说明.txt')
    with zipfile.ZipFile(result) as archive:
        assert archive.testzip() is None and 'nx500.bin' not in archive.namelist()
        assert archive.read(helper.name) == helper.read_bytes()
    print('PASS stock data routes, ARM static ELF, SD read-only diagnostic archive')


if __name__ == '__main__':
    main()
