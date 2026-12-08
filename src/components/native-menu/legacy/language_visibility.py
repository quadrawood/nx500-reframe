"""Generate an offline NX500 app copy exposing the built-in zh_CN language."""
import argparse
import hashlib
from pathlib import Path
import struct

from elftools.elf.elffile import ELFFile

ADDRESS = 0x31feec
STOCK_APP = "ae44293e969101d1cf0a93cbe9b99f75"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("original", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = bytearray(args.original.read_bytes())
    if hashlib.md5(data).hexdigest() != STOCK_APP:
        raise ValueError("Expected the unmodified NX500 1.12 di-camera-app.")
    with args.original.open("rb") as stream:
        elf = ELFFile(stream)
        text = elf.get_section_by_name(".text")
        offset = ADDRESS - text["sh_addr"] + text["sh_offset"]
    if struct.unpack_from("<I", data, offset)[0] != 0x1a000013:
        raise ValueError("Unexpected stock language-selection instruction.")
    struct.pack_into("<I", data, offset, 0xea000013)
    with args.output.open("xb") as stream:
        stream.write(data)


if __name__ == "__main__":
    main()
