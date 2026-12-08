"""Apply pinned Metol native LUTs to one sRGB portrait and render comparisons."""
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, PngImagePlugin
from skimage.color import deltaE_ciede2000, rgb2lab

import native_codec as codec
from preview_photos import LutArray, apply_lut, load_lut


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
OUT = ROOT / 'outputs'
FILM = HERE / 'gr2_positivefilm_booz.bin'
ASSETS = HERE / 'generated'
PANEL_DATA = (
    ('original', '原图', 'Kodak 18  ·  sRGB'),
    ('gr2', '理光 GR II 正片', 'Metol 收录的 3D LUT'),
    ('ricoh_model', '正片风格参照', 'Metol 正片配方生成'),
    ('landscape', '风景风格参照', 'Metol Canon Landscape 配方生成'),
    ('portrait', '人像风格参照', 'Metol Canon Portrait 配方生成'),
    ('stock_a17', 'NX500 原厂 A17', '从官方 1.12 提取的单表'),
)
SWATCHES = ((30,30,30),(118,118,118),(236,236,236),(177,114,79),
            (181,51,42),(83,121,72),(68,115,173),(45,137,147))
STYLE_NAMES = {'ricoh_model':'ricoh_positive','landscape':'canon_landscape','portrait':'canon_portrait'}
SRGB = PngImagePlugin.PngInfo()
SRGB.add(b'sRGB', b'\0')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def stock_table():
    segment, = (ROOT/'work/factory-1.12/segments').glob('part05_*.bin')
    raw = segment.read_bytes()
    assert sha(raw) == 'f8e417cb5b55768851ba7e2b8017d3a98dc0b0c8444cc0a5061265cc08dbbf7f'
    offset = 0x8aafc0
    native = raw[offset:offset+codec.SLOT]
    assert sha(native) == '385d10cfc93e714f4bac3daf1e3619d4844f5b623979ea04466cb323a55c1161'
    nodes = np.frombuffer(native[:codec.TABLE],dtype=np.uint8).reshape(17,17,17,4)
    assert set(nodes[::,8,8,0]) == {128} and set(nodes[::,8,8,1]) == {128}
    assert nodes[:,8,8,2].tolist() == codec.GRID
    table = nodes[:,:,:,:3].astype(np.float32).view(LutArray)
    table.space = codec.NATIVE
    return native, table


def measured_table(name):
    path = FILM if name=='gr2' else ASSETS/f'v2_{STYLE_NAMES[name]}.bin'
    raw = path.read_bytes()
    assert len(raw)==codec.SLOT and codec.space_for(path,raw)==codec.NATIVE
    assert not any(raw[3:codec.TABLE:4])
    return raw,load_lut(path)


def font(size, bold=False):
    face='msyhbd.ttc' if bold else 'msyh.ttc'
    return ImageFont.truetype(str(Path('C:/Windows/Fonts')/face),size)


