#!/bin/bash
# What a zoom does on every iOS that this Mac has.
here=$(cd "$(dirname "$0")" && pwd)
limited() { # <seconds> <command...>
    perl -e 'alarm shift; exec @ARGV' "$@"
}
mkdir -p Zoom.app results
xcrun -sdk iphonesimulator clang -arch arm64 -mios-simulator-version-min=16.0 -fobjc-arc -Wall \
    -framework UIKit -framework WebKit -framework Foundation -framework CoreGraphics "$here/main.m" -o Zoom.app/Zoom || exit 1
plutil -create xml1 Zoom.app/Info.plist
for one in CFBundleIdentifier=org.example.zoom CFBundleExecutable=Zoom CFBundleName=Zoom CFBundleVersion=1 \
    CFBundleShortVersionString=1 CFBundlePackageType=APPL MinimumOSVersion=16.0; do
    plutil -insert "${one%%=*}" -string "${one#*=}" Zoom.app/Info.plist
done
plutil -insert UILaunchScreen -dictionary Zoom.app/Info.plist
codesign -s - Zoom.app
limited 300 xcrun simctl list runtimes -j | python3 -c '
import json, sys
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS":
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        print(one["identifier"], one["version"], phones[-1])
' > runtimes.txt
cat runtimes.txt
while read -r runtime version type; do
    phone=$(limited 300 xcrun simctl create probe "$type" "$runtime") || continue
    limited 600 xcrun simctl bootstatus "$phone" -b > /dev/null || echo "slow to boot"
    limited 180 xcrun simctl install "$phone" Zoom.app
    out="$PWD/results/$version.txt"
    for _ in 1 2; do # the first pages of a fresh simulator are slow
        : > "$out"
        pid=$(limited 180 xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" org.example.zoom | sed 's/.*: //')
        for _ in $(seq 100); do
            sleep 3
            grep -q DONE "$out" && break
            kill -0 "$pid" 2> /dev/null || break
        done
        grep -q DONE "$out" && break
    done
    cat "$out"
    grep -q DONE "$out" || { echo "DID NOT END on $version"; limited 100 xcrun simctl spawn "$phone" log show --last 3m --style compact --predicate 'process CONTAINS "WebContent" OR process == "Zoom"' | grep -iE 'crash|terminat|fault|error' | tail -40 | cut -c1-300; }
    limited 120 xcrun simctl shutdown "$phone"
    limited 120 xcrun simctl delete "$phone"
done < runtimes.txt
for one in "$HOME"/Library/Logs/DiagnosticReports/*WebContent*.ips; do
    [ -f "$one" ] && { echo "CRASH $one"; head -c 3000 "$one"; echo; }
done
exit 0
