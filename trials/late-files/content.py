"""What the files hold: numbers that go up, from a start of its own for each name. So a lost, doubled or foreign part shows."""

import functools
import zlib
from array import array


def size(name: str) -> int:
    return 200_000_000 if name.startswith("big") else 400_000


@functools.lru_cache(maxsize=100)
def content(name: str) -> bytes:
    start = zlib.crc32(name.encode()) % (1 << 30)
    return array("I", range(start, start + size(name) // 4)).tobytes()
