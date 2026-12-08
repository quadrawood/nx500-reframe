"""Build, read back, and package the three-feature NX500 SD update."""
import ctypes
import hashlib
import io
import mmap
import os
import shutil
import struct
import subprocess
import sys
import zipfile
import zlib

from build_menu_bootstrap import DSO, HERE, PREVIEW, STOCK, WORK, ELFFile, build as compile_app

ROOT = WORK.parent
sys.path[:0] = [str(WORK), str(ROOT)]
from audit_nx500_snapshot import map_slots, read_page
from nx500_rootfs import Volume
from slp_tool import build, crc_jamcrc, parse
import lzokay

FACTORY = WORK / 'factory-1.12'
BASELINE = ROOT / 'outputs/NX500_1.13_zh-CN/nx500.bin'
ROOTFS = HERE / 'rootfs.NX500_123.img'
IMAGE = HERE / 'nx500_123.bin'
PACKAGE = ROOT / 'outputs/NX500_1.23_半按恢复静音_SD刷机包.zip'
APP_NAME = '/usr/apps/com.samsung.di-camera-app/bin/di-camera-app'
DSO_NAME = '/usr/lib/libnx500_native_features.so'
PAGE = 4096


def digest_file(path):
    digest = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024*1024), b''):
            digest.update(block)
    return digest.hexdigest()


def install(stock_app, app, aliased_dso):
    before = FACTORY / 'rootfs_zh_CN_offline.img'
    shutil.copyfile(before, ROOTFS)
    with ROOTFS.open('r+b') as stream:
        volume = Volume(stream)
        inode = volume.inode_at(APP_NAME)
        assert inode.i_no == 13377 and inode.i_size == len(app)
        blocksize = volume.block_size
        for offset in range(0, len(app), blocksize):
            chunk = app[offset:offset+blocksize]
            if chunk == stock_app[offset:offset+blocksize]:
                continue
            logical = offset // blocksize
            extent, = [item for item in inode.extents if logical in item.blocks]
            assert extent.is_initialized
            physical = extent.ee_start + logical - extent.ee_block
            stream.seek(physical*blocksize)
            original = stream.read(len(chunk))
            # Every replaced page must start from the expected stock bytes.
            assert original == stock_app[offset:offset+len(chunk)]
            stream.seek(physical*blocksize)
            stream.write(chunk)
    commands = HERE / 'install_menu.debugfs'
    filename = DSO_NAME.rsplit('/', 1)[1]
    commands.write_text(
        f'cd /usr/lib\n'
        f'write {DSO.relative_to(ROOT).as_posix()} {filename}\n'
        f'set_inode_field {filename} mode 0100755\n'
        f'ea_set {filename} security.SMACK64 _\n'
        f'ea_set {filename} security.SMACK64EXEC _\n',
        encoding='ascii',
    )
    programs = WORK / 'cygwin-tools'
    relative = ROOTFS.relative_to(ROOT).as_posix()
    subprocess.run([str(programs / 'debugfs.exe'), '-w', '-f',
                    commands.relative_to(ROOT).as_posix(), relative], cwd=ROOT, check=True)
    subprocess.run([str(programs / 'e2fsck.exe'), '-fn', relative], cwd=ROOT, check=True)
    expected = bytearray(app)
    source = ELFFile(io.BytesIO(stock_app))
    rx, = [s for s in source.iter_segments() if s['p_type']=='PT_LOAD' and s['p_flags']==5]
    chinese = 0x31feec-rx['p_vaddr']+rx['p_offset']
    assert expected[chinese:chinese+4].hex() == '1300001a'
    expected[chinese:chinese+4] = bytes.fromhex('130000ea')
    with ROOTFS.open('rb') as stream:
        volume = Volume(stream)
        for path, data in ((APP_NAME, expected), (DSO_NAME, aliased_dso)):
            inode = volume.inode_at(path)
            with inode.open() as opened:
                assert inode.i_size == len(data) and opened.read(len(data)) == data
        with volume.inode_at('/usr/bin/st').open() as member:
            assert member.read() == (FACTORY/'files/st').read_bytes()


