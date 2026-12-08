import ctypes
import struct
import sys
import zlib
from pathlib import Path


source, target = map(Path, sys.argv[1:3])
lib = ctypes.CDLL(sys.argv[3])
unpack = lib.lzo1x_decompress_safe
unpack.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p,
                   ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p]
unpack.restype = ctypes.c_int


def read(stream, length):
    data = stream.read(length)
    if len(data) != length:
        raise ValueError("Truncated lzop image")
    return data


def number(stream):
    return struct.unpack(">I", read(stream, 4))[0]


with source.open("rb") as stream, target.open("wb") as image:
    if read(stream, 9) != b"\x89LZO\0\r\n\x1a\n":
        raise ValueError("Unexpected lzop magic")
    prefix = read(stream, 24)
    version, _, _, method, _, flags = struct.unpack_from(">HHHBBI", prefix)
    if version < 0x0940 or method not in (1, 2, 3) or flags & 0x00ffffff != 0x0d:
        raise ValueError(f"Unsupported lzop header: {version:x}, {method}, {flags:x}")
    header = prefix + read(stream, 1)
    header += read(stream, header[-1])
    if number(stream) != zlib.adler32(header):
        raise ValueError("Lzop header Adler-32 mismatch")
    while True:
        size = number(stream)
        if size == 0:
            break
        packed = number(stream)
        if not 0 < packed <= size <= 64 * 1024 * 1024:
            raise ValueError("Unexpected lzop block length")
        checksum = number(stream)
        data = read(stream, packed)
        if packed < size:
            output = ctypes.create_string_buffer(size)
            output_size = ctypes.c_size_t(size)
            if unpack(data, packed, output, ctypes.byref(output_size), None) or output_size.value != size:
                raise ValueError("Invalid compressed LZO block")
            data = output.raw
        if zlib.adler32(data) != checksum:
            raise ValueError("Lzop block Adler-32 mismatch")
        image.write(data)
    if stream.read(1):
        raise ValueError("Unexpected bytes after lzop terminator")
    print(f"Extracted and verified {image.tell()} bytes to {target}")
