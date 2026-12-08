"""Build the NX500 1.24 candidate from the verified 1.22 release."""
import hashlib
import io
import mmap
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
ROOT = WORK.parent
sys.path[:0] = [str(ROOT), str(WORK), str(WORK / 'native-tools'), str(WORK / 'nx500-integrated')]

from audit_nx500_snapshot import FACTORY, PAGE, map_slots, read_page
from stage_menu_image import APP_NAME, ELFFile, Volume, digest_file, repack_lzop
from slp_tool import build, crc_jamcrc, parse
import lzokay
import zlib

BASELINE = WORK / 'nx500-integrated/nx500_122.bin'
BASELINE_ROOT = WORK / 'nx500-integrated/rootfs.NX500_122.img'
EXPECTED_122 = '9bcea7c5f9393ca6bb0bd3f6b8261041a1028f53606b294baeb5959f7750ccfa'
ARCHIVE = ROOT / 'outputs/NX500_代码归档_2026-12-02.zip'
IMAGE = HERE / 'nx500_124.bin'
PACKAGE = ROOT / 'outputs/NX500_1.24_快启菜单修复_SD刷机测试包.zip'
ENTRY = 0x2ad878
ENTRY_PAGE = ENTRY & -PAGE
PROBE = {
    ENTRY: 'resume_menu_hook', 0x2ad950: 'resume_menu_return',
    0x32137c: 'set_menu_list', 0x3214d8: 'native_loader', 0x321504: 'native_loader_branch',
    0x31f3cc: 'stock_widget_delete', 0x3207fc: 'movie_size',
    0x1b9024: 'menu_commit', 0x1b9d7c: 'lens_notice', 0x1ff988: 'menu_value',
    0x1d9954: 'video_bitrate', 0x27ae8c: 'video_quality', 0x281c0c: 'silent_restore',
}


def make_application():
    with zipfile.ZipFile(ARCHIVE) as archive:
        original = archive.read('baseline/1.22/rootfs/di-camera-app')
    stock = (FACTORY/'files/di-camera-app').read_bytes()
    rx, = [s for s in ELFFile(io.BytesIO(original)).iter_segments()
           if s['p_type']=='PT_LOAD' and s['p_flags']==5]
    assert rx['p_offset']==0 and rx['p_vaddr']==0x8000
    offset = ENTRY_PAGE - rx['p_vaddr']
    assert offset + PAGE <= rx['p_filesz']
    assert original[offset:offset+PAGE] == stock[offset:offset+PAGE]
    words = {0x3214d8: 0xe30c3ff4, 0x321504: 0xea00007b, 0x321384: 0xeb000053}
    assert all(struct.unpack_from('<I', original, va-0x8000)[0]==word for va,word in words.items())
    module = HERE/'resume_menu.elf'
    subprocess.run([
        str(WORK/'native-tools/ziglang/zig.exe'), 'cc', '-target', 'arm-linux-gnueabi',
        '-mcpu=cortex_a9', '-marm', '-nostdlib', '-static',
        f'-Wl,-T,{(HERE/"resume_menu.ld").as_posix()}', '-Wl,-e,nx500_resume_menu', '-o', str(module),
        str(HERE/'resume_menu.S'),
    ], check=True)
    patch = ELFFile(io.BytesIO(module.read_bytes())).get_section_by_name('.resume_menu')
    assert patch['sh_addr']==ENTRY and 0 < patch['sh_size'] <= 0xd8
    start = ENTRY - rx['p_vaddr']
    updated = original[:start] + patch.data() + original[start+patch['sh_size']:]
    assert len(updated)==len(original)
    (HERE/'di-camera-app.124').write_bytes(updated)
    return original, updated


def unpack_lzop(payload, out):
    f = io.BytesIO(payload)
    head = f.read(34)
    assert head.startswith(b'\x89LZO\0\r\n\x1a\n')
    checksum = zlib.adler32(head[9:] + f.read(head[-1]))
    assert struct.unpack('>I', f.read(4))[0] == checksum
    while True:
        size, = struct.unpack('>I', f.read(4))
        if size == 0:
            assert not f.read(1)
            return
        packed, checksum = struct.unpack('>II', f.read(8))
        assert 0 < packed <= size <= 64*1024*1024
        data = f.read(packed)
        block = data if packed == size else lzokay.decompress(data, size)
        assert len(block)==size and zlib.adler32(block)==checksum
        out.write(block)


def snapshot_patch(base, original, updated):
    offset = ENTRY_PAGE-0x8000
    before, after = original[offset:offset+PAGE], updated[offset:offset+PAGE]
    with (FACTORY/'stock-img9.raw').open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as stock:
        assert base[4076:4096]==stock[4076:4096]==b'SWAPSPACE2S1SUSPEND\0'
        first, flags = struct.unpack_from('<QI',base,0xfe0)
        assert flags==2 and base[:PAGE]==stock[:PAGE]
        slots = map_slots(base, first)
        assert slots==map_slots(stock,first)
        saved,pages,size = struct.unpack_from('<3I',read_page(base,slots[0]),404)
        assert saved==16284 and pages==len(slots) and size==PAGE*pages
        assert all(read_page(base,s)==read_page(stock,s) for s in slots[:pages-saved])
        matches = [s for s in slots[-saved:] if read_page(stock,s)==before]
        assert matches==[0x1186] and read_page(base,matches[0])==before
        stock_app = (FACTORY/'files/di-camera-app').read_bytes()
        for va in (0x1b9000,0x1d9000,0x1ff000,0x27a000,0x281000):
            address = va-0x8000
            old = stock_app[address:address+PAGE]
            pair, = [s for s in slots[-saved:] if read_page(stock,s)==old]
            assert read_page(base,pair)==original[address:address+PAGE], hex(va)
    return {matches[0]*PAGE: after}


