"""Replace one V1.53 picture-wizard table while preserving its slot and name."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

from native_codec import SLOT, TABLE, compile_uniform_rgb

BANK = Path(__file__).resolve().parents[2] / "components/picture-wizard"
ROW = re.compile(r"(?m)^  \{\n((?:    (?:0x[0-9a-fA-F]{8}u,)+\n)+)  \},$")


def load_input(path, native=False):
    if native:
        data = path.read_bytes()
        if len(data) != SLOT or any(data[3:TABLE:4]):
            raise ValueError("Expected a native NX500 17³ CrCbY table with its slot padding.")
        return data

    size = None
    nodes = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        fields = line.partition("#")[0].split()
        if not fields or fields[0] == "TITLE":
            continue
        if fields[0] == "LUT_3D_SIZE" and len(fields) == 2 and size is None:
            size = int(fields[1])
            continue
        if fields[0] in ("DOMAIN_MIN", "DOMAIN_MAX", "LUT_3D_INPUT_RANGE"):
            default = {"DOMAIN_MIN": (0., 0., 0.), "DOMAIN_MAX": (1., 1., 1.),
                       "LUT_3D_INPUT_RANGE": (0., 1.)}[fields[0]]
            if tuple(map(float, fields[1:])) == default:
                continue
            raise ValueError("Convert the cube to a unit input domain before importing it.")
        if size is None or len(fields) != 3:
            raise ValueError(f"Unexpected cube directive: {fields[0]}")
        rgb = tuple(map(float, fields))
        if not all(0. <= value <= 1. for value in rgb):
            raise ValueError("Expected a display-referred cube with output values in [0, 1].")
        nodes.append(tuple(value * 255 for value in rgb))
    if size is None or not 2 <= size <= 256 or len(nodes) != size ** 3:
        raise ValueError("Unexpected 3D cube dimensions or node count.")
    return compile_uniform_rgb(nodes, size)


def replace_table(bank, index, source, native, origin):
    payload = load_input(source, native)
    table = bank / "lut_payload.c"
    entries = bank / "lut_manifest.json"
    original = table.read_text(encoding="ascii")
    slots = list(ROW.finditer(original))
    manifest = json.loads(entries.read_text(encoding="utf-8"))
    if len(slots) != 11 or [slot["style"] for slot in manifest["presets"]] != list(range(2, 13)):
        raise ValueError("Unexpected picture-wizard bank or manifest layout.")
    row = slots[index]
    original_words = re.findall(r"0x[0-9a-fA-F]{8}u", row[1])
    preset = manifest["presets"][index]
    if len(original_words) != SLOT // 4 or hashlib.sha256(
            struct.pack("<4928I", *(int(word[:-1], 16) for word in original_words))
    ).hexdigest() != preset["sha256"]:
        raise ValueError("The selected source row does not match its manifest.")
    words = [f"0x{value:08x}u," for value, in struct.iter_unpack("<I", payload)]
    replacement = "  {\n" + "".join("    " + "".join(words[i:i + 8]) + "\n"
                                       for i in range(0, len(words), 8)) + "  },"
    preset.update(file=source.name, sha256=hashlib.sha256(payload).hexdigest())
    if origin:
        preset["source"] = origin
    table.write_bytes((original[:row.start()] + replacement + original[row.end():]).encode("ascii"))
    entries.write_bytes((json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8"))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("input", type=Path, help="Unit-domain .cube, or native BIN with --native")
    cli.add_argument("--slot", type=int, required=True, choices=range(11), help="Zero-based LUT slot")
    cli.add_argument("--native", action="store_true", help="Input is already in Reframe's native CrCbY format")
    cli.add_argument("--origin", help="Origin, author or license of a replacement look")
    cli.add_argument("--bank", type=Path, default=BANK)
    params = cli.parse_args()
    replace_table(params.bank, params.slot, params.input, params.native, params.origin)
