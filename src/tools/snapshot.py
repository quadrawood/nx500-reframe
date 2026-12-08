"""Match camera app pages against the NX500 fast-start snapshot, read-only."""
import argparse
from pathlib import Path
import struct

PAGE = 4096
APP_BASE = 0x8000
MENU_ADDRESSES = (0x1b901c, 0x1ff988, 0x2ad878, 0x3207fc, 0x32137c, 0x3216f8)


def page(image, slot):
    if not 0 < slot < len(image) // PAGE:
        raise ValueError(f"Snapshot slot is out of range: {slot}")
    return image[slot * PAGE:(slot + 1) * PAGE]


def saved_pages(image):
    if image[4076:4096] != b"SWAPSPACE2S1SUSPEND\0":
        raise ValueError("Input must be the raw Samsung NX500 SLP[9] image.")
    slot, flags = struct.unpack_from("<QI", image, 0xfe0)
    if flags != 2:
        raise ValueError("Unexpected Samsung snapshot compression mode.")
    seen = set()
    slots = []
    while slot:
        if slot in seen:
            raise ValueError("Loop in snapshot page map.")
        seen.add(slot)
        words = struct.unpack("<512Q", page(image, slot))
        slots.extend(word for word in words[:-1] if word)
        slot = words[-1]
    if not slots or len(slots) != len(set(slots)) or seen.intersection(slots):
        raise ValueError("Invalid snapshot page map.")
    info = page(image, slots[0])
    version, _, _, count, total, size = struct.unpack_from("<6I", info, 392)
    if not info.startswith(b"Linux\0") or version != 0x030500 or total != len(slots) or size != PAGE * total:
        raise ValueError("Unexpected snapshot kernel or page count.")
    meta = total - count - 1
    if meta <= 0 or count <= 0 or meta * PAGE < count * 4:
        raise ValueError("Invalid page metadata size.")
    pfns = b"".join(page(image, slot) for slot in slots[1:1 + meta])
    return zip(slots[1 + meta:], struct.unpack_from(f"<{count}I", pfns))


def audit(image, application, addresses):
    targets = {}
    for address in addresses:
        start = (address - APP_BASE) & -PAGE
        if not 0 <= start <= len(application) - PAGE:
            raise ValueError(f"Application address is outside supplied ELF: {address:#x}")
        pattern = application[start:start + PAGE]
        if any(pattern):
            targets.setdefault(pattern, []).append(address)
    matches = {address: [] for address in addresses}
    for slot, pfn in saved_pages(image):
        for address in targets.get(page(image, slot), ()):
            matches[address].append((slot, pfn))
    for address, found in matches.items():
        result = ", ".join(f"slot {slot:#x} (PFN {pfn:#x})" for slot, pfn in found)
        print(f"{address:#010x}  {len(found)} matches  {result}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    parser.add_argument("camera_app", type=Path)
    parser.add_argument("--address", type=lambda value: int(value, 0), action="append")
    args = parser.parse_args()
    audit(args.snapshot.read_bytes(), args.camera_app.read_bytes(), args.address or MENU_ADDRESSES)
