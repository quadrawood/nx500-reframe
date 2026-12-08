import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'native-tools'))
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP


stock = Path('work/factory-1.12/files/di-camera-app').read_bytes()
elf = ELFFile(io.BytesIO(stock))
symbols = {s.name: s['st_value'] for s in elf.get_section_by_name('.dynsym').iter_symbols() if s.name}


def machine(image=elf):
    cpu = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    cpu.mem_map(0x8000, 0x9f8000)
    for segment in image.iter_segments():
        if segment['p_type'] == 'PT_LOAD':
            cpu.mem_write(segment['p_vaddr'], segment.data())
    return cpu


def run(cpu, addr, *args, count=100000):
    for reg, val in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2), args):
        cpu.reg_write(reg, val)
    cpu.reg_write(UC_ARM_REG_SP, 0x9f8000)
    cpu.reg_write(UC_ARM_REG_LR, 0x9f0000)
    cpu.emu_start(addr, 0x9f0000, count=count)
    assert cpu.reg_read(UC_ARM_REG_PC) == 0x9f0000
    return cpu.reg_read(UC_ARM_REG_R0)


def bind(cpu, address, fn):
    cpu.mem_write(address, b'\x1e\xff\x2f\xe1')
    cpu.hook_add(UC_HOOK_CODE, lambda c, a, s, u: fn(c), begin=address, end=address)


def inited(image=elf):
    cpu = machine(image)

    def memset(c):
        dest = c.reg_read(UC_ARM_REG_R0)
        value, length = (c.reg_read(reg) for reg in (UC_ARM_REG_R1, UC_ARM_REG_R2))
        c.mem_write(dest, bytes([value & 255]) * length)

    def memcpy(c):
        dest = c.reg_read(UC_ARM_REG_R0)
        source, length = (c.reg_read(reg) for reg in (UC_ARM_REG_R1, UC_ARM_REG_R2))
        c.mem_write(dest, bytes(c.mem_read(source, length)))

    bind(cpu, symbols['memset'], memset)
    bind(cpu, symbols['memcpy'], memcpy)
    for name in ('_ZNSt8ios_base4InitC1Ev', '__aeabi_atexit'):
        bind(cpu, symbols[name], lambda c: c.reg_write(UC_ARM_REG_R0, 0))
    run(cpu, 0x325a84)
    return cpu


def label(cpu, addr):
    if not 0x360000 <= addr < 0x435000:
        return hex(addr)
    return bytes(cpu.mem_read(addr, 96)).split(b'\0')[0].decode('ascii', 'replace')


def row(cpu, addr):
    return struct.unpack('<9I', cpu.mem_read(addr, 36))


if __name__ == '__main__':
    cpu = inited()
    for table in (0x5396b8, 0x53b3b0, 0x53ba28, 0x53c448):
        print(hex(table))
        for index in range(24 if table == 0x53c448 else 12):
            entry = table + index * 36
            x = row(cpu, entry)
            print(hex(entry), label(cpu, x[0]), [hex(v) for v in x[1:5]])
