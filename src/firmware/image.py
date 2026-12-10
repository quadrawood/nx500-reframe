"""Verify, reconstruct, and assemble Samsung NX500 update images."""
import hashlib
import io
from pathlib import Path
import re
import shutil
import struct
import subprocess
import zlib
from zipfile import ZipFile

from slp_tool import build, crc_jamcrc, parse

STOCK_SHA = "f4c238e811970cf858b5d734119477ea191d35cd29d9f84b584157ecfc4ee997"
RELEASE_VERSION = "1.58"
RELEASE_SHA = "5191ebf3e1e9d0ec3c25f80a5537e9e7f9dfc80f050e78853e327de95cac4cc9"
P7_SHA = "0d6bb5f66479d3e25ab90d600d904d166a482c4429a149b3afe0b4857f3860ff"
PATCH = Path(__file__).resolve().parent / "nx500-reframe-v158.zst"
APP = "/usr/apps/com.samsung.di-camera-app/bin/di-camera-app"
STOCK_LIBRARIES = (
    "/lib/ld-2.13.so", "/lib/libc-2.13.so", "/lib/libdl-2.13.so",
    "/lib/librt-2.13.so", "/lib/libm-2.13.so",
    "/usr/lib/libX11.so.6.3.0", "/usr/lib/libXtst.so.6.1.0",
)


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(chunk)
    return sha.hexdigest()


def read_image(path, version, expected_sha=None):
    if expected_sha and digest(path) != expected_sha:
        raise ValueError(f"Unexpected SHA-256 for NX500 {version}: {path}")
    meta, parts = parse(path, verbose=False)
    if meta["version"] != version or meta["project"] != "NX500" or len(parts) != 10:
        raise ValueError(f"Unexpected NX500 SLP header: {path}")
    end = 304
    for part in parts:
        if part["img_offset"] != end or crc_jamcrc(part["data"]) != part["crc32"]:
            raise ValueError(f"Invalid bounds or JAMCRC for SLP[{part['idx']}] in {path}")
        end += part["img_len"]
    if end != path.stat().st_size:
        raise ValueError(f"SLP partition lengths do not match file size: {path}")
    return meta, parts


def firmware_file(source, scratch):
    if source.suffix.lower() != ".zip":
        return source
    image = scratch / "factory.bin"
    with ZipFile(source) as archive:
        names = [name for name in archive.namelist() if Path(name).name.lower() == "nx500.bin"]
        if len(names) != 1:
            raise ValueError("Firmware ZIP must contain exactly one nx500.bin.")
        with archive.open(names[0]) as member, image.open("wb") as target:
            shutil.copyfileobj(member, target)
    return image


def release_image(stock, output, zstd):
    if digest(stock) != STOCK_SHA:
        raise ValueError(f"Input must be the unmodified Samsung NX500 1.12 image: {stock}")
    subprocess.run([zstd, "-d", "-q", "--memory=512MB", f"--patch-from={stock}",
                    PATCH, "-o", output], check=True)
    return read_image(output, RELEASE_VERSION, RELEASE_SHA)


def exact_read(stream, size):
    chunk = stream.read(size)
    if len(chunk) != size:
        raise ValueError("Truncated NX500 lzop stream")
    return chunk


def lzop_header(stream):
    prefix = exact_read(stream, 34)
    if prefix[:9] != b"\x89LZO\0\r\n\x1a\n" or prefix[15:21] != b"\x02\x01\x03\0\0\r":
        raise ValueError("Unexpected NX500 rootfs lzop header")
    name = exact_read(stream, prefix[-1])
    checksum = exact_read(stream, 4)
    if zlib.adler32(prefix[9:] + name) != struct.unpack(">I", checksum)[0]:
        raise ValueError("NX500 lzop header checksum mismatch")
    return prefix + name + checksum


def blocks(stream):
    import lzokay

    while True:
        size, = struct.unpack(">I", exact_read(stream, 4))
        if not size:
            if stream.read(1):
                raise ValueError("Unexpected trailing bytes in NX500 rootfs")
            return
        header = exact_read(stream, 8)
        packed, checksum = struct.unpack(">II", header)
        if not 0 < packed <= size <= 64 * 1024 * 1024:
            raise ValueError("Unexpected NX500 lzop block length")
        data = exact_read(stream, packed)
        decoded = data if packed == size else lzokay.decompress(data, size)
        if len(decoded) != size or zlib.adler32(decoded) != checksum:
            raise ValueError("NX500 lzop block checksum mismatch")
        yield decoded, header + data


