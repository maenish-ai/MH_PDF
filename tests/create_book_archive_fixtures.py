"""Deterministic, non-private ZIP inputs for the native archive smoke test."""
import pathlib
import stat
import struct
import sys
import zipfile
import zlib

def png(width, height, spread=False):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))
    row = b"\x00" + b"".join(
        b"\xff\x00\x00" if not spread or x < width // 2 else b"\x00\x00\xff"
        for x in range(width))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(row * height))
            + chunk(b"IEND", b""))

def main(folder):
    folder.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(folder / "valid.zip", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("book/page10.png", png(120, 40, True))
        z.writestr("book/page2.png", png(80, 80))
        z.writestr("book/readme.txt", "Synthetic fixture")
    with zipfile.ZipFile(folder / "traversal.zip", "w") as z:
        z.writestr("../outside.png", png(80, 80))
    with zipfile.ZipFile(folder / "bomb.zip", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("page.png", b"\x00" * (2 * 1024 * 1024))
    with zipfile.ZipFile(folder / "symlink.zip", "w") as z:
        link = zipfile.ZipInfo("page.png")
        link.create_system = 3
        link.external_attr = (stat.S_IFLNK | 0o777) << 16
        z.writestr(link, "../../target.png")
    # A valid large-dimension PNG, generated in bounded memory. The ZIP stores
    # it without compression so only the image pixel budget rejects it.
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))
    width, height = 8001, 8000
    compressor = zlib.compressobj()
    row = b"\x00" + b"\xff" * width * 3
    parts = [compressor.compress(row) for _ in range(height)]
    parts.append(compressor.flush())
    large_png = (b"\x89PNG\r\n\x1a\n"
                 + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                 + chunk(b"IDAT", b"".join(parts)) + chunk(b"IEND", b""))
    with zipfile.ZipFile(folder / "oversized.zip", "w", zipfile.ZIP_STORED) as z:
        z.writestr("page1.png", png(80, 80))
        z.writestr("page2.png", large_png)
    path = folder / "badcrc.zip"
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as z:
        z.writestr("page.png", png(80, 80))
    data = bytearray(path.read_bytes())
    name_length, extra_length = struct.unpack_from("<HH", data, 26)
    data[30 + name_length + extra_length + 10] ^= 1
    path.write_bytes(data)
    # Additional rejection cases exercised by the native archive smoke test.
    cases = {
        "format-mismatch.zip": [("page.jpg", png(80, 80))],
        "truncated-image.zip": [("page.png", png(80, 80)[:33])],
        "case-collision.zip": [("Page.png", png(80, 80)), ("page.png", png(80, 80))],
        "unicode-collision.zip": [("caf\u00e9.png", png(80, 80)), ("cafe\u0301.png", png(80, 80))],
        "trailing-dot.zip": [("book./page.png", png(80, 80))],
        "trailing-space.zip": [("book /page.png", png(80, 80))],
        "control-name.zip": [("book\x7f/page.png", png(80, 80))],
        "late-invalid.zip": [("page1.png", png(80, 80)), ("page2.png", png(80, 80)[:33])],
    }
    for name, entries in cases.items():
        with zipfile.ZipFile(folder / name, "w", zipfile.ZIP_STORED) as z:
            for entry, content in entries:
                z.writestr(entry, content)

if __name__ == "__main__":
    main(pathlib.Path(sys.argv[1]))
