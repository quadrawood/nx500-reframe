import io
import shutil
import struct
import sys
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent / "native-tools"))
from ext4 import Volume
from ext4.inode import Inode


extent_open = Inode._open


def open_image_inode(inode, *args, **kwargs):
    if not inode.is_inline or inode.i_size == 0:
        return extent_open(inode, *args, **kwargs)
    if not hasattr(inode, 'opendir') and (inode.i_mode.value & 0xf000) == 0xa000 and inode.i_size <= 60:
        return extent_open(inode, *args, **kwargs)
    size = inode.volume.block_size
    per_block = size // 4
    pointer_format = f'<{per_block}I'
    pointers = struct.unpack('<15I', bytes(inode.i_block))
    remaining = inode.i_size
    output = io.BytesIO()

    def read_tree(block, depth):
        nonlocal remaining
        if not remaining:
            return
        if not block:
            count = min(remaining, size * per_block ** depth)
            output.write(bytes(count))
            remaining -= count
            return
        data = inode.volume.block_read(block)
        if depth:
            for child in struct.unpack(pointer_format, data):
                read_tree(child, depth - 1)
                if not remaining:
                    break
        else:
            count = min(remaining, size)
            output.write(data[:count])
            remaining -= count

    for index, block in enumerate(pointers):
        read_tree(block, max(0, index - 11))
    if remaining:
        raise ValueError('Truncated inode block list')
    output.seek(0)
    return output


Inode._open = open_image_inode


out = Path("work/factory-1.12/files")
out.mkdir(exist_ok=True)
with open("work/factory-1.12/rootfs.img", "rb") as source:
    image = Volume(source)
    for path in sys.argv[1:]:
        try:
            inode = image.inode_at(path)
        except (FileNotFoundError, NotADirectoryError):
            print(f"Missing: {path}")
            continue
        if hasattr(inode, "opendir"):
            print(path, [entry.name_bytes.decode(errors="replace") for entry, _ in inode.opendir()])
        elif hasattr(inode, "readlink"):
            print(path, "link", inode.readlink())
        else:
            target = out / PurePosixPath(path).name
            with inode.open() as member, target.open("wb") as destination:
                remaining = inode.i_size
                while remaining:
                    block = member.read(min(remaining, 1024 * 1024))
                    if not block:
                        raise ValueError(f"Truncated file: {path}")
                    destination.write(block)
                    remaining -= len(block)
            print(path, target.stat().st_size)
