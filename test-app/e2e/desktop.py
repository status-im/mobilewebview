"""The screen, the mouse and the keyboard of this machine."""

from __future__ import annotations

import ctypes
import sys
import time
from typing import Any

from PIL import Image, ImageGrab
from testapp import Colour

# Between two actions of a person.
PAUSE = 0.05


def picture_of_screen() -> Image.Image:
    return ImageGrab.grab().convert("RGB")


if sys.platform == "darwin":

    class _Point(ctypes.Structure):
        _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double)]

    _os = ctypes.CDLL("/System/Library/Frameworks/ApplicationServices.framework/ApplicationServices")
    _os.CGEventCreateMouseEvent.restype = ctypes.c_void_p
    _os.CGEventCreateMouseEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint32, _Point, ctypes.c_uint32]
    _os.CGEventCreateKeyboardEvent.restype = ctypes.c_void_p
    _os.CGEventCreateKeyboardEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint16, ctypes.c_bool]
    _os.CGEventKeyboardSetUnicodeString.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_wchar_p]
    _os.CGEventPost.argtypes = [ctypes.c_uint32, ctypes.c_void_p]
    _os.CFRelease.argtypes = [ctypes.c_void_p]

    def _post(event: int) -> None:
        _os.CGEventPost(0, event)
        _os.CFRelease(event)
        time.sleep(PAUSE)

    def _click(x: float, y: float) -> None:
        for kind in (5, 1, 2):  # moved, left button down, up
            _post(_os.CGEventCreateMouseEvent(None, kind, _Point(x, y), 0))

    def _type(character: str) -> None:
        units = character.encode("utf-16-le") + b"\0\0"
        text = ctypes.cast(ctypes.create_string_buffer(units), ctypes.c_wchar_p)
        for down in (True, False):
            event = _os.CGEventCreateKeyboardEvent(None, 0, down)
            _os.CGEventKeyboardSetUnicodeString(event, len(units) // 2 - 1, text)
            _post(event)

elif sys.platform == "win32":
    _os = ctypes.windll.user32
    ctypes.windll.shcore.SetProcessDpiAwareness(2)

    def _click(x: float, y: float) -> None:
        _os.SetCursorPos(int(x), int(y))
        time.sleep(PAUSE)
        for kind in (2, 4):  # left button down, up
            _os.mouse_event(kind, 0, 0, 0, 0)
            time.sleep(PAUSE)

    def _type(character: str) -> None:
        code = _os.VkKeyScanW(ctypes.c_wchar(character))
        keys = [0x10] * (code >> 8 & 1) + [code & 0xFF]  # shift, the key
        for key in keys:
            _os.keybd_event(key, 0, 0, 0)
        for key in reversed(keys):
            _os.keybd_event(key, 0, 2, 0)
        time.sleep(PAUSE)


def pixel(place: dict[str, Any], x: float, y: float, scale: float) -> tuple[int, int]:
    """The pixel at this part of the width and height of a place."""
    return (
        int((place["x"] + place["width"] * x) * scale),
        int((place["y"] + place["height"] * y) * scale),
    )


class Desktop:
    """Places are those of the control API: logical pixels of the whole screen."""

    def __init__(self, scale: float) -> None:
        self._scale = scale
        # A mouse of macOS knows logical pixels, the one of Windows those of the screen.
        self._mouse_scale = 1.0 if sys.platform == "darwin" else scale

    def click(self, place: dict[str, Any], x: float = 0.5, y: float = 0.5) -> None:
        """Clicks into a place, at this part of its width and height."""
        _click(*pixel(place, x, y, self._mouse_scale))

    def type(self, text: str) -> None:
        for character in text:
            _type(character)

    def is_empty(self, place: dict[str, Any]) -> bool:
        """Whether the screen shows one colour in the whole place."""
        picture = picture_of_screen().crop(pixel(place, 0, 0, self._scale) + pixel(place, 1, 1, self._scale))
        return picture.getcolors(1) is not None

    def colours(self, place: dict[str, Any], points: list[tuple[float, float]]) -> list[Colour]:
        """What the screen shows in and around a place, at these parts of its width and height."""
        picture = picture_of_screen()
        return [picture.getpixel(pixel(place, x, y, self._scale)) for x, y in points]
