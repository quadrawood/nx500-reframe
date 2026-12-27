"""Build a stock-layout P7 with a guarded CAP address substitution."""
import re
import subprocess
import os
from hashlib import sha256
from pathlib import Path
from shutil import copyfile
from struct import pack, unpack

from elftools.elf.elffile import ELFFile

HERE=Path(__file__).resolve().parent
WORK=HERE.parent
MENU=WORK/'native-menu'
P7_NAME='p7.147.bin'
LIBRARY_NAME='libnx500_native_features.so'
CONTROL=0x80051b10
OLD_P7_SHA='f8e417cb5b55768851ba7e2b8017d3a98dc0b0c8444cc0a5061265cc08dbbf7f'


def branch(source, target, link=False):
    opcode=0xeb000000 if link else 0xea000000
    return pack('<I',opcode | (((target-source-8)//4)&0xffffff))


def put(data, offset, old, new):
    assert len(old)==len(new) and data[offset:offset+len(old)]==old,hex(offset)
    data[offset:offset+len(new)]=new


def compiler(zig,stage):
    return [zig,'cc','-target','arm-linux-gnueabi','-mcpu=cortex_a9'], dict(
        os.environ,ZIG_LOCAL_CACHE_DIR=str(stage/'zig-local'))


def build_p7(stage,stock,zig,night_nr_v4=False):
    stage.mkdir(parents=True,exist_ok=True)
    cc,env=compiler(zig,stage)
    raw=(HERE/'lut_payload.c').read_text(encoding='ascii')
    words=[int(x,16) for x in re.findall(r'0x([0-9a-f]{8})',raw,re.I)]
    assert len(words)==11*(0x4d00//4)
    fnv_words=[]
    for i in range(11):
        h=0x811c9dc5
        for n in words[i*4928:(i+1)*4928]:
            h=((h^n)*0x1000193)&0xffffffff
        fnv_words.append(h)
    (stage/'cap147_table_hashes.inc').write_text(
        '\n'.join(f'    .word 0x{h:08x}' for h in fnv_words)+'\n',encoding='ascii')
    orig=stock
    if sha256(orig).hexdigest()!=OLD_P7_SHA:
        raise ValueError('The P7 input must be extracted from official NX500 1.12.')
    elf=stage/'p7.147.elf'
    linker=stage/'p7.147.ld'
    linker.write_text((HERE/'p7_lut137.ld').read_text(encoding='ascii')
                      .replace('0x80051d7c','0x80051d98')
                      .replace('0x204','0x220').replace('0xbc','0xa0'),encoding='ascii')
    subprocess.run([*cc,'-marm','-nostdlib','-static','-DNX500_PW_CAP_SAFE','-DNX500_PW_REGISTER_TABLES',
                    '-DNX500_PW_OEM_COLOR_SPACE','-DNX500_PW_NATIVE_SLIDERS','-I',stage,
                    '-DNX500_CAP_ROM=1',
                    f'-Wl,-T,{linker}','-Wl,-e,nx500_lut_submit',
                    '-o',elf,HERE/'p7_pw137.S',HERE/'p7_cap147_submit.S'],
                   check=True,env=env)
    out=bytearray(orig)
    with elf.open('rb') as f:
        mounted=ELFFile(f)
        sym=mounted.get_section_by_name('.symtab')
        guard=[]
        for section in ('.pw_start','.pw_dispatch','.pw_get','.lut_submit'):
            entry=mounted.get_section_by_name(section)
            address=entry['sh_addr']
            payload=entry.data()
            offset=address-0x80000000
            out[offset:offset+len(payload)]=payload
            assert not len(payload)%4 and (address&4095)+len(payload)<=4096
            for i,word in enumerate(unpack(f'<{len(payload)//4}I',payload)):
                at=address+i*4
                if at!=CONTROL:
                    guard.append((at,word))
        getter,=sym.get_symbol_by_name('nx500_pw_get')
        p=0x80051b34
        put(out,p-0x80000000,branch(p,0x80063eb4,True),branch(p,getter['st_value'],True))
        guard.append((p,int.from_bytes(out[p-0x80000000:p-0x80000000+4],'little')))
    assert len(out)==len(orig)
    control_offset=CONTROL-0x80000000
    signature=0x43503150
    assert bytes(out[control_offset:control_offset+8])==pack('<2I',0,signature)
    assert bytes(out[0x17933c:0x179340])==pack('<I',signature)
    assert orig[0x179384:0x1793f4]==out[0x179384:0x1793f4]
    assert {i&-4096 for i,(a,b) in enumerate(zip(orig,out)) if a!=b}=={0x51000,0x179000}
    if night_nr_v4:
        from p7_nr_v4 import apply_night_v4
        apply_night_v4(out)
    address=0x80b85000
    out.extend(bytes(address-0x80000000-len(out)))
    for index in range(11):
        start=index*4928
        tag=0xb6a147ce^(address+index*0x5000)
        out.extend(pack('<4929I',*words[start:start+4928],tag))
        out.extend(bytes(0x5000-0x4d04))
    assert len(out)<=0xc00000
    (stage/P7_NAME).write_bytes(out)
    header='static const uint32_t resident147[][2]={\n'
    header+=''.join(f'    {{0x{address:08x}u,0x{word:08x}u}},\n' for address,word in guard)
    (stage/'resident147.h').write_text(header+'};\n',encoding='ascii')
    return orig,bytes(out)


def build_library(stage,zig):
    stage.mkdir(parents=True,exist_ok=True)
    cc,env=compiler(zig,stage)
    library=stage/LIBRARY_NAME
    for name in ('pw_labels143.h','lut_manifest.json'):
        copyfile(HERE/name,stage/name)
    subprocess.run([*cc,'-marm','-O2','-ffreestanding','-fPIC','-fvisibility=hidden','-fno-builtin',
                    '-fno-strict-aliasing','-fno-stack-protector','-fno-unwind-tables',
                    '-fno-asynchronous-unwind-tables','-Wall','-Wextra','-Werror','-nostdlib','-shared',
                    '-DNX500_LUT_MENU=1','-DNX500_PW_BANK_143','-DNX500_CAP_RUNTIME=1',
                    '-DNX500_CAP_ASYNC=1','-DNX500_CAP_RECONCILE=1','-DNX500_CAP_ROM=1',
                    '-Wl,-Bsymbolic,--no-undefined,-soname,libnx500_native_features.so',
                    '-I',stage,'-I',HERE,'-I',MENU,'-o',library,MENU/'native_menu.c',
                    MENU/'legacy/native_loader.c',HERE/'lut_native_switch.c',
                    HERE/'pw_labels.c',HERE/'pw_rom150.c',
                    HERE/'lut_payload.c'],check=True,env=env)
    with library.open('rb') as f:
        elf=ELFFile(f)
        assert all(p['p_flags']&3!=3 for p in elf.iter_segments() if p['p_type']=='PT_LOAD')
        assert not any(item.entry.d_tag=='DT_NEEDED' for item in elf.get_section_by_name('.dynamic').iter_tags())
    return library
