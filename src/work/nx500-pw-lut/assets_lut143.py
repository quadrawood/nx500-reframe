"""Bind the eleven 1.43 looks and render the native LCD and HDMI variants."""
from hashlib import sha1, sha256
from pathlib import Path
from struct import iter_unpack, unpack_from
from urllib.request import Request, urlopen
import json

from PIL import Image, ImageDraw, ImageOps
import numpy as np

from build_assets import HERE, OUT, RESOURCE, WORK, SRGB, apply_lut, load_lut, make_icon, font
from native_codec import NATIVE

STAGE = WORK / 'nx500-lut143'
APP = WORK / 'nx500-lut138/di-camera-app.138'
PHOTO = 'https://upload.wikimedia.org/wikipedia/commons/1/1a/Rue_des_Marchands_%28Colmar%29_%288%29.jpg'
STYLES = (
    ('L001', '理光正片', 'gr2'), ('L002', '理光负片', 'grneg'),
    ('L006', '理光蓝', 'brand_ricoh_blue'), ('L008', '青橙', 'brand_teal_orange'),
    ('L007', '青绿', 'brand_teal_green'), ('L041', 'Fuji CC', 'fuji_classicchrome'),
    ('L045', 'Fuji Provia', 'fuji_gfx_provia'), ('L040', 'Fuji Astia', 'fuji_astia_new'),
    ('L066', 'Portra160', 'kodak_portra160'), ('L067', 'Portra400', 'kodak_portra400'),
    ('L085', 'FL2', 'sony_fl2'),
)


def fetch(path, url):
    if not path.is_file():
        request = Request(url, headers={'User-Agent': 'NX500 native firmware preview build'})
        with urlopen(request, timeout=35) as stream:
            path.write_bytes(stream.read())
    return path.read_bytes()


def build_assets(template):
    STAGE.mkdir(exist_ok=True)
    app = APP.read_bytes()
    tree = json.loads((WORK / 'metol-tree.json').read_text(encoding='utf-8-sig'))
    blobs = {x['path']: x for x in tree['tree']}
    photo_path = STAGE / 'colmar.jpg'
    photo_data = fetch(photo_path, PHOTO)
    image = ImageOps.exif_transpose(Image.open(photo_path)).convert('RGB')
    image.thumbnail((670, 670), Image.Resampling.LANCZOS)

    def offset(address):
        return address - (0x10000 if address >= 0x4484ac else 0x8000)

    def word(address):
        return unpack_from('<I', app, offset(address))[0]

    def path(address):
        return app[offset(address):].split(b'\0', 1)[0].decode('ascii')

    table_rows, icons, labels, records = [], {}, [], []
    comparison = Image.new('RGB', (1100, 930), '#f2f0eb')
    draw = ImageDraw.Draw(comparison)
    draw.text((12, 8), 'NX500 1.43   科尔马街景 · 画面向导', font=font(29, True), fill='#242824')
    for index, (catalog, label, asset) in enumerate(STYLES):
        style = index + 2
        table_path = HERE / 'assets' / f'{asset}.bin' if index < 2 else STAGE / f'{asset}.bin'
        if index < 2:
            raw = table_path.read_bytes()
        else:
            source = f'looks/{asset}.bin'
            raw = fetch(table_path, f'https://raw.githubusercontent.com/WApaperplane/NX500-metol/{tree["sha"]}/{source}')
            assert sha1(b'blob 19712\0' + raw).hexdigest() == blobs[source]['sha']
        assert len(raw) == 0x4d00 and not any(raw[3:19652:4])
        values = [f'0x{v:08x}u' for v, in iter_unpack('<I', raw)]
        table_rows.append('  {\n' + ''.join('    ' + ','.join(values[j:j+8]) + ',\n'
                                            for j in range(0, len(values), 8)) + '  },\n')
        table = load_lut(table_path)
        table.space = NATIVE
        photo = Image.fromarray(apply_lut(np.asarray(image, dtype=np.float32), table))
        x, y = 10+(index%4)*273, 48+(index//4)*292
        comparison.paste(ImageOps.fit(photo, (266, 254), Image.Resampling.LANCZOS), (x, y))
        draw.text((x+3, y+257), f'{index+1:02d}   {label}', font=font(20), fill='#242824')

        menu = 0x47f858 + 36*style
        fn = 0x4955fc + 28*style
        assert word(fn-4) == style
        stock = word(menu)
        side_position = 10 if style == 2 else (style if style <= 9 else style+1)
        side_label = 0x41459c + 276*side_position
        fields = [menu, 0x48e220+36*style, fn, 0x49b064+12*style,
                  side_label, 0x41f554+276*style]
        assert all(word(field) == stock for field in fields), (style, fields)
        labels.extend((field, stock, label) for field in fields)
        preview = [(menu+4, f'list icon/picture_wizard/icon_pw_lut143_{style:02d}_b.png'),
                   (menu+24, f'list icon/picture_wizard/icon_pw_lut143_{style:02d}.png'),
                   (fn-8, f'08.hotkey/08_hotkey_pw_lut143_{style:02d}.png')]
        for field, replacement in preview:
            original = path(word(field))
            assert original.endswith('.png') and original.startswith(('list icon/', '08.hotkey/'))
            labels.append((field, word(field), replacement))
            alias = {menu+4: (0x48e220+36*style+4,),
                     menu+24: (menu+28, 0x48e220+36*style+24, 0x48e220+36*style+28,
                               0x49b064+12*style-8, side_label-8,
                               0x41f554+276*style-8)}.get(field, ())
            assert all(word(a) == word(field) for a in alias), (style, field, alias)
            labels.extend((a, word(a), replacement) for a in alias)
            for screen in ('lcd', 'hdmi'):
                resource = f'{RESOURCE}/{screen}/{replacement}'
                base_resource = f'{RESOURCE}/{screen}/{original}'
                template_path = STAGE / 'original-icons' / screen / original
                template_path.parent.mkdir(parents=True, exist_ok=True)
                template_path.write_bytes(template(base_resource))
                output = STAGE / 'icons' / screen / replacement
                output.parent.mkdir(parents=True, exist_ok=True)
                make_icon(photo, template_path, '_b.png' in replacement).save(output, pnginfo=SRGB)
                icons[resource] = output
        records.append({'style': style, 'catalog': catalog, 'name': label,
                        'file': table_path.name, 'sha256': sha256(raw).hexdigest()})

    assert len(icons) == 66 and len({r['sha256'] for r in records}) == 11
    (STAGE / 'lut_payload.c').write_text('#include <stdint.h>\n'
        'const uint32_t nx500_pw_bank[11][4928]={\n' + ''.join(table_rows) + '};\n', encoding='ascii')
    (STAGE / 'pw_labels143.h').write_text(''.join(
        f'    {{0x{a:08x}u,0x{v:08x}u,{json.dumps(s,ensure_ascii=False)}}},\n'
        for a, v, s in labels), encoding='utf-8')
    (STAGE / 'lut_manifest.json').write_text(json.dumps({'metol': tree['sha'],
        'street_sha256': sha256(photo_data).hexdigest(), 'presets': records}, ensure_ascii=False, indent=2), encoding='utf-8')
    comparison.save(OUT / 'NX500_1.43_科尔马街景LUT对照.png', pnginfo=SRGB)
    return icons
