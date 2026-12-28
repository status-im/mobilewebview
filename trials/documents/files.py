# Files of every kind that a view may show: files.py <folder>
import base64, pathlib, struct, sys, zlib

folder = pathlib.Path(sys.argv[1])
folder.mkdir(parents=True, exist_ok=True)


def chunk(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


rows = b"".join(b"\0" + b"\x20\xc0\x20" * 64 for _ in range(64))
samples = b"\x80" * 8000
drawing = b"0 0.8 0 rg 0 0 200 200 re f"
files = {
    "page.html": b"<body style='background: #20c020'>page<img src='page.html'>",
    "picture.png": b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 64, 64, 8, 2, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""),
    "drawing.svg": b"<svg xmlns='http://www.w3.org/2000/svg' width='200' height='200'><rect width='200' height='200' fill='#20c020'/></svg>",
    "sound.wav": b"RIFF" + struct.pack("<I", 36 + len(samples)) + b"WAVEfmt "
    + struct.pack("<IHHIIHH", 16, 1, 1, 8000, 8000, 1, 8) + b"data" + struct.pack("<I", len(samples)) + samples,
    "notes.txt": b"notes",
    "data.json": b'{"a": 1}',
    "feed.xml": b"<?xml version='1.0'?><feed><item>one</item></feed>",
    "page.pdf": b"%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n"
    b"3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 200 200]/Contents 4 0 R>>endobj\n"
    b"4 0 obj<</Length " + str(len(drawing)).encode() + b">>stream\n" + drawing + b"\nendstream endobj\n"
    b"trailer<</Root 1 0 R>>\n%%EOF\n",
}
for name, content in files.items():
    (folder / name).write_bytes(content)
