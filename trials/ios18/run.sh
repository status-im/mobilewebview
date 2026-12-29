#!/bin/bash
# The tests of the engine end on iOS 18 at the first result of a script. Do they inside exec() as well?
# run.sh build <clone of the library at BASE> <Qt>
# run.sh ios
here=$(cd "$(dirname "$0")" && pwd)
tests=(bridge view)
mkdir -p results

limited() { # <seconds> <command...>
    perl -e 'alarm shift; exec @ARGV' "$@"
}

if [ "$1" = build ]; then
    clone=$(cd "$2" && pwd) qt=$3
    git -C "$clone" apply "$here/../macos/tree.patch" || exit 1
    cp "$here/../refused-files/ios-files.plist.in" "$here/../ios/in_app.h" "$clone/mobilewebview/tests/"
    cat "$here/../ios/more.cmake" >> "$clone/mobilewebview/tests/CMakeLists.txt"
    { "$qt/ios_simulator_arm64/bin/qt-cmake" -S "$clone/mobilewebview" -B build -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
        -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DQT_HOST_PATH="$qt/macos" -DBUILD_TESTING=ON -Wno-dev \
        && cmake --build build --config Release --target "${tests[@]/#/ios_}"; } > results/build.log 2>&1 \
        || { echo "BUILD FAILED"; grep -E 'error|Error' results/build.log | head -30; exit 1; }
    exit
fi

ends() { # <file> <pid> <name>
    if grep -a Totals: "$1"; then
        return
    elif kill -0 "$2" 2> /dev/null; then
        echo "STANDS STILL"
        sample "$2" 3 -mayDie -file "results/$3.sample" > /dev/null 2>&1
        sed -n '/Call graph/,/Total number/p' "results/$3.sample" | cut -c1-220 | head -90
    else
        echo "IS GONE"
        for _ in $(seq 10); do
            sleep 3
            find "$HOME/Library/Logs/DiagnosticReports" -name '*.ips' -newer results/mark | grep -q . && break
        done
        find "$HOME/Library/Logs/DiagnosticReports" -name '*.ips' -newer results/mark | while read -r one; do
            echo "CRASH $one"
            cp "$one" results/
            python3 "$here/crash.py" "$one"
        done
    fi
    grep -a -v -E '^(PASS|Config|\*)' "$1" | tail -12 | cut -c1-300
}

run() { # <phone> <version> <test> <zombies>
    local phone=$1 name="$2-$3-zombies-$4" app="build/tests/Release-iphonesimulator/ios_$3.app" id pid out
    out="$PWD/results/$name.txt"
    id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")
    echo "== iOS $2, $3, zombies: $4"
    limited 180 xcrun simctl install "$phone" "$app"
    : > "$out"
    touch results/mark
    pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_MOBILEWEBVIEW_ENGINE_REQUIRED=1 SIMCTL_CHILD_NSZombieEnabled=$4 \
        limited 180 xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" "$id" -maxwarnings 0 | sed 's/.*: //')
    [ -n "$pid" ] || { echo "did not start"; return; }
    for _ in $(seq 60); do
        sleep 2
        grep -a -q Totals: "$out" && break
        kill -0 "$pid" 2> /dev/null || { sleep 1; break; }
    done
    ends "$out" "$pid" "$name"
    limited 120 xcrun simctl spawn "$phone" log show --last 3m --style compact \
        --predicate "process == 'ios_$3' AND messageType IN {'error', 'fault'}" 2> /dev/null | tail -15 | cut -c1-260
    limited 60 xcrun simctl uninstall "$phone" "$id"
}

limited 300 xcrun simctl list runtimes -j | python3 -c '
import json, sys
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS" and float(".".join(one["version"].split(".")[:2])) < 26:
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        print(one["identifier"], one["version"], phones[-1])
' > results/runtimes.txt
cat results/runtimes.txt
while read -r runtime version type; do
    phone=$(limited 300 xcrun simctl create probe "$type" "$runtime") || continue
    echo "### iOS $version"
    limited 600 xcrun simctl bootstatus "$phone" -b > /dev/null || echo "slow to boot"
    for test in "${tests[@]}"; do
        run "$phone" "$version" "$test" NO
        run "$phone" "$version" "$test" YES
    done
    limited 120 xcrun simctl shutdown "$phone"
    limited 120 xcrun simctl delete "$phone"
done < results/runtimes.txt
