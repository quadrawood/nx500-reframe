"""Link the normal firmware entry points for the NX500 1.37 Picture Wizard."""
import hashlib
import io
import os
import re
import subprocess
import sys
from struct import pack, unpack

from build_observer import FACTORY, HERE, ROOT, WORK, ZIG
from elftools.elf.elffile import ELFFile
from test_menu_recovery_137 import APPCOPY, build as build_recovery

STAGE = WORK/'nx500-lut137'
PRIOR = WORK/'nx500-portrait131'
ENV = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(WORK/'nx500-upstream/zig-global'),
           ZIG_LOCAL_CACHE_DIR=str(STAGE/'zig-local'))
CC = [ZIG, 'cc', '-target', 'arm-linux-gnueabi', '-mcpu=cortex_a9']
APP = STAGE/'di-camera-app.137'
P7 = STAGE/'p7.137.bin'
LIB = STAGE/'libnx500_native_features.so'
P7_BASE = 0x80000000
APP_BASE = 0x8000
OLD_P7_SHA = 'f8e417cb5b55768851ba7e2b8017d3a98dc0b0c8444cc0a5061265cc08dbbf7f'
SLOT_GETTERS = (0x80051b34, 0x80051b7c, 0x80051bac, 0x80051bdc, 0x80051c2c,
                0x80051c64, 0x80051c9c, 0x80051cd4)


