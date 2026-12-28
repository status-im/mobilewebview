"""Which resume data let WebKit go on with a download after its second pause.

run.py <results folder> [iOS version to run in, all that are here by default] ...

Runs the probe on this Mac and in a simulator of every iOS, then prints what WebKit asked for and what file came out.
"""

import json
import pathlib
import shutil
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
OUT = pathlib.Path(sys.argv[1]).resolve()
ONLY = sys.argv[2:]
PORT = "18121"
BASE = "http://127.0.0.1:" + PORT
APP = "org.example.probe"
WAYS = ["len/part+rest", "len/part+part+rest", "len/part+part+part+rest", "chunked/part+rest", "chunked/part+part+rest",
        "modified/part+rest", "len/part+whole", "len/part+p403", "len/wholepart+rest", "len/wholepart+part+rest",
        "etag/wholepart+whole", "none/part+rest", "tiny/part+rest", "len/silent+rest", "len/hold+rest",
        "len/part+silent+rest", "len/part+hold+rest"]
MODES = ["newest", "first", "cut"]
RUNS = ["len/part+part+rest/dump/newest"] + [way + "/-/" + mode for mode in MODES for way in WAYS]


def sh(*args, **more):
    return subprocess.run([str(a) for a in args], text=True, capture_output=True, **more)


def ended(log):
    return log.exists() and "\nDONE" in log.read_text(errors="replace")


def serve(name):
    server = subprocess.Popen([sys.executable, "-I", "-u", str(HERE / "server.py"), PORT],
                              stdout=open(OUT / (name + ".server.log"), "w"), stderr=subprocess.STDOUT)
    time.sleep(1)
    return server


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    print(sh("sw_vers").stdout, sh("xcodebuild", "-version").stdout)
    frameworks = ["-framework", "WebKit", "-framework", "Foundation"]
    flags = ["-std=c++17", "-fobjc-arc", "-O1", "-w"]
    mac = OUT / "probe-mac"
    one = sh("clang++", *flags, "-o", mac, HERE / "probe.mm", *frameworks, "-framework", "AppKit")
    print("mac build", one.returncode, one.stderr[-3000:])
    app = OUT / "probe.app"
    app.mkdir(exist_ok=True)
    shutil.copy(HERE / "Info.plist", app / "Info.plist")
    one = sh("xcrun", "-sdk", "iphonesimulator", "clang++", "-target", "arm64-apple-ios17.0-simulator", *flags, "-o", app / "probe",
             HERE / "probe.mm", *frameworks, "-framework", "UIKit", "-framework", "CoreGraphics")
    print("ios build", one.returncode, one.stderr[-3000:], flush=True)
    sh("codesign", "-f", "-s", "-", app)

    names = []
    if not ONLY:
        name = "macos-" + sh("sw_vers", "-productVersion").stdout.strip()
        server = serve(name)
        with open(OUT / (name + ".txt"), "w") as out:
            try:
                subprocess.run([str(mac), BASE, *RUNS], stdout=out, stderr=out, timeout=900)
            except subprocess.TimeoutExpired:
                print("macos: did not end")
        server.kill()
        names.append(name)
    for runtime in json.loads(sh("xcrun", "simctl", "list", "runtimes", "-j").stdout)["runtimes"]:
        if not runtime.get("isAvailable") or not runtime["name"].startswith("iOS"):
            continue
        if ONLY and not any(runtime["version"].startswith(one) for one in ONLY):
            continue
        phones = [d["identifier"] for d in runtime.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        udid = sh("xcrun", "simctl", "create", "probe", phones[-1], runtime["identifier"]).stdout.strip()
        name = f"ios-{runtime['version']}-{runtime['buildversion']}"
        log = OUT / (name + ".txt")
        print(runtime["name"], runtime["buildversion"], phones[-1], udid, flush=True)
        try:
            sh("xcrun", "simctl", "bootstatus", udid, "-b", timeout=900)
            server = serve(name)
            print(sh("xcrun", "simctl", "install", udid, app).stderr)
            print(sh("xcrun", "simctl", "launch", "--terminate-running-process", f"--stderr={log}", f"--stdout={log}.out",
                     udid, APP, BASE, *RUNS).stderr)
            until = time.time() + 1200
            while time.time() < until and not ended(log):
                time.sleep(2)
            print(name, "ended" if ended(log) else "DID NOT END", flush=True)
            server.kill()
            names.append(name)
        except subprocess.TimeoutExpired:
            print(name, "did not boot")
        sh("xcrun", "simctl", "shutdown", udid)
        sh("xcrun", "simctl", "delete", udid)
    print(sh(sys.executable, "-I", HERE / "table.py", OUT, *names).stdout)


main()