def make_sheet(images, palettes, *, detail=False):
    if detail:
        title, description = '局部色彩对照', '同一位置的脸部、绿色背景、白色项链与深色衣物'
        # This fixed rectangle points at the same pixels in every output.
        shown = {key:im.crop((174,147,430,391)).resize((440,419),Image.Resampling.LANCZOS)
                 for key,im in images.items()}
    else:
        title, description = '理光正片  /  同图 LUT 对照', 'Kodak 18  ·  17³ 原生表  ·  sRGB 离线预览'
        shown = {key:im.resize((440,660),Image.Resampling.LANCZOS) for key,im in images.items()}
    width,height=shown['original'].size
    margin,gap=32,24
    header,photo_y,tail=119,65,32
    panel_height=photo_y+height+tail
    canvas=Image.new('RGB',(2*margin+3*width+2*gap,header+2*panel_height+gap+margin),'#eeefed')
    draw=ImageDraw.Draw(canvas)
    draw.text((margin,21),title,font=font(34,True),fill='#202823')
    draw.text((margin,73),description,font=font(19),fill='#4e5852')
    for i,(key,label,source) in enumerate(PANEL_DATA):
        x=margin+(i%3)*(width+gap)
        y=header+(i//3)*(panel_height+gap)
        accent=key=='gr2'
        draw.rounded_rectangle((x-2,y-2,x+width+1,y+panel_height),radius=7,fill='#fcfcfa',
                               outline='#35594c' if accent else '#d2d7d0',width=2 if accent else 1)
        draw.text((x+12,y+6),label,font=font(22,True),fill='#284f40' if accent else '#232a26')
        draw.text((x+13,y+38),source,font=font(14),fill='#525c55')
        canvas.paste(shown[key],(x,y+photo_y))
        for j,rgb in enumerate(palettes[key]):
            left=x+10+j*53
            draw.rectangle((left,y+photo_y+height+8,left+45,y+photo_y+height+23),fill=tuple(rgb))
    return canvas


def main():
    photo=HERE/'kodim18.png'
    assert sha(photo.read_bytes())=='1a9258c365988961d87a0598725b609139c303ad48a5aad6c503c3b1a87849aa'
    source=Image.open(photo)
    assert source.mode=='RGB' and source.size==(512,768) and 'srgb' in source.info
    pixels=np.asarray(source,dtype=np.float32)
    chip=np.asarray([SWATCHES],dtype=np.float32)
    lab=rgb2lab(pixels/255)
    metrics={}
    images={'original':source}
    palettes={'original':SWATCHES}
    results=HERE/'rendered'
    results.mkdir(exist_ok=True)
    (results/'original.png').write_bytes(photo.read_bytes())
    for key,_,_ in PANEL_DATA[1:]:
        native,table=stock_table() if key=='stock_a17' else measured_table(key)
        assert table.space==codec.NATIVE
        output=apply_lut(pixels,table)
        samples=np.vstack((chip[0],pixels[::117,::103].reshape(-1,3)))
        fast=apply_lut(samples[None],table)[0].astype(int)
        reference=np.asarray([codec.ycc_to_rgb(codec.sample(native,codec.rgb_to_ycc(p))) for p in samples])
        assert np.max(np.abs(fast-np.floor(reference+0.5))) <= 1,key
        palettes[key]=fast[:len(SWATCHES)]
        images[key]=Image.fromarray(output)
        images[key].save(results/f'{key}.png',pnginfo=SRGB)
        de=deltaE_ciede2000(lab,rgb2lab(output/255))
        metrics[key]={'slot_sha256':sha(native),'mean_dE00':round(float(de.mean()),2),
                      'median_dE00':round(float(np.median(de)),2),'p95_dE00':round(float(np.percentile(de,95)),2),
                      'changed_pct':round(float(np.any(output!=pixels,axis=2).mean()*100),2),
                      'sRGB_swatches':palettes[key].tolist()}
    assert metrics['gr2']['slot_sha256']=='e4e70328afb3e60a7ab8adee57dd4c8dd8345051be8b0209b76e2cb3d7a86944'
    assert len({sha(np.asarray(im).tobytes()) for im in images.values()})==len(PANEL_DATA)
    for detail,name in ((False,'NX500_理光正片_风景与人像对照.png'),(True,'NX500_理光正片_肤色与暗部局部对照.png')):
        path=OUT/name
        make_sheet(images,palettes,detail=detail).save(path,pnginfo=SRGB,optimize=True)
        with Image.open(path) as check: check.verify()
    data={'input_sha256':sha(photo.read_bytes()),'input_sRGB_swatches':SWATCHES,'outputs':metrics}
    (HERE/'metrics.json').write_text(json.dumps(data,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    for key,row in metrics.items():
        print(key,row['changed_pct'],row['mean_dE00'],row['median_dE00'],row['slot_sha256'])


if __name__=='__main__':
    main()
