"""Read the Samsung stock SLP[9] snapshot without changing the image."""
import mmap
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent
FACTORY = ROOT / 'work/factory-1.12'
PAGE = 4096
TARGETS = {
    0x000F5CD4: 'Photo no-lens permission',
    0x000E5128: 'Movie no-lens permission',
    0x00224E80: 'Movie callback',
    0x001B9D78: 'Popup dispatch',
    0x00220B10: 'Live-view lens-detached notification',
    0x0032137C: 'Settings list entry',
    0x00379400: '1.16 destination in stock .rodata',
}

def read_page(image, slot):
    assert 0 < slot < len(image) // PAGE
    return image[slot*PAGE:(slot+1)*PAGE]

def map_slots(image, first_slot):
    next_slot = first_slot
    seen = set()
    slots = []
    while next_slot:
        assert next_slot not in seen
        seen.add(next_slot)
        words = struct.unpack('<512Q', read_page(image,next_slot))
        slots.extend(slot for slot in words[:-1] if slot)
        next_slot = words[-1]
    assert len(slots) == len(set(slots)) and not seen.intersection(slots)
    return slots

def audit(image, app):
    assert image[4076:4096] == b'SWAPSPACE2S1SUSPEND\0'
    first_slot, flags = struct.unpack_from('<QI', image, 0xfe0)
    assert flags == 2  # SF_NOCOMPRESS_MODE in the Samsung kernel.
    slots = map_slots(image, first_slot)
    info = read_page(image, slots[0])
    assert info.startswith(b'Linux\0')
    version, physical_pages, cpus, image_pages, pages, size = struct.unpack_from('<6I', info, 392)
    assert version == 0x030500 and pages == len(slots) and size == PAGE * pages
    meta_pages = pages - image_pages - 1
    pfn_data = b''.join(read_page(image, slot) for slot in slots[1:1+meta_pages])
    pfns = struct.unpack_from(f'<{image_pages}I', pfn_data)
    slot_to_pfn = dict(zip(slots[1+meta_pages:], pfns))
    print(f'Linux 3.5.0 | saved pages {image_pages} | PFN metadata pages {meta_pages}')
    print('Application VA | Snapshot disk slot | PFN | Role')
    for address, role in TARGETS.items():
        file_page = (address - 0x8000) & -PAGE
        pattern = app[file_page:file_page+PAGE]
        matches = [(slot, pfn) for slot,pfn in slot_to_pfn.items()
                   if read_page(image, slot) == pattern]
        if not any(pattern):
            print(f'{address:#010x} | {len(matches)} indistinguishable zero pages | {role}')
            continue
        description = ', '.join(f'{slot:#x} / {pfn:#x}' for slot, pfn in matches) or 'No exact stock page found'
        print(f'{address:#010x} | {description} | {role}')

if __name__ == '__main__':
    with (FACTORY/'stock-img9.raw').open('rb') as source, mmap.mmap(source.fileno(),0,access=mmap.ACCESS_READ) as image:
        audit(image, (FACTORY/'files/di-camera-app').read_bytes())