def patch_rootfs(original, updated, path):
    shutil.copyfile(BASELINE_ROOT, path)
    addr = ENTRY_PAGE-0x8000
    with path.open('r+b') as f:
        volume = Volume(f)
        inode = volume.inode_at(APP_NAME)
        assert inode.i_size==len(original) and volume.block_size==PAGE
        logical = addr//PAGE
        extent, = [item for item in inode.extents if logical in item.blocks]
        assert extent.is_initialized
        disk = (extent.ee_start + logical - extent.ee_block)*PAGE
        f.seek(disk)
        assert f.read(PAGE)==original[addr:addr+PAGE]
        f.seek(disk)
        f.write(updated[addr:addr+PAGE])
    subprocess.run([str(WORK/'cygwin-tools/e2fsck.exe'),'-fn',str(path)],check=True)
    with path.open('rb') as f, zipfile.ZipFile(ARCHIVE) as z:
        volume = Volume(f)
        with volume.inode_at(APP_NAME).open() as app:
            assert app.read()==updated
        with volume.inode_at('/usr/lib/libnx500_native_features.so').open() as library:
            assert library.read()==z.read('baseline/1.22/rootfs/libnx500_native_features.so')


def package(updated, image_hash):
    points = ''.join(f'{a:08x} {updated[a-0x8000:a-0x8000+12].hex()} {name}\n'
                     for a,name in PROBE.items())
    probe = (WORK/'nx500-integrated/release_probe.sh').read_text().replace('123','124')
    find = '        grep -E \'di-camera-app|libdl\' "$proc/maps"'
    assert find in probe
    probe = probe.replace(find, find.replace('libdl','libdl|libnx500_native_features')+"""
        printf 'settings_count_and_row_pointer: '
        dd if="$proc/mem" bs=4 skip="$((0x47cff0 / 4))" count=2 2>/dev/null | od -An -tx4""")
    with zipfile.ZipFile(PACKAGE,'w',zipfile.ZIP_DEFLATED,compresslevel=2) as z:
        z.write(IMAGE,'nx500.bin')
        z.writestr('SHA256SUMS.txt',f'{image_hash}  nx500.bin\n')
        z.write(HERE/'brush_guide.txt','刷机说明.txt')
        z.write(ROOT/'outputs/recovery/NX500_Recovery.md','原厂恢复.md')
        for name in ('info.tg','nx_cs.adj'):
            z.write(WORK/'nx500-sd-boot-probe-v2'/name,f'首刷诊断/{name}')
        z.writestr('首刷诊断/autoexec.sh',probe)
        z.writestr('首刷诊断/nx500_124_points.tsv',points)
    with zipfile.ZipFile(PACKAGE) as z, z.open('nx500.bin') as member:
        digest = hashlib.sha256()
        for block in iter(lambda:member.read(1024*1024),b''):
            digest.update(block)
        assert digest.hexdigest()==image_hash


def main():
    assert digest_file(BASELINE)==EXPECTED_122
    original, updated = make_application()
    for test in (ROOT/'verify_nx500_fast_start.py', HERE/'test_resume_menu.py'):
        subprocess.run([sys.executable,str(test)],cwd=ROOT,check=True)
    metadata, parts = parse(BASELINE,verbose=False)
    assert metadata['version']=='1.22' and len(parts)==10
    snapshot = HERE/'img9.122.raw'
    with snapshot.open('wb') as f:
        unpack_lzop(parts[9]['data'], f)
    with snapshot.open('rb') as f, mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as mm:
        patches = snapshot_patch(mm,original,updated)
    path = HERE/'rootfs.124.img'
    patch_rootfs(original,updated,path)
    new = list(parts)
    new[6] = dict(parts[6], data=repack_lzop(parts[6]['data'],BASELINE_ROOT,path))
    new[9] = dict(parts[9], data=repack_lzop(parts[9]['data'],snapshot,patches=patches))
    with io.BytesIO() as f:
        unpack_lzop(new[9]['data'],f)
        with snapshot.open('rb') as baseline:
            for off in range(0,f.tell(),PAGE):
                page = baseline.read(PAGE)
                assert f.getbuffer()[off:off+PAGE]==patches.get(off,page)
            assert not baseline.read(1)
    metadata['version']='1.24'
    _, warnings = build(metadata,new,IMAGE,write=True)
    assert not warnings
    meta, verification = parse(IMAGE,verbose=False)
    assert meta==metadata and len(verification)==10
    assert [i for i,p in enumerate(verification) if p['data']!=parts[i]['data']]==[6,9]
    assert all(p['data']==n['data'] and crc_jamcrc(p['data'])==p['crc32']
               for p,n in zip(verification,new))
    sha = digest_file(IMAGE)
    print('NX500 1.24',IMAGE.stat().st_size,sha,flush=True)
    package(updated,sha)


if __name__=='__main__':
    main()
