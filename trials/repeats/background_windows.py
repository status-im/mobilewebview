"""Runs the scenarios as a person does, and watches whose window is in front meanwhile."""

import collections
import ctypes
import subprocess
import sys
import time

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


other = subprocess.Popen(["powershell", "-NoProfile", "-Command", OTHER])
time.sleep(6)
seen = collections.Counter()
tests = subprocess.Popen(["uv", "run", "pytest", f"--app={sys.argv[1]}", f"--results={sys.argv[2]}"])
while tests.poll() is None:
    seen[in_front()] += 1
    time.sleep(0.2)
print(f"FRONT while the scenarios ran: {dict(seen)}; pytest gave {tests.returncode}", flush=True)
other.kill()
