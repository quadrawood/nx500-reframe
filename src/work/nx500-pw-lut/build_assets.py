"""Render both exact native-format tables and build the matching NX500 icons."""
import hashlib
import json
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

HERE = Path(__file__).resolve().parent
WORK = HERE.parent
LUT = WORK / 'nx500-lut-preview'
OUT = WORK.parent / 'outputs'
sys.path.insert(0, str(LUT))
from render_comparison import SRGB, font
from preview_photos import apply_lut, load_lut
import style_collection

STYLES = (
    ('classic', 2, 8, '理光正片', 'GR II 正片 LUT', 'gr2'),
    ('vivid', 3, 1, '理光负片', 'Metol 负片风格 LUT', 'grneg'),
)
RESOURCE = '/usr/apps/com.samsung.di-camera-app/res/edje/images'


def sha(data):
    return hashlib.sha256(data).hexdigest()


def make_icon(photo, template, selected):
    with Image.open(template) as original:
        size = original.size
        alpha = original.convert('RGBA').getchannel('A')
    if size[0] == size[1]:
        icon = ImageOps.fit(photo, size, method=Image.Resampling.LANCZOS,
                            centering=(0.58, 0.27)).convert('RGBA')
        icon.putalpha(alpha)
        return icon

    icon = Image.new('RGBA', size)
    w, h = size
    frame = (round(w*.08), round(h*.14), round(w*.92), round(h*.86))
    ImageDraw.Draw(icon).rounded_rectangle(frame, radius=max(3, h//12),
                                           fill='#edf0ee' if selected else '#858e8b')
    x0, y0, x1, y1 = frame
    border = max(2, h//20)
    crop = ImageOps.fit(photo, (x1-x0-2*border, y1-y0-2*border),
                        method=Image.Resampling.LANCZOS, centering=(0.58, 0.27))
    icon.paste(crop, (x0+border, y0+border))
    return icon


def main():
    target = HERE / 'assets'
    target.mkdir(exist_ok=True)
    source = Image.open(LUT/'kodim18.png').convert('RGB')
    assert sha((LUT/'kodim18.png').read_bytes()) == '1a9258c365988961d87a0598725b609139c303ad48a5aad6c503c3b1a87849aa'
    stage = HERE / 'generated'
    profiles = style_collection.load_profiles()
    style_collection.build_profile('ricoh_negative', profiles['profiles']['ricoh_negative'],
                                   stage, tone_input=profiles['tone_input_L'])
    positive = LUT/'gr2_positivefilm_booz.bin'
    negative = stage/'v2_ricoh_negative.bin'
    assert sha(positive.read_bytes()) == 'e4e70328afb3e60a7ab8adee57dd4c8dd8345051be8b0209b76e2cb3d7a86944'
    photos = [source]
    records = []
    for (stock, row, enum, label, description, base), path in zip(STYLES, (positive, negative)):
        raw = path.read_bytes()
        assert len(raw) == 0x4d00 and not any(raw[3:19652:4])
        photo = Image.fromarray(apply_lut(np.asarray(source), load_lut(path)))
        photo.save(target/f'{base}_photo.png', pnginfo=SRGB)
        photos.append(photo)
        shutil.copyfile(path, target/f'{base}.bin')
        icons = []
        for display in ('lcd', 'hdmi'):
            for stock_rel, new_rel in (
                (f'list icon/picture_wizard/icon_pw_{stock}.png', f'list icon/picture_wizard/icon_pw_{base}.png'),
                (f'list icon/picture_wizard/icon_pw_{stock}_b.png', f'list icon/picture_wizard/icon_pw_{base}_b.png'),
                (f'08.hotkey/08_hotkey_pw_{stock}.png', f'08.hotkey/08_hotkey_pw_{base}.png'),
            ):
                rel = f'{display}/{new_rel}'
                output = target/'images'/rel
                output.parent.mkdir(exist_ok=True, parents=True)
                template = HERE/'factory-icons'/display/stock_rel
                icon = make_icon(photo, template, '_b.png' in new_rel)
                icon.save(output, pnginfo=SRGB)
                with Image.open(output) as check, Image.open(template) as original:
                    assert check.size == original.size and check.mode == 'RGBA'
                icons.append({'resource': RESOURCE+'/'+rel, 'size': list(icon.size),
                              'sha256': sha(output.read_bytes())})
        records.append(dict(stock=stock, row_zero_based=row, setusr_enum=enum, label=label,
                            lut=f'{base}.bin', sha256=sha(raw), icons=icons))
    assert not np.array_equal(np.asarray(photos[1]), np.asarray(photos[2]))
    (target/'manifest.json').write_text(json.dumps(records, indent=2, ensure_ascii=False)+'\n', encoding='utf-8')

    canvas = Image.new('RGB', (1184, 793), '#ecefeb')
    draw = ImageDraw.Draw(canvas)
    draw.text((26, 16), '画面向导  /  理光正片与负片', font=font(32, True), fill='#202722')
    draw.text((27, 61), '同一张照片、相同曝光和白平衡  ·  3D LUT 离线预览', font=font(19), fill='#4a5550')
    labels = [('原图', 'Kodak 18')] + [(style[3], style[4]) for style in STYLES]
    for i, (photo, (name, description)) in enumerate(zip(photos, labels)):
        x = 26+i*384
        draw.rectangle((x, 104, x+363, 767), fill='white')
        draw.text((x+12, 112), name, font=font(24, True), fill='#202722')
        draw.text((x+12, 149), description, font=font(16), fill='#4a5550')
        canvas.paste(photo.resize((340, 510), Image.Resampling.LANCZOS), (x+12, 181))
        if i:
            base = STYLES[i-1][5]
            for j, suffix in enumerate(('', '_b')):
                icon = Image.open(target/'images/lcd/list icon/picture_wizard'/f'icon_pw_{base}{suffix}.png')
                canvas.paste(icon, (x+15+j*78, 703), icon)
            draw.text((x+172, 722), '普通及选中图标', font=font(17), fill='#4a5550')
    canvas.save(OUT/'NX500_画面向导_理光正片负片对照.png', pnginfo=SRGB)
    print('PASS two distinct 0x4d00 LUTs, 12 LCD/HDMI icons and comparison')


if __name__ == '__main__':
    main()
