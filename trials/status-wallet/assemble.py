"""Puts the stand together from its own files and those of status-app.

assemble.py webengine <ui/app/AppLayouts/Browser of status-app> <new folder>
assemble.py mobilewebview <ui/app/AppLayouts/Browser of status-app> <clone of mobilewebview: its test-app becomes the stand>
ROUNDS in the environment: how many times each kind of visit takes its turn. ONLY: how the names of the kinds begin.
"""

import os
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).parent
engine, browser, target = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])

folder = target if engine == "webengine" else target / "test-app/qml"
folder.mkdir(parents=True, exist_ok=True)
for name in ("Plan.js", "probe.js"):
    shutil.copy(HERE / name, folder)
if only := os.environ.get("ONLY"):
    plan = folder / "Plan.js"
    text = plan.read_text(encoding="utf-8")
    assert text.count('const ONLY = ""\n') == 1
    plan.write_text(text.replace('const ONLY = ""\n', f'const ONLY = "{only}"\n'), encoding="utf-8", newline="\n")
shutil.copy(HERE / "Stand.qml", folder / ("Stand.qml" if engine == "webengine" else "main.qml"))
shutil.copy(HERE / engine / "Engine.qml", folder)
if rounds := os.environ.get("ROUNDS"):
    plan = folder / "Plan.js"
    text = plan.read_text(encoding="utf-8")
    assert text.count("const ROUNDS = 20\n") == 1
    plan.write_text(text.replace("const ROUNDS = 20\n", f"const ROUNDS = {rounds}\n"), encoding="utf-8", newline="\n")
# BrowserConfig.qml needs the rest of status-app. The stand has its list of scripts.
shutil.copytree(browser / "provider", folder / "provider", ignore=shutil.ignore_patterns("BrowserConfig.qml"))
(folder / "adapters").mkdir()
shutil.copy(browser / "adapters/UserAgentUtils.js", folder / "adapters")

if engine == "mobilewebview":
    app = target / "test-app"
    added = [folder / name for name in ("Engine.qml", "Plan.js", "probe.js")]
    added += [file for part in ("provider", "adapters") for file in sorted((folder / part).rglob("*")) if file.is_file()]
    listed = "".join(f"        {file.relative_to(app).as_posix()}\n" for file in added)
    cmake = app / "CMakeLists.txt"
    text = cmake.read_text(encoding="utf-8")
    assert text.count("    RESOURCES\n") == 1
    cmake.write_text(text.replace("    RESOURCES\n", "    RESOURCES\n" + listed), encoding="utf-8", newline="\n")
