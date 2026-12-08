"""Create and read back the 1.26 gallery and menu recovery SD update."""
import hashlib
import io
import shutil
import struct
import subprocess
import sys
import zipfile

from build_app import HERE, ROOT, WORK, RESUME, ELFFile

sys.path[:0]=[str(ROOT),str(WORK),str(RESUME),str(WORK/'nx500-integrated')]
from audit_nx500_snapshot import PAGE, map_slots, read_page
from build_resume_menu import unpack_lzop
from stage_menu_image import APP_NAME, Volume, digest_file, repack_lzop
from slp_tool import build, crc_jamcrc, parse


BASE_HASH='5579a7b6d59632f206998fe24ac9a9298c2a26864d878feb05a895313278bbda'
BASE=RESUME/'nx500_124.bin'
OFFLINE=ROOT/'outputs/NX500_1.27_CN_5GHz主副信道兼容_SD刷机测试包.zip'
ARCHIVE=ROOT/'outputs/NX500_代码归档_2026-12-02.zip'
LIB='/usr/lib/libnx500_native_features.so'
LEGACY='/usr/lib/libnx500_124_native.so'
GALLERY='/usr/lib/nx500-gallery'


def read_member(volume,name):
    with volume.inode_at(name).open() as stream:
        return stream.read()


def changed_pages(before,after):
    assert len(before)==len(after)
    original,new=(ELFFile(io.BytesIO(data)) for data in (before,after))
    table=lambda elf:[dict(p.header) for p in elf.iter_segments()]
    assert table(original)==table(new)
    code=original.get_section_by_name('.text')
    updated={}
    for i,(a,b) in enumerate(zip(before,after)):
        if a!=b:
            assert code['sh_offset']<=i<code['sh_offset']+code['sh_size']
            start=i&-PAGE
            updated[start]=after[start:start+PAGE]
    assert {i+0x8000 for i in updated}=={0x12b000,0x1b9000,0x1ff000,0x2ad000,0x320000}
    return updated


def prepare_snapshot(raw,baseline,pages):
    assert raw[4076:4096]==b'SWAPSPACE2S1SUSPEND\0'
    first,flags=struct.unpack_from('<QI',raw,0xfe0)
    assert flags==2
    slots=map_slots(raw,first)
    saved,length,total=struct.unpack_from('<3I',read_page(raw,slots[0]),404)
    assert saved==16284 and length==len(slots) and total==length*PAGE
    lookup={hashlib.sha256(baseline[addr:addr+PAGE]).digest():addr for addr in pages}
    found={}
    for slot in slots[-saved:]:
        restored=read_page(raw,slot)
        address=lookup.get(hashlib.sha256(restored).digest())
        if address is not None:
            assert address not in found and restored==baseline[address:address+PAGE]
            found[address]=slot
    # This stock movie-renderer page was never stored in the OEM snapshot.
    # It is loaded from rootfs. The wrapper rejects incompatible page mixes.
    absent=set(pages)-set(found)
    assert {0x320000-0x8000}<=absent<={0x320000-0x8000,0x12b000-0x8000},[hex(a+0x8000) for a in absent]
    for address in sorted(absent):
        print(f'Snapshot VA {address+0x8000:#x} absent; file-backed rootfs only',flush=True)
    for address,slot in found.items():
        print(f'Snapshot VA {address+0x8000:#x} -> slot {slot:#x}',flush=True)
    return {slot*PAGE:pages[address] for address,slot in found.items()}


