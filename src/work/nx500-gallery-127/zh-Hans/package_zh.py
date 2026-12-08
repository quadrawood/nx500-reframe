"""Package the Simplified Chinese 1.27 variant, updating the rootfs only."""
import io
import shutil
import subprocess
import zipfile

from localize import FRONT, HERE, PRIOR, STAGE, WORK
import package as prior_pack

ROOT = WORK.parent
BASE_SHA256 = '00ca8abf0feaead5df8eab915e91c219685da6e92126a726a22ed22f3518d5b9'
OUTPUT = ROOT / 'outputs/NX500_1.27_CN_简体中文_双频无线相簿_SD刷机测试包.zip'


def package_sources():
    with zipfile.ZipFile(PRIOR / 'source_and_licenses.zip') as original, \
         zipfile.ZipFile(HERE / 'source_and_licenses.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
        for name in original.namelist():
            archive.writestr(name, original.read(name))
        for name in ('localize.py', 'package_zh.py', 'simplified-glyphs.txt', 'brush_guide.txt'):
            archive.write(HERE / name, 'zh-Hans/' + name)
        for path in [FRONT / 'src' / name for name in ('menu.c', 'menu_wifi.inc', 'ui_font.h')]:
            archive.write(path, 'zh-Hans/panel/' + path.name)
        for path in sorted((STAGE / 'wireless/web').iterdir()):
            archive.write(path, 'zh-Hans/web/' + path.name)
        archive.write(FRONT / 'vendor/NotoSans-OFL.txt', 'zh-Hans/NotoSans-OFL.txt')
        archive.writestr('zh-Hans/glyph-source.txt', 'The additional bitmap glyphs use the SIL OFL Noto Sans SC variable font,\n'
                         'weight 500, distributed as NotoSansSC-VF.ttf. Source SHA-256\n'
                         '763146584cf0710223441356b4395e279021b0806c196614377a7a0174ae074a\n')


def main():
    base = PRIOR / 'nx500_127.bin'
    assert prior_pack.digest_file(base) == BASE_SHA256
    meta, parts = prior_pack.parse(base, verbose=False)
    assert meta['version'] == '1.27'
    original = PRIOR / 'rootfs.127.img'
    with io.BytesIO() as check:
        prior_pack.unpack_lzop(parts[6]['data'], check)
        check.seek(0)
        with original.open('rb') as root:
            assert all(root.read(len(chunk)) == chunk for chunk in iter(lambda: check.read(2**20), b''))
            assert not root.read(1)
    target = HERE / 'rootfs.127-zh.img'
    shutil.copyfile(original, target)
    relative_targets = ('bin/nxl-menu', 'wireless/web/index.html', 'wireless/web/app.js', 'wireless/web/extra.js')
    commands = []
    for name in relative_targets:
        directory, leaf = (prior_pack.GALLERY + '/' + name).rsplit('/', 1)
        mode = '0100755' if name.startswith('bin/') else '0100644'
        commands.extend((f'cd {directory}', f'rm {leaf}',
                         f'write {(STAGE / name).relative_to(ROOT).as_posix()} {leaf}',
                         f'set_inode_field {leaf} mode {mode}', f'ea_set {leaf} security.SMACK64 _'))
        if mode == '0100755':
            commands.append(f'ea_set {leaf} security.SMACK64EXEC _')
    commandfile = HERE / 'install_zh.debugfs'
    commandfile.write_bytes(('\n'.join(commands) + '\n').encode('ascii'))
    tools = WORK / 'cygwin-tools'
    relative = target.relative_to(ROOT).as_posix()
    result = subprocess.run([tools / 'debugfs.exe', '-w', '-f', commandfile.relative_to(ROOT).as_posix(), relative],
                            cwd=ROOT, capture_output=True, text=True, check=True)
    assert result.stderr.strip() == 'debugfs 1.44.5 (15-Dec-2018)', result.stderr
    subprocess.run([tools / 'e2fsck.exe', '-fn', relative], cwd=ROOT, check=True)
    after = list(parts)
    after[6] = dict(parts[6], data=prior_pack.repack_lzop(parts[6]['data'], original, target))
    image = HERE / 'nx500_127_zh.bin'
    _, warnings = prior_pack.build(meta, after, image, write=True)
    assert not warnings
    read_meta, read_parts = prior_pack.parse(image, verbose=False)
    assert read_meta == meta
    assert [i for i, p in enumerate(read_parts) if p['data'] != parts[i]['data']] == [6]
    assert all(prior_pack.crc_jamcrc(p['data']) == p['crc32'] for p in read_parts)

    app = (PRIOR / 'di-camera-app.126').read_bytes()
    with io.BytesIO() as restored, original.open('rb') as baseline:
        prior_pack.unpack_lzop(read_parts[6]['data'], restored)
        volume = prior_pack.Volume(restored)
        old = prior_pack.Volume(baseline)
        assert prior_pack.read_member(volume, prior_pack.APP_NAME) == app
        for name in (prior_pack.LIB, prior_pack.LEGACY):
            assert prior_pack.read_member(volume, name) == prior_pack.read_member(old, name)
        for old_file in (PRIOR / 'firmware-files').rglob('*'):
            if old_file.is_file():
                name = old_file.relative_to(PRIOR / 'firmware-files').as_posix()
                expected = STAGE / name if name in relative_targets else old_file
                assert prior_pack.read_member(volume, prior_pack.GALLERY + '/' + name) == expected.read_bytes(), name
        for name in relative_targets:
            attrs = subprocess.check_output([tools / 'debugfs.exe', '-R', 'ea_list ' + prior_pack.GALLERY + '/' + name,
                                             relative], cwd=ROOT, text=True, stderr=subprocess.DEVNULL)
            assert 'security.SMACK64 (1) = "_"' in attrs, attrs
            assert ('security.SMACK64EXEC (1) = "_"' in attrs) == name.startswith('bin/'), attrs

    package_sources()
    shutil.copyfile(PRIOR / 'restore-region.sh', HERE / 'restore-region.sh')
    prior_pack.HERE = HERE
    prior_pack.OFFLINE = OUTPUT
    prior_pack.pack_test(image, app)
    print(f'NX500 1.27 zh-Hans PASS {prior_pack.digest_file(image)} {image.stat().st_size}\n{OUTPUT}', flush=True)


if __name__ == '__main__':
    main()
