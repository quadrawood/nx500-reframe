"""Link the dual-band gallery entry within established ARM instruction pages."""
import io
import struct
import subprocess
import sys
from pathlib import Path

HERE=Path(__file__).resolve().parent
WORK=HERE.parent
ROOT=WORK.parent
OLD=WORK/'nx500-integrated'
RESUME=WORK/'nx500-resume-menu'
ZIG=WORK/'native-tools/ziglang/zig.exe'
sys.path.insert(0,str(WORK/'native-tools'))
from elftools.elf.elffile import ELFFile


def replace_once(source, before, after):
    if source.count(before)!=1:
        raise ValueError(f'Unexpected source block: {before}')
    return source.replace(before,after)


def main():
    baseline=(RESUME/'di-camera-app.124').read_bytes()
    app=bytearray(baseline)
    def source(name, text):
        path=HERE/name
        path.write_bytes(text.encode('ascii'))
        return path

    # Mask the low flag bit of the row count to accept both compatible layouts.
    commit=(OLD/'menu_commit.S').read_text()
    commit=replace_once(commit,'    beq change_native_setting\n','    beq change_native_setting\n    cmp.w r4, #0x9c0\n    beq change_native_setting\n')
    commit=replace_once(commit,'    cmp r0, #26\n','    bic r0, r0, #1\n    cmp r0, #26\n')
    value=(OLD/'native_value.S').read_text()
    value=replace_once(value,'    cmp r0, #26\n','    bic r0, r0, #1\n    cmp r0, #26\n')
    choices=(OLD/'menu_choices.S').read_text()
    # The stock selectors return an all-bits mask for unused key 0x9c0.
    # Keep their existing dispatch byte-for-byte.
    movie=replace_once((OLD/'size_submenu.S').read_text(),'    cmp r0, #26\n','    bic r0, r0, #1\n    cmp r0, #26\n')
    resume=replace_once((RESUME/'resume_menu.S').read_text(),'    cmp r0, #26\n','    bic r0, r0, #1\n    cmp r0, #26\n')
    # The DSO owns identity checks for a retained 24-row layout. The older DSO
    # declines such a layout, so the new entry can run with either DSO.
    resume=replace_once(resume,'    ldreq r2, =0x53c448\n    cmpeq r1, r2\n','')
    resume=replace_once(resume,'    bl nx500_load_122\n',
                        '    ldr r0, =0x3214f4\n'
                        '    ldr r1, [r0]\n    ldr r2, =0xe3080a58\n'
                        '    cmp r1, r2\n    bne resume_stock\n'
                        '    bl nx500_load_retained\n')
    resume=replace_once(resume,'    /* Loader result 0 means it published the complete layout and retained the DSO. */\n',
                        '    /* 2 means the already retained DSO repaired its existing rows. */\n    bic r0, r0, #2\n')
    linked=HERE/'gallery_hooks.elf'
    sections=[('.menu_commit',0x1b901c,0x1b90e8),('.native_value',0x1ff988,0x1ffa14),
              ('.choice_live',0x1ffb70,0x1ffbd0),('.choice_secondary',0x1ffbd0,0x1ffc18),
              ('.choice_default',0x1ffc50,0x1ffc94),('.size_submenu',0x3207fc,0x32095c)]
    inputs=[source(name,text) for name,text in [('commit.S',commit),('value.S',value),('choices.S',choices),('size.S',movie)]]
    ld=(OLD/'menu_bootstrap.ld').read_text().replace('ENTRY(nx500_menu_switch)','ENTRY(nx500_menu_event)')
    boot=(RESUME/'resume_menu.ld').read_text()
    ld=ld.replace('SECTIONS\n{','\n'.join(boot.splitlines()[2:7])+'\nSECTIONS\n{')
    ld=ld.replace('SECTIONS\n{','nx500_load_retained = 0x3214f4;\nSECTIONS\n{')
    ld=ld.replace('SECTIONS\n{','SECTIONS\n{\n    .radio_country 0x12b5a0 : { KEEP(*(.radio_country)) }')
    # The native writer already accepted the factory's two ASCII letters at
    # this instruction. Substitute CN for the buffer value only.
    country=source('country.S','.syntax unified\n.arm\n.section .radio_country,"ax",%progbits\n    movw r3, #0x4e43\n')
    sections.append(('.radio_country',0x12b5a0,0x12b5a4))
    ld=ld.replace('    .video_quality 0x27ae8c : { KEEP(*(.video_quality)) }','    .video_quality 0x27ae8c : { KEEP(*(.video_quality)) }\n    .resume_menu 0x2ad878 : { KEEP(*(.resume_menu)) }')
    command=[ZIG,'cc','-target','arm-linux-gnueabi','-mcpu=cortex_a9','-marm','-nostdlib','-static','-Wl,-e,nx500_menu_event']
    subprocess.run([*command,f'-Wl,-T,{source("gallery_hooks.ld",ld).as_posix()}', '-o',linked,
                    *inputs,source('resume.S',resume),country], check=True)
    elf=ELFFile(io.BytesIO(linked.read_bytes()))
    for name,start,stop in [*sections,('.resume_menu',0x2ad878,0x2ad950)]:
        part=elf.get_section_by_name(name)
        assert part['sh_addr']==start and start+part['sh_size']<=stop and start//4096==(stop-1)//4096
        assert part['sh_flags'] & 4, name
        offset=start-0x8000
        if name.startswith('.choice_'):
            assert part.data()==baseline[offset:offset+part['sh_size']]
        if name=='.radio_country':
            assert part['sh_size']==4 and struct.unpack_from('<I',baseline,offset)[0]==0xe1d030b0
        app[offset:offset+part['sh_size']]=part.data()
    # Use all modified words as the activation contract. No new data addresses.
    guards=[]
    for offset in range(0,len(app)-3,4):
        old, new=baseline[offset:offset+4],app[offset:offset+4]
        if old!=new and offset+0x8000!=0x12b5a0:
            guards.append((offset+0x8000,struct.unpack('<I',new)[0]))
    guard='static const word gallery_guards[][2]={\n'+''.join(f'    {{0x{va:x},0x{word:08x}}},\n' for va,word in guards)+'};\n'
    source('gallery_dispatch_contract.h',guard)
    (HERE/'di-camera-app.126').write_bytes(app)
    subprocess.run([ZIG,'cc','-target','arm-linux-gnueabi','-mcpu=cortex_a9','-marm','-O2','-ffreestanding',
                    '-fPIC','-fvisibility=hidden','-fno-builtin','-fno-strict-aliasing','-fno-stack-protector','-fno-unwind-tables',
                    '-fno-asynchronous-unwind-tables','-Wall','-Wextra','-Werror','-nostdlib','-shared',
                    '-Wl,-Bsymbolic,-soname,libnx500_native_features.so','-o',HERE/'libnx500_native_features.so',
                    HERE/'native_gallery.c',OLD/'native_loader.c'],check=True)


if __name__=='__main__':
    main()
