"""Extend an NDK test library's DT_STRSZ to include one nonzero trailer."""
from pathlib import Path
import struct
import sys


def pad(image):
    if image[:6] != b"\x7fELF\x02\x01":
        raise ValueError("expected little-endian ELF64")
    phoff, = struct.unpack_from("<Q", image, 32)
    size, count = struct.unpack_from("<HH", image, 54)
    headers = [struct.unpack_from("<II6Q", image, phoff + i * size) for i in range(count)]
    _, _, offset, _, _, length, _, _ = next(h for h in headers if h[0] == 2)
    tags = {}
    for at in range(offset, offset + length, 16):
        key, value = struct.unpack_from("<QQ", image, at)
        if not key:
            break
        tags[key] = at + 8, value
    addr = tags[5][1]  # DT_STRTAB
    field, n = tags[10]  # DT_STRSZ
    load = next(h for h in headers if h[0] == 1 and h[3] <= addr < h[3] + h[5])
    start = load[2] + addr - load[3]
    if not n or image[start + n - 1]:
        raise ValueError("expected a terminated string table")
    end = next(i for i in range(start + n, load[2] + load[5]) if image[i])
    struct.pack_into("<Q", image, field, end + 1 - start)


if __name__ == "__main__":
    target = Path(sys.argv[1])
    data = bytearray(target.read_bytes())
    pad(data)
    target.write_bytes(data)