def snapshot_changes(stock_app, app):
    rx, = [s for s in ELFFile(io.BytesIO(stock_app)).iter_segments()
           if s['p_type']=='PT_LOAD' and s['p_flags']==5]
    patches = {}
    with (FACTORY / 'stock-img9.raw').open('rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as image:
        assert image[4076:4096] == b'SWAPSPACE2S1SUSPEND\0'
        first, flags = struct.unpack_from('<QI', image, 0xfe0)
        assert flags == 2
        slots = map_slots(image, first)
        saved, pages, length = struct.unpack_from('<3I', read_page(image, slots[0]), 404)
        assert saved == 16284 and pages == len(slots) and length == pages*PAGE
        for offset in range(0, len(app), PAGE):
            before, after = stock_app[offset:offset+PAGE], app[offset:offset+PAGE]
            if before == after:
                continue
            va = rx['p_vaddr'] + offset - rx['p_offset']
            assert len(before) == PAGE and va+PAGE <= rx['p_vaddr']+rx['p_filesz']
            matches = [slot for slot in slots[pages-saved:] if before == read_page(image, slot)]
            assert len(matches) <= 1, (hex(va), matches)
            if matches:
                patches[matches[0]*PAGE] = after
                print(f'Snapshot {va:#x} paired with slot {matches[0]:#x}', flush=True)
            else:
                print(f'Snapshot {va:#x}: no exact original page found', flush=True)
    return patches


def repack_lzop(payload, original, replacement=None, patches=None):
    library = ctypes.CDLL(os.environ.get('NX500_LZO_LIBRARY', 'lzo2.dll'))
    encode = library.lzo1x_1_15_compress
    encode.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                       ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p]
    old, new = io.BytesIO(payload), io.BytesIO()
    prefix = old.read(34)
    tail = old.read(prefix[-1]+4)
    assert prefix[:9] == b'\x89LZO\0\r\n\x1a\n' and prefix[15:21] == b'\x02\x01\x03\0\0\r'
    assert zlib.adler32(prefix[9:]+tail[:-4]) == struct.unpack('>I', tail[-4:])[0]
    new.write(prefix+tail)
    scratch = ctypes.create_string_buffer(1024*1024)
    changes = set()
    with original.open('rb') as original_file, (replacement or original).open('rb') as replacement_file:
        while True:
            size_bytes = old.read(4)
            size, = struct.unpack('>I', size_bytes)
            if not size:
                new.write(size_bytes)
                assert not old.read(1) and not original_file.read(1) and not replacement_file.read(1)
                break
            header = old.read(8)
            encoded_length, checksum = struct.unpack('>II', header)
            block = old.read(encoded_length)
            offset = original_file.tell()
            before, after = original_file.read(size), replacement_file.read(size)
            assert len(before) == len(after) == size
            for addr, data in (patches or {}).items():
                start, end = max(offset, addr), min(offset+size, addr+len(data))
                if start < end:
                    after = after[:start-offset] + data[start-addr:end-addr] + after[end-offset:]
                    changes.add(addr)
            if before != after:
                assert (block if encoded_length == size else lzokay.decompress(block, size)) == before
                assert zlib.adler32(before) == checksum
                buffer = ctypes.create_string_buffer(2*size)
                count = ctypes.c_size_t(len(buffer))
                assert encode(after, size, buffer, ctypes.byref(count), scratch) == 0
                block = buffer.raw[:count.value] if count.value < size else after
                assert (block if len(block) == size else lzokay.decompress(block, size)) == after
                header = struct.pack('>II', len(block), zlib.adler32(after))
            new.write(size_bytes+header+block)
    assert changes == set(patches or {})
    return new.getvalue()


