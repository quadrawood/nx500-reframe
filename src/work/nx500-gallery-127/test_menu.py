"""Exercise 1.25 and the unchanged 1.24 module at their native entry points."""
import io
import itertools
import struct
import sys
import zipfile

from build_app import HERE, ROOT, WORK, ELFFile, RESUME

sys.path.insert(0,str(WORK))
from nx500_menu_fixture import inited, bind, row, run
from unicorn import UC_HOOK_CODE, UC_PROT_EXEC, UC_PROT_READ, UC_PROT_WRITE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3
from unicorn.arm_const import UC_ARM_REG_SP,UC_ARM_REG_PC,UC_ARM_REG_LR


CURRENT=(HERE/'di-camera-app.126').read_bytes()
OLD=(RESUME/'di-camera-app.124').read_bytes()
PREVIOUS=(WORK/'nx500-gallery/di-camera-app.125').read_bytes()
PAGES=(0x1b9000,0x1ff000,0x2ad000,0x320000)
SETTINGS=0x47cff0
BASE=0x950000
NEW=0x953000
WRAPPER=0x1100000
LEGACY=0x1400000
DL=0x1700000


def map_elf(cpu, data, bias):
    image=ELFFile(io.BytesIO(data))
    for segment in image.iter_segments():
        if segment['p_type']!='PT_LOAD':
            continue
        address=bias+segment['p_vaddr']
        first=address&-4096
        end=(address+segment['p_memsz']+4095)&-4096
        cpu.mem_map(first,end-first)
        cpu.mem_write(address,segment.data())
        flags=segment['p_flags']
        cpu.mem_protect(first,end-first,((flags&4)>>2)|(flags&2)|((flags&1)<<2))
    return image


def string(cpu,address,length):
    return bytes(cpu.mem_read(address,length)).partition(b'\0')[0]


def symbol(elf,name):
    item,=elf.get_section_by_name('.dynsym').get_symbol_by_name(name)
    return item['st_value']