def branch(source,target, link=False):
    return pack('<I',(0xeb000000 if link else 0xea000000) | (((target-source-8)//4)&0xffffff))


def put(data, offset, old, new):
    assert len(old)==len(new) and data[offset:offset+len(old)]==old,hex(offset)
    data[offset:offset+len(new)]=new


def build_p7(*, stage=STAGE, output=P7, env=ENV, defines=()):
    factory, = (FACTORY/'segments').glob('part05_*.bin')
    original=factory.read_bytes()
    assert hashlib.sha256(original).hexdigest()==OLD_P7_SHA
    out=bytearray(original)
    elf=stage/'p7_lut.elf'
    subprocess.run([*CC,*defines,'-nostdlib','-static','-Wl,-e,nx500_lut_submit',
                    f'-Wl,-T,{HERE/"p7_lut137.ld"}','-o',elf,
                    HERE/'p7_lut137.S',HERE/'p7_pw137.S'],check=True,env=env)
    with elf.open('rb') as f:
        e=ELFFile(f)
        symbols=e.get_section_by_name('.symtab')
        sym=lambda n:symbols.get_symbol_by_name(n)[0]['st_value']
        assert sym('nx500_lut_save')==0x80179384 and sym('nx500_pw_profile')==0x80051ab8
        active=[]
        registry='-DNX500_PW_REGISTER_TABLES' in defines
        sections=('.pw_start','.pw_dispatch','.pw_get') if registry else ('.pw_start','.pw_get','.lut_submit')
        for name in sections:
            section=e.get_section_by_name(name)
            address=section['sh_addr']
            offset=address-P7_BASE
            payload=section.data()
            out[offset:offset+len(payload)]=payload
            active.append((address,payload))
        if registry:
            active.append((P7_BASE+0x179314,original[0x179314:0x1793f4]))
            for address,stock in ((0x3837f4,0x81101e00),(0x3837fc,0x81115200),
                                  (0x382c5c,0x81119f00),(0x382b18,0x81188e00)):
                assert unpack('<I',original[address:address+4])==(stock,)
        for address in (SLOT_GETTERS[:1] if registry else SLOT_GETTERS):
            new=branch(address,sym('nx500_pw_get'),True)
            put(out,address-P7_BASE,branch(address,0x80063eb4,True),new)
            active.append((address,new))
        if not registry:
            done=branch(0x80051d08,sym('nx500_pw_profile_done'))
            put(out,0x51d08,bytes.fromhex('08d08de2'),done)
            active.append((0x80051d08,done))
    # The original fixed allocator retains its upper boundary. A restart may
    # reset the mailbox while EP still references a table in the LUT bank.
    assert out[0x11da4:0x11dac]==pack('<II',0x817e0ba0,0x817e4ba0)
    if '-DNX500_PW_RETAIN_BANK' in defines:
        assert '-DNX500_PW_BANK_143' in defines
        reservation=0x817e6000
    else:
        reservation=0x8181d000 if '-DNX500_PW_BANK_143' in defines else 0x817f0000
    for offset in (0x11770,0x1192c):
        value=pack('<I',reservation)
        put(out,offset,pack('<I',0x817e4ba0),value)
        active.append((P7_BASE+offset,value))
    assert len(out)==len(original)
    output.write_bytes(out)
    limit=max(len(b)//4 for _,b in active)
    lines=[f'static const struct {{unsigned address,size,words[{limit}];}} resident137[]={{']
    for address,b in active:
        assert (address&4095)+len(b)<=4096 and not len(b)%4
        words=','.join(f'0x{v:08x}u' for v in unpack(f'<{len(b)//4}I',b))
        lines.append(f'    {{0x{address:08x}u,{len(b)//4},{{{words}}}}},')
    lines.append('};')
    (stage/'resident137.h').write_text('\n'.join(lines)+'\n',encoding='ascii')
    return original,bytes(out)


def build_app():
    original=build_recovery()
    app=bytearray(original)
    # sub.w r0,r4,#0x9c0; cmp r0,#2; bls 0x1b9092.
    # With an unsigned test the admitted keys are exactly 9c0..9c2.
    edits={
        0x1b9048:('6008b0f59c6f20d0','a4f51c60022820d9'),
        0x1b909e:('0228','0328'),
        0x1ff9fc:('020050e3','030050e3'),
        0x2ad8e8:('020050e3','030050e3'),
        0x32082e:('0228','0328'),
    }
    for address,(before,after) in edits.items():
        put(app,address-APP_BASE,bytes.fromhex(before),bytes.fromhex(after))
    before,after=ELFFile(io.BytesIO(original)),ELFFile(io.BytesIO(app))
    assert [s.header for s in before.iter_segments()]==[s.header for s in after.iter_segments()]
    APP.write_bytes(app)
    header=(PRIOR/'menu128_contract.h').read_text(encoding='ascii')
    for match in re.finditer(r'\{(0x[0-9a-f]+), (0x[0-9a-f]+)\}',header):
        addr=int(match[1],16)-APP_BASE
        word,=unpack('<I',app[addr:addr+4])
        assert original[addr:addr+4]==pack('<I',int(match[2],16))
        header=header.replace(match[0],f'{{{match[1]}, 0x{word:08x}}}',1)
    (STAGE/'menu128_contract.h').write_text(header,encoding='ascii')
    return original,bytes(app)


def build_library():
    menu=(PRIOR/'native_menu.c').read_text(encoding='utf-8')
    edits=(
        ('_Static_assert(sizeof(struct row) == 36, "NX500 menu ABI");',
         '_Static_assert(sizeof(struct row) == 36, "NX500 menu ABI");\n'
         '#define NX500_ROW_DEFINED\n#include "lut_switch.h"\nint nx500_pw_backend_set(int);'),
        ('int request;','int request;\n    struct lut_switch lut;'),
        ('    if (key==portrait_key) {',
         '    if (key==lut_key) {\n'
         '        if (layout!=published || !menu_code_present()) return;\n'
         '        const word visible=*(const volatile word *)0x534e80;\n'
         '        if (nx500_lut_switch_commit(&layout->lut,visible,(unsigned)value)>0)\n'
         '            ((struct row *)layout->base)[28].children=layout->lut.parent.children;\n'
         '        return;\n'
         '    }\n    if (key==portrait_key) {'),
        ('row->count!=24 && row->count!=28','row->count!=24 && row->count!=29'),
        ('row->count=28;', 'row->count=29;'),
        ('    published=layout;',
         '    nx500_lut_switch_init(&layout->lut,nx500_pw_backend_set);\n'
         '    ((struct row *)layout->base)[28]=layout->lut.parent;\n'
         '    published=layout;'),
    )
    for before,after in edits:
        assert before in menu
        menu=menu.replace(before,after)
    source=STAGE/'native_menu.c'
    source.write_text(menu,encoding='utf-8')
    assets=[]
    for name,expected in (('gr2','e4e70328afb3e60a7ab8adee57dd4c8dd8345051be8b0209b76e2cb3d7a86944'),
                          ('grneg','c39ab1813d87fb4c890e79b5ef65d60bd1d9a132d953699597ac48a1366864f5')):
        b=(HERE/f'assets/{name}.bin').read_bytes()
        assert len(b)==0x4d00 and hashlib.sha256(b).hexdigest()==expected
        assets.append(unpack(f'<{len(b)//4}I',b))
    lut=STAGE/'lut_payload.c'
    lut.write_text('\n'.join('const unsigned '+name+'[]={\n'+
                             '\n'.join(','.join(f'0x{v:08x}u' for v in words[i:i+8])+','
                                       for i in range(0,len(words),8))+'\n};'
                             for name,words in zip(('nx500_gr_positive','nx500_gr_negative'),assets)),
                   encoding='ascii')
    subprocess.run([*CC,'-marm','-O2','-ffreestanding','-fPIC','-fvisibility=hidden','-fno-builtin',
                    '-fno-strict-aliasing','-fno-stack-protector','-fno-unwind-tables',
                    '-fno-asynchronous-unwind-tables','-Wall','-Wextra','-Werror','-nostdlib','-shared',
                    '-Wl,-Bsymbolic,-soname,libnx500_native_features.so','-I',STAGE,'-I',HERE,'-I',PRIOR,
                    '-o',LIB,source,WORK/'nx500-integrated/native_loader.c',HERE/'lut_native_switch.c',
                    HERE/'pw_labels.c',HERE/'pw_backend137.c',lut],check=True,env=ENV)
    with LIB.open('rb') as f:
        image=ELFFile(f)
        assert all(s['p_flags']&3!=3 for s in image.iter_segments() if s['p_type']=='PT_LOAD')
        assert all(s.name in ('','_DYNAMIC') or s['st_shndx']!='SHN_UNDEF'
                   for s in image.get_section_by_name('.dynsym').iter_symbols())


if __name__=='__main__':
    STAGE.mkdir(exist_ok=True)
    build_p7()
    build_app()
    build_library()
    print('Built native menu, P7 route and both pinned Ricoh tables')