def install_rootfs(original,target,baseline,pages):
    shutil.copyfile(original,target)
    with target.open('r+b') as stream:
        volume=Volume(stream)
        inode=volume.inode_at(APP_NAME)
        assert volume.block_size==PAGE and inode.i_size==len(baseline)
        for offset,replacement in pages.items():
            logical=offset//PAGE
            extent,=[entry for entry in inode.extents if logical in entry.blocks]
            assert extent.is_initialized
            physical=(extent.ee_start+logical-extent.ee_block)*PAGE
            stream.seek(physical)
            assert stream.read(PAGE)==baseline[offset:offset+PAGE]
            stream.seek(physical)
            stream.write(replacement)
        legacy=read_member(volume,LIB)
    with zipfile.ZipFile(ARCHIVE) as archive:
        assert legacy==archive.read('baseline/1.22/rootfs/libnx500_native_features.so')
    preserved=HERE/'libnx500_124_native.so'
    preserved.write_bytes(legacy)
    stage=HERE/'firmware-files'
    files={LIB:HERE/'libnx500_native_features.so',LEGACY:preserved}
    files.update({f'{GALLERY}/{p.relative_to(stage).as_posix()}':p for p in stage.rglob('*') if p.is_file()})
    assert len(files)==12
    instructions=['rm '+LIB]
    for dirname in (GALLERY,GALLERY+'/bin',GALLERY+'/wireless',GALLERY+'/wireless/web'):
        instructions.append('mkdir '+dirname)
        instructions.append('ea_set '+dirname+' security.SMACK64 _')
    for name,source in files.items():
        executable=(name.startswith(GALLERY+'/bin/') or name in (LIB,LEGACY,GALLERY+'/open-gallery',GALLERY+'/wifi.sh'))
        directory,leaf=name.rsplit('/',1)
        instructions.extend([f'cd {directory}',f'write {source.relative_to(ROOT).as_posix()} {leaf}',
                             f'set_inode_field {leaf} mode {"0100755" if executable else "0100644"}',
                             f'ea_set {leaf} security.SMACK64 _'])
        if executable:
            instructions.append(f'ea_set {leaf} security.SMACK64EXEC _')
    command_file=HERE/'install.debugfs'
    command_file.write_text('\n'.join(instructions)+'\n',encoding='ascii')
    tools=WORK/'cygwin-tools'
    target_rel=target.relative_to(ROOT).as_posix()
    command_result=subprocess.run([tools/'debugfs.exe','-w','-f',command_file.relative_to(ROOT).as_posix(),target_rel],
                                  cwd=ROOT,capture_output=True,text=True,check=True)
    assert command_result.stderr.strip().startswith('debugfs 1.44.5') and len(command_result.stderr.splitlines())==1,command_result.stderr
    subprocess.run([tools/'e2fsck.exe','-fn',target_rel],cwd=ROOT,check=True)
    return files


def pack_test(image,app):
    source=HERE/'brush_guide.txt'
    captures=WORK/'nx500-sd-boot-probe-v2'
    with zipfile.ZipFile(OFFLINE,'w',zipfile.ZIP_DEFLATED,compresslevel=2) as archive:
        archive.write(image,'nx500.bin')
        archive.writestr('SHA256SUMS.txt',f'{digest_file(image)}  nx500.bin\n')
        archive.write(source,'刷机说明.txt')
        archive.write(ROOT/'outputs/recovery/NX500_Recovery.md','原厂恢复.md')
        for name in ('info.tg','nx_cs.adj'):
            archive.write(captures/name,'首刷诊断/'+name)
            archive.write(captures/name,'恢复DK/'+name)
        archive.writestr('恢复DK/autoexec.sh',(HERE/'restore-region.sh').read_text())
        archive.writestr('恢复DK/nx500_restore_dk.tag','Restore saved NX500 DK WLAN region\n')
        probe=(WORK/'nx500-upstream/autoexec.sh').read_text().replace('nx500_124_upstream_points.tsv','nx500_127_gallery_points.tsv')
        probe=probe.replace('1.24 source compatibility probe','1.27 gallery compatibility probe').replace('NX500_124_UPSTREAM','NX500_127_GALLERY')
        probe=probe.replace('    printf \'p9_swap_active=', '''    printf 'radio_region=%s\\n' "$(tr -cd 'A-Z0-9' < /opt/etc/wl-regdom.conf 2>/dev/null | cut -c1-8)"
    printf 'p9_swap_active=''')
        probe=probe.replace('    for delay in 0 15 25; do','    for delay in 0 15 25 25 25 25 25; do')
        probe=probe.replace('        for iface in uap0 mlan0 p2p0; do', '''        printf 'sampled_radio_region=%s\\n' "$(tr -cd 'A-Z0-9' < /opt/etc/wl-regdom.conf 2>/dev/null | cut -c1-8)"
        result=/tmp/nx500-gallery/wifi-last-result
        if [ -f "$result" ] && [ ! -L "$result" ]; then
            head -n 1 "$result" | awk '/^ALBUM_RESULT stage=[a-z_]+ reason=[A-Z0-9_]+$/ && length($0)<155 {print}'
        fi
        for iface in uap0 mlan0 p2p0; do''')
        archive.writestr('首刷诊断/autoexec.sh',probe)
        guards=[(0x12b5a0,'native_country_writer'),(0x1b9024,'album_commit'),(0x1b9044,'album_dispatch'),(0x1ff988,'native_value'),
                (0x2ad878,'resume_entry'),(0x2ad8d0,'resume_call_and_result'),
                (0x2ad900,'widget_rebuild_calls'),(0x2ad950,'resume_continue'),
                (0x3207fc,'movie_submenu'),(0x32137c,'native_menu_rebuild'),
                (0x3214f4,'retained_loader_entry'),(0x321500,'retained_loader_branch'),
                (0x3216f8,'native_loader'),(0x31f3cc,'widget_delete'),(0xc2fa4,'widget_detach')]
        points=''.join(f'{a:08x} 3 {app[a-0x8000:a-0x8000+12].hex()} {n}\n' for a,n in guards if a%4==0)
        archive.writestr('首刷诊断/nx500_127_gallery_points.tsv',points)
        if (HERE/'source_and_licenses.zip').is_file():
            archive.write(HERE/'source_and_licenses.zip','源码与许可证.zip')
    with zipfile.ZipFile(OFFLINE) as archive, archive.open('nx500.bin') as data:
        digest=hashlib.sha256()
        for chunk in iter(lambda:data.read(1<<20),b''):
            digest.update(chunk)
        assert digest.hexdigest()==digest_file(image)