def package_sd(image_hash, app):
    addresses = {
        0x32137c: 'MENU_entry', 0x3216f8: 'MENU_loader', 0x321a1c: 'MENU_return',
        0x1b901c: 'settings_event', 0x1b95c0: 'settings_return',
        0x1ff988: 'settings_value', 0x1ffb70: 'live_choices', 0x1ffc50: 'default_choices',
        0x1b9d78: 'lens_popup', 0x1b9e7c: 'popup_display', 0x1b9e40: 'popup_logging',
        0x26c210: 'camera_key_dispatch', 0x26c2e4: 'camera_key_return', 0x3218cc: 'load_saved_shutter',
        0x3207fc: 'short_movie_menu', 0x32095c: 'short_movie_menu_return',
        0x1d9954: 'video_bitrate', 0x27ae8c: 'video_quality', 0x27c160: 'video_quality_return',
        0x0f5cd4: 'stock_photo_check', 0x0e5128: 'stock_movie_check',
        0x224e80: 'stock_movie_callback',
    }
    points = ''.join(f'{a:08x} {app[a-0x8000:a-0x8000+16].hex()} {name}\n'
                     for a, name in addresses.items())
    guide = f"""Samsung NX500 1.23 半按恢复静音 SD 刷机包

基于 NX500 原厂 1.12，保留已验证的简体中文入口。打包版本 1.23，机身信息页可能仍显示原厂版本。
三个功能都在原厂 MENU 里，不需要在 SD 卡安装常驻 Mod。

• 设置 → 静音快门。菜单显示保存的开关。开机后第一次半按快门时，在后台将保存的开启状态应用到拍摄模块，无需先打开 MENU。进入自动对焦或对焦成功不是触发条件。
• 设置 → 无镜头释放。保留已实机通过的 1.21 实现。
• 短片尺寸 → 2560 × 1440（2.5K）。保留 1.22 实测通过的实现，位于列表末项。PAL 25p、NTSC 30p。
• 2.5K 的影片画质「普通／高画质／专业」分别请求 12／24／30 Mbps。成片实际码率以录像文件为准。

本包完成离线 ARM 回放、应用与文件系统回读及固件段校验。首次实机刷写仍属测试。

1. 先准备独立的原厂 1.12 FAT32 恢复卡。使用充满电的电池。
2. 将本包的 nx500.bin 单独放到测试 FAT32 卡根目录，从机身设置启动机身固件更新。等到更新明确完成再断电或拔卡。
3. 第一次打开 MENU 或按快门之前，把测试卡根目录的 nx500.bin 移走，将「首刷诊断」中的四个文件复制到根目录。分别采集正常开机与冷启动，卡上的 NX500_123_BOOT.txt 会追加记录。用 bootmode 与内核日志确认两种启动方式，核对两份记录都有 NX500_123_CODE_PASS。
4. 通过后，打开静音快门，等菜单确认开启，再关机开机。不打开菜单，第一次半按快门保持约 1 秒再全按，核对是否静音。直接一按到底可能赶在恢复任务完成之前。诊断日志里的 saved_silent 应显示 on。菜单卡死、黑屏或自检失败时用独立原厂卡恢复，见《原厂恢复.md》。

nx500.bin SHA-256
{image_hash}
"""
    probe = WORK/'nx500-sd-boot-probe-v2'
    temporary = PACKAGE.with_suffix('.partial')
    with zipfile.ZipFile(temporary, 'w', zipfile.ZIP_DEFLATED, compresslevel=2) as archive:
        archive.write(IMAGE, 'nx500.bin')
        archive.writestr('刷机说明.txt', guide.encode('utf-8-sig'))
        archive.writestr('SHA256SUMS.txt', f'{image_hash}  nx500.bin\n')
        archive.write(ROOT/'outputs/recovery/NX500_Recovery.md', '原厂恢复.md')
        archive.write(probe/'info.tg', '首刷诊断/info.tg')
        archive.write(probe/'nx_cs.adj', '首刷诊断/nx_cs.adj')
        archive.writestr('首刷诊断/autoexec.sh', (HERE/'release_probe.sh').read_text().encode('ascii'))
        archive.writestr('首刷诊断/nx500_123_points.tsv', points)
    with zipfile.ZipFile(temporary) as archive, archive.open('nx500.bin') as member:
        digest = hashlib.sha256()
        for block in iter(lambda: member.read(1024*1024), b''):
            digest.update(block)
        assert digest.hexdigest() == image_hash
        for name in archive.namelist()[1:]:
            assert archive.read(name)
    temporary.replace(PACKAGE)
    print(f'Published {PACKAGE} ({PACKAGE.stat().st_size} bytes)')


if __name__ == '__main__':
    compile_app()
    subprocess.run([sys.executable, str(HERE / 'test_menu_bootstrap.py')], cwd=ROOT, check=True)
    subprocess.run([sys.executable, str(ROOT / 'verify_nx500_fast_start.py')], cwd=ROOT, check=True)
    original, updated = STOCK.read_bytes(), PREVIEW.read_bytes()
    install(original, updated, DSO.read_bytes())
    assert digest_file(BASELINE) == '0ba4502e4a44a13f0b3f920980391ea639fe60d24b8c8024aa0fd565e9ddc578'
    metadata, stock_parts = parse(BASELINE, verbose=False)
    changes = snapshot_changes(original, updated)
    parts = list(stock_parts)
    parts[6] = dict(parts[6], data=repack_lzop(parts[6]['data'],
                                             FACTORY/'rootfs_zh_CN_offline.img', ROOTFS))
    if changes:
        parts[9] = dict(parts[9], data=repack_lzop(parts[9]['data'],
                                                 FACTORY/'stock-img9.raw', patches=changes))
    metadata['version'] = '1.23'
    _, warnings = build(metadata, parts, IMAGE, write=True)
    assert not warnings
    verified_metadata, verified = parse(IMAGE, verbose=False)
    assert verified_metadata == metadata and len(verified) == 10
    assert [i for i, part in enumerate(verified) if part['data'] != stock_parts[i]['data']] == ([6,9] if changes else [6])
    assert all(a['data'] == b['data'] and crc_jamcrc(b['data']) == b['crc32'] for a,b in zip(parts,verified))
    checksum = digest_file(IMAGE)
    print(f'SLP 1.23, {IMAGE.stat().st_size} bytes, SHA-256 {checksum}', flush=True)
    package_sd(checksum, updated)
