"""Build the localized 1.27 panel and web assets from verified local sources."""
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
PRIOR = WORK / 'nx500-gallery-127'
BASE = WORK / 'nx500-gallery-126-cn'
sys.path[:0] = [str(PRIOR), str(WORK / 'nx500-zh-tools')]

from build_wireless import ELFFile, UPSTREAM, ZIG, stock_library

PANEL_SOURCE = BASE / 'source-build/base/nx-lut-lite'
STAGE = HERE / 'firmware-files'
SOURCE_TREE = HERE / 'panel-source'
FRONT = SOURCE_TREE / 'base/nx-lut-lite'
FONT_ROWS = HERE / 'simplified-glyphs.txt'
ASSETS = ('index.html', 'app.js', 'extra.js')
TERMS = {
    '圖傳檔案校驗失敗，請重新安裝': '图传文件校验失败，请重新安装',
    '請關閉 Wi-Fi，重開機後再試': '关闭 Wi-Fi，重启后再试',
    '無線地區寫入失敗，請查看診斷': '无线地区写入失败，请查看诊断',
    '請在原廠設定啟用 WPA2 熱點': '请在原厂设置启用 WPA2 热点',
    '相簿網頁啟動失敗': '相簿网页启动失败',
    '先掃左碼連上 Wi-Fi，再掃右碼開啟網頁': '先扫左码连 Wi-Fi，再扫右码打开网页',
    '在手機開啟網頁': '用手机打开网页',
    'Wi-Fi 關閉畫面': '按 Wi-Fi 关闭窗口',
    '原廠無線功能使用中，請先關閉': '请先关闭原厂无线功能',
    '熱點未啟動，請按 Wi-Fi 停止': '热点未启动，按 Wi-Fi 退出',
    '圖傳停止未確認，請重新開機': '图传停止未确认，请重启',
    '資料夾': '文件夹',
    '重新整理': '刷新',
    '相機資訊': '相机信息',
    '原廠韌體': '原厂固件',
    '內嵌預覽': '内嵌预览',
    '下載原檔': '下载原文件',
    '保留原檔': '保留原文件',
    '連線': '连接',
    '頻道': '信道',
    '目前設定': '当前设置',
    '原廠即時圖傳': '原厂实时图传',
    '圖傳模組': '服务类型',
}


def simplify(text, converter):
    text = converter.convert(text)
    for original, translated in TERMS.items():
        text = text.replace(converter.convert(original), translated)
    return text.replace('zh-Hant', 'zh-Hans')


def rasterize_chars(missing, font_path):
    from PIL import Image, ImageDraw, ImageFont
    from fontTools.ttLib import TTFont

    with TTFont(font_path) as original:
        cmap = original.getBestCmap()
        assert missing <= cmap.keys(), missing - cmap.keys()
    font = ImageFont.truetype(str(font_path), 24)
    if font_path.suffix.lower() == '.ttf' and font.get_variation_axes():
        font.set_variation_by_axes([500])
    result = {}
    for cp in sorted(missing):
        image = Image.new('L', (26, 28))
        ImageDraw.Draw(image).text((1, 24), chr(cp), font=font, fill=255, anchor='ls')
        masks = [sum((image.getpixel((x, y)) >= 96) << x for x in range(26)) for y in range(28)]
        assert any(masks), chr(cp)
        result[cp] = '{%d,26,{%s}},' % (cp, ','.join(f'{mask:#x}' for mask in masks))
    FONT_ROWS.write_text('\n'.join(result.values()) + '\n', encoding='ascii')
    return result


