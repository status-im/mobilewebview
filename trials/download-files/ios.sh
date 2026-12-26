#!/bin/bash
# Runs the tests in a new simulator of every major iOS that this machine has.
# ios.sh <folder for results> <app with the repair> <app without it> <times>
results=$1 new=$2 old=$3 times=$4
mkdir -p "$results"
id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$new/Info.plist")

run() { # <file for the output> <arguments of the tests...>
    local out="$PWD/$results/$1" pid
    shift
    : > "$out"
    pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_NSZombieEnabled=YES \
        xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" "$id" -maxwarnings 0 "$@" | sed 's/.*: //')
    for _ in $(seq 200); do
        sleep 3
        grep -q Totals: "$out" && break
        kill -0 "$pid" 2> /dev/null || { echo "   the process is gone"; break; }
    done
    echo "   $(grep Totals: "$out" || echo "did not end")"
    grep -A 2 -E '^FAIL|^SKIP|Received signal' "$out" | cut -c1-200
    grep -o -E '\*\*\* [-+]\[[^]]*\]: message.*' "$out" | sort | uniq -c | head -5
}

xcrun simctl list runtimes -j | python3 -c '
import json, sys
last = {}
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS":
        number = tuple(int(x) for x in one["version"].split("."))
        if number > last.get(number[0], ((0,), ""))[0]:
            last[number[0]] = (number, one["identifier"])
for major in sorted(last):
    print(last[major][1])
' > runtimes.txt
cat runtimes.txt
while read -r runtime; do
    phone=$(xcrun simctl create probe com.apple.CoreSimulator.SimDeviceType.iPhone-16 "$runtime") || continue
    xcrun simctl boot "$phone"
    xcrun simctl bootstatus "$phone" -b > /dev/null
    name=${runtime##*.}
    xcrun simctl install "$phone" "$new"
    for n in $(seq "$times"); do
        echo "== $name, with the repair, run $n"
        run "$name-$n.txt"
    done
    xcrun simctl install "$phone" "$old"
    for row in "leavesNoFile:cancelled, by the page" "leavesNoFile:broken, by the page" "leavesNoFile:cancelled soon after a pause" "pausedDownloadKeepsItsFile:resumed soon"; do
        echo "== $name, without it, $row"
        run "$name-old-$(echo "$row" | tr -c 'a-zA-Z\n' _).txt" "$row"
    done
    xcrun simctl shutdown "$phone"
    xcrun simctl delete "$phone"
done < runtimes.txt
