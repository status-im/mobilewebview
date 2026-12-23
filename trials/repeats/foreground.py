"""Whose window is in front after the test-app has started in the background, or in the foreground."""

import ctypes
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "test-app" / "e2e"))

from testapp import App

user32 = ctypes.windll.user32
OTHER = (
    "Add-Type -AssemblyName System.Windows.Forms; "
    "$form = New-Object System.Windows.Forms.Form -Property @{Text = 'other'; Left = 0; Top = 0}; "
    "$form.Add_Shown({ $form.Activate() }); [System.Windows.Forms.Application]::Run($form)"
)


def in_front() -> str:
    title = ctypes.create_unicode_buffer(200)
    user32.GetWindowTextW(user32.GetForegroundWindow(), title, 200)
    return title.value


program, results = Path(sys.argv[1]), Path(sys.argv[2])
results.mkdir(parents=True, exist_ok=True)
for in_foreground in (False, True, False, True):
    other = subprocess.Popen(["powershell", "-NoProfile", "-Command", OTHER])
    time.sleep(6)
    before = in_front()
    app = App(program, results / "foreground.log", in_foreground=in_foreground)
    time.sleep(1)
    started = in_front()
    app.open("navigation")
    app.go("/page/One")
    time.sleep(1)
    window = app.state()["window"]
    print(f"FRONT in_foreground={in_foreground}: before {before!r}, started {started!r}, with a page {in_front()!r}; window {window}", flush=True)
    app.kill()
    other.kill()
    time.sleep(1)