def scenario(old_pages=(),failure=None,old_image=OLD):
    with zipfile.ZipFile(ROOT/'outputs/NX500_代码归档_2026-12-02.zip') as archive:
        legacy=archive.read('baseline/1.22/rootfs/libnx500_native_features.so')
    cpu=inited(ELFFile(io.BytesIO(CURRENT)))
    for page in old_pages:
        cpu.mem_write(page,old_image[page-0x8000:page-0x8000+4096])
    for page in (*PAGES,0x31f000,0x321000,0x1d9000,0x27a000):
        cpu.mem_protect(page,4096,UC_PROT_READ|UC_PROT_EXEC)
    lib=map_elf(cpu,(HERE/'libnx500_native_features.so').read_bytes(),WRAPPER)
    fallback=map_elf(cpu,legacy,LEGACY)
    map_elf(cpu,(WORK/'factory-1.12/files/libdl-2.13.so').read_bytes(),DL)
    entry='nx500_install_native_rows'
    cpu.mem_write(0x448a58,struct.pack('<I',0x940400))
    cpu.mem_write(0x940400,struct.pack('<5I',1,0x940440,0,int(failure=='busy'),0))
    cpu.mem_write(0x940440,struct.pack('<5I',DL,0x940480,0,0,0))
    cpu.mem_write(0x940480,b'/lib/libdl.so.2\0')
    cpu.mem_write(0x534f98,struct.pack('<I',0x940800))
    bind(cpu,0xae290,lambda c:c.reg_write(UC_ARM_REG_R0,0))
    bind(cpu,0xac0e8,lambda c:c.reg_write(UC_ARM_REG_R0,0 if c.reg_read(UC_ARM_REG_R1)==1 and failure!='missing-panel' else 0xffffffff))
    records=[]
    def allocate(c):
        size=c.reg_read(UC_ARM_REG_R0)
        assert size in (0x9cc,0xa1c)
        records.append(size)
        c.reg_write(UC_ARM_REG_R0,BASE if size==0x9cc else (0 if failure=='oom' else NEW))
    bind(cpu,0xac394,allocate)

    def open_library(c):
        name=string(c,c.reg_read(UC_ARM_REG_R0),80)
        addresses={b'/usr/lib/libnx500_native_features.so':2 if failure=='legacy-only' else 1,
                   b'/usr/lib/libnx500_124_native.so':0 if failure=='missing-legacy' else 2}
        c.reg_write(UC_ARM_REG_R0,addresses[name])

    def resolve(c):
        assert string(c,c.reg_read(UC_ARM_REG_R1),50)==entry.encode()
        handle=c.reg_read(UC_ARM_REG_R0)
        assert handle in (1,2)
        c.reg_write(UC_ARM_REG_R0,(WRAPPER+symbol(lib,entry)) if handle==1 else LEGACY+symbol(fallback,entry))
    def intercept(address, callback):
        def returned(c, pc, size, context):
            callback(c)
            c.reg_write(UC_ARM_REG_PC,c.reg_read(UC_ARM_REG_LR))
        cpu.hook_add(UC_HOOK_CODE,returned,begin=address,end=address)
    intercept(DL+0xac8,open_library)
    intercept(DL+0xbbc,resolve)
    intercept(DL+0xb5c,lambda c:c.reg_write(UC_ARM_REG_R0,0))
    calls=[]
    for location,name in ((0xc2fa4,'detach'),(0x31f3cc,'delete'),(0x32137c,'redraw')):
        intercept(location,lambda c,n=name:calls.append(n))

    def enter():
        cpu.reg_write(UC_ARM_REG_SP,0x9f8000)
        cpu.reg_write(UC_ARM_REG_LR,0x9f0000)
        try:
            cpu.emu_start(0x2ad870,0x2ad950,count=100000)
        except Exception as error:
            raise RuntimeError(old_pages,failure,hex(cpu.reg_read(UC_ARM_REG_PC)),hex(cpu.reg_read(UC_ARM_REG_LR)),records,calls) from error
        assert cpu.reg_read(UC_ARM_REG_PC)==0x2ad950
        assert cpu.reg_read(UC_ARM_REG_SP)==0x9f7ee0

    enter()
    actual=struct.unpack('<II',cpu.mem_read(SETTINGS,8))
    active=not old_pages and failure is None
    stopped_before_install=('busy','missing-legacy','stock-loader-page')
    expected=(27,NEW) if active else ((24,0x53c448) if failure in stopped_before_install else (26,BASE))
    assert actual==expected,(old_pages,failure,actual,expected,records)
    assert calls==([] if expected[0]==24 else ['detach','delete','redraw'])
    enter()
    assert calls==([] if expected[0]==24 else ['detach','delete','redraw'])
    if actual[0]>=26:
        layout=actual[1]
        assert row(cpu,layout+24*36)[2]==0x9d0 and row(cpu,layout+25*36)[2]==0x9d8
        assert row(cpu,0x4896e0)[3]==row(cpu,0x4878d8)[3]==13
    if not active:
        return

    # The SD trace observed 24 rows with the retained layout pointer.
    # Repair both that row and any aliases with the same mismatch, one redraw.
    aliases=[a+12 for a in range(0x47cf78,0x47dc20,36)
             if struct.unpack('<I',cpu.mem_read(a+16,4))[0]==NEW]
    assert len(aliases)==27
    for address in aliases[::2]:
        cpu.mem_write(address,struct.pack('<I',24))
    cpu.mem_write(SETTINGS,struct.pack('<I',24))
    enter()
    assert all(struct.unpack('<I',cpu.mem_read(a,4))[0]==27 for a in aliases)
    assert calls==['detach','delete','redraw']*2 and records==[0x9cc,0xa1c],(calls,records)
    enter()
    assert calls==['detach','delete','redraw']*2
    cpu.mem_write(SETTINGS,struct.pack('<II',24,0x678db0))
    enter()
    assert struct.unpack('<II',cpu.mem_read(SETTINGS,8))==(24,0x678db0)
    assert calls==['detach','delete','redraw']*2
    cpu.mem_write(SETTINGS,struct.pack('<II',27,NEW))

    item=row(cpu,NEW+26*36)
    assert item[2:4]==(0x9c0,2)
    assert string(cpu,item[0],24)=='无线相簿'.encode()
    assert [row(cpu,item[4]+i*36)[3] for i in range(2)]==[0,1]
    assert run(cpu,0x1ff988,0x9c0)==0
    assert run(cpu,0x1ffb70,0x9c0)==0xffffffff
    assert run(cpu,0x1ffc50,0x9c0)==0xffffffff

    workers=[]
    def create(c):
        workers.append((c.reg_read(UC_ARM_REG_R2),c.reg_read(UC_ARM_REG_R3)))
        assert workers[-1][1]==NEW
        c.mem_write(c.reg_read(UC_ARM_REG_R0),struct.pack('<I',42))
        c.reg_write(UC_ARM_REG_R0,0)
    bind(cpu,0xacb14,create)
    bind(cpu,0xae77c,lambda c:c.reg_write(UC_ARM_REG_R0,0))
    commands=[]
    bind(cpu,0xadd08,lambda c:commands.append(string(c,c.reg_read(UC_ARM_REG_R0),64)))
    for option,count in [(0,0),(1,1),(1,1),(2,1)]:
        cpu.mem_write(0x940100,struct.pack('<4I',5,2,0x9c0,option))
        cpu.reg_write(UC_ARM_REG_SP,0x9f8000)
        cpu.reg_write(UC_ARM_REG_R0,0x940100)
        cpu.emu_start(0x1b901c,0x1b95c0,count=5000)
        assert cpu.reg_read(UC_ARM_REG_PC)==0x1b95c0 and len(workers)==count
    run(cpu,*workers[0])
    assert commands==[b'exec /usr/lib/nx500-gallery/open-gallery']


if __name__=='__main__':
    for switches in itertools.product((False,True),repeat=len(PAGES)):
        scenario(tuple(p for p,old in zip(PAGES,switches) if old))
    for case in ('busy','missing-legacy','legacy-only','oom','missing-panel'):
        scenario(failure=case)
    scenario((0x2ad000,),old_image=PREVIOUS)
    stock=(WORK/'factory-1.12/files/di-camera-app').read_bytes()
    scenario((0x321000,),failure='stock-loader-page',old_image=stock)
    print('PASS native album menu/action, retained table repair and unknown-pointer refusal, repeated entry, mixed pages and loader fallbacks')