def unpack_rootfs(payload, path):
    with io.BytesIO(payload) as stream, path.open("wb") as target:
        lzop_header(stream)
        for decoded, _ in blocks(stream):
            target.write(decoded)


def repack_rootfs(payload, path):
    import lzokay

    with io.BytesIO(payload) as stream, io.BytesIO() as target, path.open("rb") as source:
        target.write(lzop_header(stream))
        for before, original in blocks(stream):
            after = exact_read(source, len(before))
            target.write(struct.pack(">I", len(after)))
            if before == after:
                target.write(original)
                continue
            packed = lzokay.compress(after)
            data = packed if len(packed) < len(after) else after
            target.write(struct.pack(">II", len(data), zlib.adler32(after)))
            target.write(data)
        if source.read(1):
            raise ValueError("Modified rootfs has a different uncompressed size")
        target.write(bytes(4))
        return target.getvalue()


def debugfs_read(debugfs, root, command):
    result = subprocess.run([debugfs, "-R", command, root.name], cwd=root.parent,
                            capture_output=True, text=True, check=True)
    return result.stdout


def dump_member(debugfs, root, member, target):
    target.parent.mkdir(exist_ok=True)
    if target.exists():
        raise FileExistsError(target)
    relative = target.relative_to(root.parent).as_posix()
    debugfs_read(debugfs, root, f"dump {member} {relative}")
    if not target.is_file() or not target.stat().st_size:
        raise ValueError(f"Missing or empty rootfs member: {member}")


def attributes(debugfs, root, member):
    info = debugfs_read(debugfs, root, f"stat {member}")
    access = re.search(r"Type: regular\s+Mode:\s+([0-7]+)", info)
    owner = re.search(r"User:\s+(\d+)\s+Group:\s+(\d+)", info)
    labels = dict(re.findall(r'(security\.SMACK64(?:EXEC)?) \(1\) = "(_)"',
                             debugfs_read(debugfs, root, f"ea_list {member}")))
    if not access or not owner or "security.SMACK64" not in labels:
        raise ValueError(f"Unexpected NX500 rootfs inode or labels: {member}")
    return access[1], owner[1], owner[2], labels


def install_files(debugfs, e2fsck, root, replacements):
    plan = root.parent / "replace.debugfs"
    commands = []
    original = {}
    for index, (member, source) in enumerate(replacements.items()):
        original[member] = attributes(debugfs, root, member)
        mode, uid, gid, labels = original[member]
        name = f"file-{index:02d}"
        shutil.copyfile(source, root.parent / name)
        parent, filename = member.rsplit("/", 1)
        file_mode = 0o100000 | int(mode, 8)
        commands.extend((f"cd {parent}", f"rm {filename}", f"write {name} {filename}",
                         f"set_inode_field {filename} mode 0{file_mode:o}",
                         f"set_inode_field {filename} uid {uid}", f"set_inode_field {filename} gid {gid}"))
        commands.extend(f"ea_set {filename} {key} {value}" for key, value in labels.items())
    plan.write_bytes(("\n".join(commands) + "\n").encode("ascii"))
    subprocess.run([debugfs, "-w", "-f", plan.name, root.name], cwd=root.parent, check=True)
    subprocess.run([e2fsck, "-fn", root.name], cwd=root.parent, check=True)
    return original


def make_candidate(base, version, root, p7, output):
    meta, before = base
    target = list(before)
    if p7 is not None:
        if len(p7) != before[5]["img_len"]:
            raise ValueError("Candidate P7 must preserve release segment length.")
        target[5] = dict(before[5], data=p7)
    target[6] = dict(before[6], data=repack_rootfs(before[6]["data"], root))
    _, warnings = build(dict(meta, version=version), target, output, write=True)
    if warnings:
        raise ValueError(f"Unexpected SLP packaging warnings: {warnings}")
    _, actual = read_image(output, version)
    if any(a["data"] != b["data"] for a, b in zip(target, actual)):
        raise ValueError("Final SLP data differs from the assembled partitions")
    return actual[6]["data"]
