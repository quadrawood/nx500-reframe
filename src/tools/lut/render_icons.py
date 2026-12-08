"""Render a new preview from a source photo and an original LCD/HDMI template."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageOps

from native_codec import NATIVE, TABLE
from preview_photos import LutArray, apply_lut
from replace_lut import load_input


def make_icon(photo, template, selected):
    width, height = template.size
    if width == height:
        icon = ImageOps.fit(photo, template.size, centering=(.58, .27)).convert("RGBA")
        icon.putalpha(template.getchannel("A"))
        return icon
    icon = Image.new("RGBA", template.size)
    x0, y0, x1, y1 = frame = (round(width * .08), round(height * .14), round(width * .92), round(height * .86))
    ImageDraw.Draw(icon).rounded_rectangle(frame, radius=max(3, height // 12),
                                           fill="#edf0ee" if selected else "#858e8b")
    border = max(2, height // 20)
    size = (x1 - x0 - 2 * border, y1 - y0 - 2 * border)
    crop = ImageOps.fit(photo, size, method=Image.Resampling.LANCZOS, centering=(.58, .27))
    icon.paste(crop, (x0 + border, y0 + border))
    return icon


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--lut", required=True, type=Path)
    args.add_argument("--native", action="store_true")
    args.add_argument("--photo", required=True, type=Path)
    args.add_argument("--template", required=True, type=Path)
    args.add_argument("--selected", action="store_true")
    args.add_argument("--out", required=True, type=Path)
    opts = args.parse_args()
    payload = load_input(opts.lut, opts.native)
    matrix = np.frombuffer(payload, dtype=np.uint8, count=TABLE).reshape(17, 17, 17, 4)
    lut = matrix[:, :, :, :3].astype(np.float32).view(LutArray)
    lut.space = NATIVE
    with Image.open(opts.photo) as source, Image.open(opts.template) as template:
        photo = ImageOps.exif_transpose(source).convert("RGB")
        photo.thumbnail((2048, 2048), Image.Resampling.LANCZOS)
        graded = Image.fromarray(apply_lut(np.asarray(photo, dtype=np.float32), lut))
        opts.out.parent.mkdir(parents=True, exist_ok=True)
        make_icon(graded, template.convert("RGBA"), opts.selected).save(opts.out, format="PNG")


if __name__ == "__main__":
    main()
