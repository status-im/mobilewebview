"""Puts the stand together: the files of status-app as they are, before the repair and after it.

assemble.py <status-app before> <status-app after> <address of server.py as the stand sees it> <clone of mobilewebview>
"""

import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).parent
before, after, server, clone = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
browser = "ui/app/AppLayouts/Browser"
app = clone / "test-app"
root = app / "stand"
root.mkdir()

for name, tree in (("before", before), ("after", after)):
    (root / name).mkdir()
    for file in ("DownloadsStore.qml", "DownloadRecord.qml"):
        shutil.copy(tree / browser / "stores" / file, root / name)

# What the two files import. The stand sets everything that they take from there, but for the numbers of the states.
for module in ("StatusQ", "StatusQ.Core", "StatusQ.Core.Utils", "StatusQ.Internal", "utils"):
    folder = root / module.replace(".", "/")
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "qmldir").write_text(f"module {module}\nNothing 1.0 Nothing.qml\n", encoding="utf-8")
    (folder / "Nothing.qml").write_text("import QtQml\n\nQtObject {}\n", encoding="utf-8")
adapters = root / "AppLayouts/Browser/adapters"
adapters.mkdir(parents=True)
states = re.search(r"    enum DownloadState \{.*?\n    \}\n", (after / browser / "adapters/AbstractWebView.qml").read_text(encoding="utf-8"), re.S)
(adapters / "AbstractWebView.qml").write_text("import QtQuick\n\nItem {\n" + states[0] + "}\n", encoding="utf-8")
(adapters / "qmldir").write_text("module AppLayouts.Browser.adapters\nAbstractWebView 1.0 AbstractWebView.qml\n", encoding="utf-8")

shutil.copy(HERE / "Stand.qml", app / "qml/main.qml")
(app / "qml/Server.js").write_text(f'.pragma library\n\nconst base = "{server}"\n', encoding="utf-8")

cmake = app / "CMakeLists.txt"
text = cmake.read_text(encoding="utf-8")
assert text.count("    RESOURCES\n") == 1
text = text.replace("    RESOURCES\n", "    RESOURCES\n        qml/Server.js\n")
files = "".join(f"    stand/{file.relative_to(root).as_posix()}\n" for file in sorted(root.rglob("*")) if file.is_file())
text += f'\nqt_add_resources(MobileWebViewTest stand PREFIX "/" BASE stand FILES\n{files})\n'
cmake.write_text(text, encoding="utf-8", newline="\n")

# The server speaks plain http.
manifest = app / "android/AndroidManifest.xml"
text = manifest.read_text(encoding="utf-8")
assert text.count('android:hardwareAccelerated="true"') == 1
manifest.write_text(text.replace('android:hardwareAccelerated="true"', 'android:hardwareAccelerated="true"\n        android:usesCleartextTraffic="true"'), encoding="utf-8")
plist = app / "ios/Info.plist.in"
text = plist.read_text(encoding="utf-8")
assert text.count("    <key>LSRequiresIPhoneOS</key>\n") == 1
plist.write_text(text.replace("    <key>LSRequiresIPhoneOS</key>\n", "    <key>NSAppTransportSecurity</key>\n    <dict><key>NSAllowsArbitraryLoads</key><true/></dict>\n\n    <key>LSRequiresIPhoneOS</key>\n"), encoding="utf-8")
