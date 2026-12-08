import ctypes
import hashlib
import io
import os
import struct
import sys
import zlib
from pathlib import Path

from nx500_rootfs import Volume
import lzokay
from capstone import CS_ARCH_ARM, CS_MODE_ARM, Cs
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_ARM
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_SP


root = Path('work/factory-1.12')
app_file = root / 'files/di-camera-app'
app_path = '/usr/apps/com.samsung.di-camera-app/bin/di-camera-app'
arm_branch = 0x31feec
stock = app_file.read_bytes()
assert hashlib.md5(stock).hexdigest() == 'ae44293e969101d1cf0a93cbe9b99f75'
obj = ELFFile(io.BytesIO(Path('work/NX500_zh_CN_visibility.o').read_bytes()))
code = obj.get_section_by_name('.text').data()
assert len(code) == 4 and obj.get_section_by_name('.rel.text') is None
elf = ELFFile(io.BytesIO(stock))
text = elf.get_section_by_name('.text')
offset = arm_branch - text['sh_addr'] + text['sh_offset']
original_code = stock[offset:offset + 4]
arm = Cs(CS_ARCH_ARM, CS_MODE_ARM)
assert [(i.mnemonic, i.op_str) for i in arm.disasm(original_code, arm_branch)] == [('bne', '#0x31ff40')]
assert [(i.mnemonic, i.op_str) for i in arm.disasm(code, arm_branch)] == [('b', '#0x31ff40')]


def emulate(patch):
    machine = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    machine.mem_map(0x8000, 0x8f8000)
    for section in elf.iter_segments():
        if section['p_type'] == 'PT_LOAD':
            machine.mem_write(section['p_vaddr'], section.data())
    machine.mem_write(arm_branch, patch)
    country_get = 0x1f31a4
    machine.mem_write(country_get, b'\x1e\xff\x2f\xe1')  # bx lr

    def supply_market(cpu, address, size, state):
        assert cpu.reg_read(UC_ARM_REG_R0) == 0x45
        cpu.mem_write(cpu.reg_read(UC_ARM_REG_R1), struct.pack('<H', state[0]))
        cpu.reg_write(UC_ARM_REG_R0, 0)

    market = [0]
    machine.hook_add(UC_HOOK_CODE, supply_market, market, country_get, country_get)
    for country in (*range(256), 0xffff):
        market[0] = country
        for language in range(39):
            machine.reg_write(UC_ARM_REG_R0, language)
            machine.reg_write(UC_ARM_REG_SP, 0x8f8000)
            machine.reg_write(UC_ARM_REG_LR, 0x8f0000)
            machine.emu_start(0x31fec4, 0x8f0000, count=60)
            yield (country, language, machine.reg_read(UC_ARM_REG_R0))


changes = 0
for before, after in zip(emulate(original_code), emulate(code)):
    country, language, value = before
    assert after == (country, language, 1 if language == 6 else value)
    changes += before != after
assert changes > 0
print(f'ARM visibility check passed: {changes} simplified-Chinese country cases enabled')

selector = Uc(UC_ARCH_ARM, UC_MODE_ARM)
selector.mem_map(0x8000, 0x8f8000)
for section in elf.iter_segments():
    if section['p_type'] == 'PT_LOAD':
        selector.mem_write(section['p_vaddr'], section.data())
for language, locale in ((6, b'zh_CN.UTF-8'), (7, b'zh_TW.UTF-8')):
    selector.reg_write(UC_ARM_REG_R0, language)
    selector.reg_write(UC_ARM_REG_SP, 0x8f8000)
    selector.emu_start(0x2ff168, 0xae2e4, count=400)
    pointer = selector.reg_read(UC_ARM_REG_R1)
    assert selector.reg_read(UC_ARM_REG_R0) == 5
    assert selector.mem_read(pointer, len(locale) + 1) == locale + b'\0'
print('Stock selector reaches setlocale with zh_CN and zh_TW')

with (root / 'rootfs.img').open('rb') as image:
    volume = Volume(image)
    inode = volume.inode_at(app_path)
    block, within = divmod(offset, volume.block_size)
    extent, = [candidate for candidate in inode.extents if block in candidate.blocks]
    assert extent.is_initialized and within + 4 <= volume.block_size
    absolute = (extent.ee_start + block - extent.ee_block) * volume.block_size + within
    image.seek(absolute)
    assert image.read(4) == original_code

original = root / 'segments/part06_280505658.bin'
new = root / 'part06_zh_CN_offline.lzop'
lzo = ctypes.CDLL(os.environ.get('NX500_LZO_LIBRARY', 'lzo2.dll'))
compress_1x_15 = lzo.lzo1x_1_15_compress
compress_1x_15.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                          ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p]
compress_1x_15.restype = ctypes.c_int


def compress_stock_method(data):
    compressed = ctypes.create_string_buffer(2 * len(data))
    data_size = ctypes.c_size_t(len(compressed))
    scratch = ctypes.create_string_buffer(1024 * 1024)
    assert compress_1x_15(data, len(data), compressed, ctypes.byref(data_size), scratch) == 0
    return compressed.raw[:data_size.value]


with original.open('rb') as source, new.open('wb') as destination:
    prefix = source.read(34)
    assert prefix[:9] == b'\x89LZO\0\r\n\x1a\n' and prefix[15:21] == b'\x02\x01\x03\x00\x00\x0d'
    destination.write(prefix + source.read(prefix[-1] + 4))
    raw_offset = 0
    changed_blocks = 0
    while True:
        size_data = source.read(4)
        size, = struct.unpack('>I', size_data)
        if not size:
            destination.write(size_data)
            assert not source.read(1)
            break
        metadata = source.read(8)
        packed, checksum = struct.unpack('>II', metadata)
        payload = source.read(packed)
        assert len(payload) == packed
        if raw_offset <= absolute < raw_offset + size:
            block_data = payload if packed == size else lzokay.decompress(payload, size)
            index = absolute - raw_offset
            assert zlib.adler32(block_data) == checksum and block_data[index:index + 4] == original_code
            assert packed < size and compress_stock_method(block_data) == payload
            modified = block_data[:index] + code + block_data[index + 4:]
            payload = compress_stock_method(modified)
            if len(payload) >= size:
                payload = modified
            else:
                assert lzokay.decompress(payload, size) == modified
            metadata = struct.pack('>II', len(payload), zlib.adler32(modified))
            changed_blocks += 1
        destination.write(size_data + metadata + payload)
        raw_offset += size
    assert changed_blocks == 1 and raw_offset == (root / 'rootfs.img').stat().st_size
print(f'Patched only LZO block at ext4 byte {absolute:#x}; packed size change {new.stat().st_size - original.stat().st_size:+d}')

from slp_tool import build, parse, verify

meta, parts = parse(root / 'NX500.bin', verbose=False)
reference, warnings = build(meta, parts, None)
assert not warnings and hashlib.sha256(reference).hexdigest() == hashlib.sha256((root / 'NX500.bin').read_bytes()).hexdigest()
del reference
changed = list(parts)
replacement = new.read_bytes()
changed[6] = dict(parts[6], data=replacement)
output = root / 'NX500_1.12_zh_CN_OFFLINE_ONLY.slp'
_, warnings = build(meta, changed, output, write=True)
assert not warnings and verify(output, meta, parts, 6, replacement)
print(f'Offline SLP package verified: {output}')