def prepare_sources(font_path=None):
    from opencc import OpenCC

    convert = OpenCC('tw2s')
    for sub in ('common', 'core'):
        shutil.copytree(BASE / 'source-build' / sub, SOURCE_TREE / sub, dirs_exist_ok=True)
    for sub in ('src', 'vendor'):
        shutil.copytree(PANEL_SOURCE / sub, FRONT / sub, dirs_exist_ok=True)
    src = FRONT / 'src'
    panel = src / 'menu_wifi.inc'
    panel_text = simplify(panel.read_text(encoding='utf-8'), convert)
    panel.write_bytes(panel_text.encode('utf-8'))
    main = src / 'menu.c'
    main_text = main.read_text(encoding='utf-8')
    for message in ('圖傳停止未確認，請重新開機', '設定更新中，請稍候'):
        assert message in main_text
        main_text = main_text.replace(message, simplify(message, convert))
    main.write_bytes(main_text.encode('utf-8'))

    header = src / 'ui_font.h'
    original = header.read_text(encoding='utf-8')
    preamble, table = original.split('nxl_ui_font[]={\n', 1)
    rows, suffix = table.split('};\n', 1)
    table_by_cp = {int(re.match(r'\{(\d+),', line)[1]): line for line in rows.splitlines()}
    required = {ord(ch) for ch in panel_text + '图传停止未确认，请重启设置更新中，请稍候' if ord(ch) > 127}
    missing = required - table_by_cp.keys()
    assert missing
    if font_path:
        additions = rasterize_chars(missing, font_path)
    else:
        additions = {int(re.match(r'\{(\d+),', line)[1]): line
                     for line in FONT_ROWS.read_text(encoding='ascii').splitlines()}
    assert additions.keys() == missing
    table_by_cp.update(additions)
    header.write_bytes((preamble + 'nxl_ui_font[]={\n' + '\n'.join(table_by_cp[cp] for cp in sorted(table_by_cp)) +
                        '\n};\n' + suffix).encode('utf-8'))
    for value in re.findall(r'"([^"\n]+)"', panel_text):
        if any(ord(ch) > 127 for ch in value):
            width = sum(int(table_by_cp[ord(ch)].split(',')[1]) for ch in value)
            assert width <= 648, (value, width)
    print(f'Wi-Fi panel: verified coverage and widths; {len(missing)} additional glyphs')

    for name in ASSETS:
        source = PRIOR / 'firmware-files/wireless/web' / name
        localized = simplify(source.read_text(encoding='utf-8'), convert)
        if name == 'extra.js':
            assert localized.count("['服务类型',i.transport]") == 1
            localized = localized.replace("['服务类型',i.transport]",
                                          "['服务类型',i.transport?'无线相簿（只读）':null]")
        (STAGE / 'wireless/web' / name).write_bytes(localized.encode('utf-8'))


def compile_panel(target, front):
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(WORK / 'nx500-upstream/zig-global'),
               ZIG_LOCAL_CACHE_DIR=str(HERE / 'zig-local'))
    flags = [ZIG, 'cc', '-target', 'arm-linux-gnueabi.2.13', '-mcpu=cortex_a9', '-marm', '-O0',
             '-fno-builtin', '-fno-stack-protector', '-fno-sanitize=all', '-fPIC', '-fomit-frame-pointer',
             '-fno-unwind-tables', '-fno-asynchronous-unwind-tables', '-D_TIME_BITS=32', '-D_FILE_OFFSET_BITS=32',
             '-I', front / 'vendor']
    objects = []
    for name in ('menu.c', 'crt0.S', 'uidiv.c'):
        obj = HERE / (name + '.o')
        subprocess.run([*flags, '-c', front / 'src' / name, '-o', obj], env=env, check=True)
        objects.append(obj)
    libraries = [stock_library(path) for path in ('/lib/libc-2.13.so', '/usr/lib/libX11.so.6.3.0',
                                                  '/usr/lib/libXtst.so.6.1.0')]
    subprocess.run([ZIG, 'ld.lld', '-m', 'armelf_linux_eabi', '-e', '_start', '--strip-all', '--hash-style=sysv',
                    '-T', UPSTREAM / 'portrait6/eye-af/src/nx500-arm-reloc.ld', '--dynamic-linker', '/lib/ld-linux.so.3',
                    '-z', 'noexecstack', '--allow-shlib-undefined', '-o', target, *objects, *libraries], env=env, check=True)


def inspect_panel(path):
    with path.open('rb') as stream:
        elf = ELFFile(stream)
        assert elf['e_machine'] == 'EM_ARM' and elf['e_type'] == 'ET_EXEC'
        assert not any(p['p_flags'] & 3 == 3 for p in elf.iter_segments())
        tags = {tag.entry.d_tag: tag.entry for tag in elf.get_section_by_name('.dynamic').iter_tags()}
        assert 'DT_TEXTREL' not in tags
        assert tags['DT_REL'].d_ptr + tags['DT_RELSZ'].d_val == tags['DT_JMPREL'].d_ptr
        return [tag.needed for tag in elf.get_section_by_name('.dynamic').iter_tags('DT_NEEDED')]


def main():
    for directory in ('wireless/web', 'bin'):
        (STAGE / directory).mkdir(parents=True, exist_ok=True)
    prepare_sources(Path(sys.argv[1]) if len(sys.argv) > 1 else None)
    previous = PRIOR / 'firmware-files/bin/nxl-menu'
    reference = HERE / 'nxl-menu.reference'
    compile_panel(reference, PANEL_SOURCE)
    assert reference.read_bytes() == previous.read_bytes(), 'Panel baseline must reproduce exact 1.27 binary'
    target = STAGE / 'bin/nxl-menu'
    compile_panel(target, FRONT)
    assert inspect_panel(target) == inspect_panel(previous)
    print(f'nxl-menu: {previous.stat().st_size} -> {target.stat().st_size} bytes '
          f'({hashlib.sha256(target.read_bytes()).hexdigest()})')


if __name__ == '__main__':
    main()
