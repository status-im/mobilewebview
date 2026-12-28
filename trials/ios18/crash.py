"""Prints why a program has crashed, from the report of the system."""

import json
import sys
from pathlib import Path

report = json.loads(Path(sys.argv[1]).read_text().split("\n", 1)[1])
images = report["usedImages"]
print(report.get("procName"), report.get("exception"), report.get("termination"))
print(json.dumps(report.get("asi")), json.dumps(report.get("lastExceptionBacktrace", []))[:200])
for thread in report["threads"]:
    if thread.get("triggered"):
        for frame in thread["frames"][:45]:
            print("   ", images[frame["imageIndex"]].get("name"), frame.get("symbol"), frame.get("symbolLocation"))
