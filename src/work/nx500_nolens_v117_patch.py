import io
import struct
from pathlib import Path
from nx500_menu_fixture import ELFFile, run, stock, elf, machine
from unicorn import UC_HOOK_CODE, UC_PROT_READ, UC_PROT_EXEC

def branch(address, target):
    delta = target - address - 8
    assert delta % 4 == 0 and -(1<<25) <= delta < 1<<25
    return struct.pack('<I', 0xea000000 | ((delta//4) & 0xffffff))

rx = next(p for p in elf.iter_segments() if p['p_type'] == 'PT_LOAD' and p['p_flags'] == 5)
def to_offset(address):
    assert rx['p_vaddr'] <= address < rx['p_vaddr'] + rx['p_filesz']
    return address - rx['p_vaddr'] + rx['p_offset']

patches=[]
def add(address, new, expected=None):
    old=stock[to_offset(address):to_offset(address)+len(new)]
    if expected is not None:
        assert old.hex()==expected
    patches.append((address,old,new))

for address, old in ((0xf5cd4,'2b2704eb'),(0xe5128,'166a04eb'),(0x224e80,'c06affeb')):
    add(address,bytes.fromhex('0100a0e3'),old)

obj=ELFFile(io.BytesIO(Path('work/nx500_popup_117.o').read_bytes()))
code=obj.get_section_by_name('.text').data()
assert len(code)==16
entry, resume, skip_log, filter_at, exit_stock = 0x1b9d78, 0x1b9d7c, 0x1b9db4, 0x1b9db8, 0x1bad5c
assert len({a >> 12 for a in (entry,resume,skip_log,filter_at,filter_at+len(code)+3)})==1
add(entry,branch(entry,filter_at),'f0412de9')
add(skip_log,branch(skip_log,exit_stock),'a83f9fe5')
add(filter_at,code+branch(filter_at+len(code),resume),'030093e810008de5b411cde116008de20010a0e3')

candidate=bytearray(stock)
for address, _, new in patches:
    offset=to_offset(address)
    candidate[offset:offset+len(new)]=new
assert candidate[to_offset(0x32137c):to_offset(0x32137c)+4].hex()=='f04f2de9'
assert candidate[to_offset(0x1b901c):to_offset(0x1b901c)+4].hex()=='f0402de9'
cpu=machine(ELFFile(io.BytesIO(candidate)))
forward=[]
cpu.mem_write(resume,bytes.fromhex('f081bde8'))
cpu.hook_add(UC_HOOK_CODE,lambda *_: forward.append(True),begin=resume,end=resume)
cpu.mem_protect(0x8000,0x441000-0x8000,UC_PROT_READ|UC_PROT_EXEC)
for kind, message, expected in ((0xc,0x62,False),(0xc,0x61,True),(0xd,0x62,True),(0x16,0,True)):
    n=len(forward)
    run(cpu,entry,kind,message,0)
    assert len(forward)==n+expected
print('PASS: stock menu entries, same-page filter, and selective popup forwarding',flush=True)