def main():
    assert digest_file(BASE)==BASE_HASH
    original=(RESUME/'di-camera-app.124').read_bytes()
    updated=(HERE/'di-camera-app.126').read_bytes()
    pages=changed_pages(original,updated)
    metadata,parts=parse(BASE,verbose=False)
    assert metadata['version']=='1.24'
    root=HERE/'rootfs.124.readback.img'
    snapshot=HERE/'img9.124.readback.raw'
    for i,path in ((6,root),(9,snapshot)):
        with path.open('wb') as f:
            unpack_lzop(parts[i]['data'],f)
    patches=prepare_snapshot(snapshot.read_bytes(),original,pages)
    new_root=HERE/'rootfs.127.img'
    files=install_rootfs(root,new_root,original,pages)
    after=list(parts)
    after[6]=dict(parts[6],data=repack_lzop(parts[6]['data'],root,new_root))
    after[9]=dict(parts[9],data=repack_lzop(parts[9]['data'],snapshot,patches=patches))
    metadata['version']='1.27'
    output=HERE/'nx500_127.bin'
    _,warnings=build(metadata,after,output,write=True)
    assert not warnings
    meta,data=parse(output,verbose=False)
    assert meta==metadata
    assert all(crc_jamcrc(p['data'])==p['crc32'] for p in data)
    assert [i for i,p in enumerate(data) if p['data']!=parts[i]['data']]==[6,9]
    prior_meta,prior=parse(WORK/'nx500-gallery-126-cn/nx500_126.bin',verbose=False)
    assert prior_meta['version']=='1.26'
    assert [i for i,p in enumerate(data) if p['data']!=prior[i]['data']]==[6]
    del prior
    with io.BytesIO() as restored:
        unpack_lzop(data[6]['data'],restored)
        volume=Volume(restored)
        assert read_member(volume,APP_NAME)==updated
        for name,path in files.items():
            assert read_member(volume,name)==path.read_bytes(),name
    with io.BytesIO() as restored,snapshot.open('rb') as before:
        unpack_lzop(data[9]['data'],restored)
        buf=restored.getbuffer()
        for offset in range(0,len(buf),PAGE):
            chunk=before.read(PAGE)
            assert buf[offset:offset+PAGE]==patches.get(offset,chunk),hex(offset)
        del buf
    pack_test(output,updated)
    print(f'NX500 1.27 PASS {digest_file(output)} {output.stat().st_size}\n{OFFLINE}',flush=True)


if __name__=='__main__':
    main()
