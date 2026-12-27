"""Builds the probe and runs it on this Mac and in a simulator of every iOS that the machine has.

run.py <results folder>
"""

import json
import pathlib
import shutil
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1]).resolve()
PORT = "18121"
BASE = "http://127.0.0.1:" + PORT
APP = "org.example.probe"
LATER = ["rest", "p403", "big403", "same403", "e503", "chunk404", "whole", "new", "r403", "r200", "e416", "wrongstart", "othertotal",
         "e401", "drop", "e204", "short", "shortclose"]
WAYS = ["len/" + one for one in LATER] + [
    "chunked/rest", "chunked/p403", "close/rest", "close/p403", "gzip/rest", "gzip/p403", "tiny/rest", "tiny/p403",
    "e403/rest", "e403attached/rest", "e503/rest", "whole/rest",
    "len/rest/rm", "len/rest/swap", "len/rest/cut", "len/rest/grow", "len/p403/rm", "len/whole/rm",
    "etag/rest", "etag/whole", "modified/rest", "neither/rest",
    "len/part+rest", "len/part+part+rest", "len/part+p403", "len/part+whole", "len/wholepart+rest", "len/slow403+p403",
    "chunked/part+rest", "etag/wholepart+whole"]


def sh(*args, **more):
    return subprocess.run([str(a) for a in args], text=True, capture_output=True, **more)


def ended(log):
    return log.exists() and "\nDONE" in log.read_text(errors="replace")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    print(sh("sw_vers").stdout, sh("xcodebuild", "-version").stdout)
    frameworks = ["-framework", "WebKit", "-framework", "Foundation"]
    flags = ["-std=c++17", "-fobjc-arc", "-O1", "-w"]
    mac = OUT / "probe-mac"
    one = sh("clang++", *flags, "-o", mac, HERE / "probe.mm", *frameworks, "-framework", "AppKit")
    print("mac build", one.returncode, one.stderr[-2000:])
    app = OUT / "probe.app"
    app.mkdir(exist_ok=True)
    shutil.copy(HERE / "Info.plist", app / "Info.plist")
    one = sh("xcrun", "-sdk", "iphonesimulator", "clang++", "-target", "arm64-apple-ios17.0-simulator", *flags, "-o", app / "probe",
             HERE / "probe.mm", *frameworks, "-framework", "UIKit", "-framework", "CoreGraphics")
    print("ios build", one.returncode, one.stderr[-2000:])
    sh("codesign", "-f", "-s", "-", app)

    server = subprocess.Popen([sys.executable, "-I", "-u", str(HERE / "server.py"), PORT], stdout=open(OUT / "server.log", "w"), stderr=subprocess.STDOUT)
    time.sleep(1)
    logs = []
    try:
        log = OUT / "macos.txt"
        with open(log, "w") as out:
            try:
                subprocess.run([str(mac), BASE, *WAYS], stdout=out, stderr=out, timeout=900)
            except subprocess.TimeoutExpired:
                print("macos: did not end")
        logs.append(log)
        for runtime in json.loads(sh("xcrun", "simctl", "list", "runtimes", "-j").stdout)["runtimes"]:
            if not runtime.get("isAvailable") or not runtime["name"].startswith("iOS"):
                continue
            phones = [d["identifier"] for d in runtime.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
            udid = sh("xcrun", "simctl", "create", "probe", phones[-1], runtime["identifier"]).stdout.strip()
            log = OUT / f"ios-{runtime['version']}-{runtime['buildversion']}.txt"
            print(runtime["name"], runtime["buildversion"], phones[-1], udid, flush=True)
            sh("xcrun", "simctl", "bootstatus", udid, "-b", timeout=900)
            print(sh("xcrun", "simctl", "install", udid, app).stderr)
            print(sh("xcrun", "simctl", "launch", "--terminate-running-process", f"--stderr={log}", f"--stdout={log}.out", udid, APP, BASE, *WAYS).stderr)
            until = time.time() + 900
            while time.time() < until and not ended(log):
                time.sleep(2)
            print(log.name, "ended" if ended(log) else "DID NOT END", flush=True)
            sh("xcrun", "simctl", "shutdown", udid)
            sh("xcrun", "simctl", "delete", udid)
            logs.append(log)
    finally:
        server.kill()
    print(sh(sys.executable, "-I", HERE / "table.py", *logs).stdout)


main()
