#!/bin/bash
# The tests of the engine in iOS simulators, with the repairs of macOS and without them.
# run.sh build <clone of the library at BASE> <Qt>
# run.sh ios <versions: ends | newest | a version>
here=$(cd "$(dirname "$0")" && pwd)
tests=(mobilewebview_e2e navigation storage_profiles default_user_agent_first_load data_clearing world_isolation bridge
    downloads local_files view userscripts_manager navigation_delegate data_clearing_darwin download_files page_on_show)
mkdir -p results
bad=0

limited() { # <seconds> <command...>
    perl -e 'alarm shift; exec @ARGV' "$@"
}

if [ "$1" = build ]; then
    clone=$(cd "$2" && pwd) qt=$3
    for one in after before old; do
        git -C "$clone" worktree add --detach "$PWD/$one" HEAD > /dev/null 2>&1
    done
    git -C "$PWD/after" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/before" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/old" apply "$here/all.patch" || exit 1
    rm -rf before/mobilewebview/{src,include,CMakeLists.txt}
    cp -R old/mobilewebview/{src,include,CMakeLists.txt} before/mobilewebview/
    for one in after before; do
        cp "$here/../refused-files/ios-files.plist.in" "$here/in_app.h" "$one/mobilewebview/tests/"
        cat "$here/more.cmake" >> "$one/mobilewebview/tests/CMakeLists.txt"
        { "$qt/ios_simulator_arm64/bin/qt-cmake" -S "$one/mobilewebview" -B "build-$one" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
            -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DQT_HOST_PATH="$qt/macos" -DBUILD_TESTING=ON -Wno-dev \
            && cmake --build "build-$one" --config Release --target ios_all; } > "results/build-$one.log" 2>&1 \
            || { echo "BUILD FAILED $one"; grep -E 'error|Error' "results/build-$one.log" | head -30; exit 1; }
        echo "built $one"
    done
    exit
fi

run() { # <phone> <app> <file>
    local phone=$1 app=$2 out="$PWD/results/$3" id pid
    id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")
    limited 180 xcrun simctl install "$phone" "$app"
    : > "$out"
    pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_MOBILEWEBVIEW_ENGINE_REQUIRED=1 SIMCTL_CHILD_NSZombieEnabled=YES \
        limited 180 xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" "$id" -maxwarnings 0 | sed 's/.*: //')
    [ -n "$pid" ] || { echo "did not start: $3"; return; }
    for _ in $(seq 160); do
        sleep 3
        grep -a -q Totals: "$out" && break
        kill -0 "$pid" 2> /dev/null || { sleep 2; break; }
    done
    limited 60 xcrun simctl uninstall "$phone" "$id"
}
app() { # <variant> <test>
    echo "build-$1/tests/Release-iphonesimulator/ios_$2.app"
}
limited 300 xcrun simctl list runtimes -j | python3 -c '
import json, sys
found = []
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS":
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        found.append((one["identifier"], one["version"], one["buildversion"], phones[-1]))
found.sort(key=lambda one: [int(n) for n in one[1].split(".")])
if sys.argv[1][0].isdigit():
    found = [one for one in found if one[1] == sys.argv[1]][-1:]
for one in found if len(found) < 2 else [found[-1]] if sys.argv[1] == "newest" else [found[0], found[-1]]:
    print(*one)
' "${2:-ends}" > results/runtimes.txt
cat results/runtimes.txt
while read -r runtime version number type; do
    phone=$(limited 300 xcrun simctl create probe "$type" "$runtime") || continue
    echo "### iOS $version ($number)"
    limited 600 xcrun simctl bootstatus "$phone" -b > /dev/null || echo "slow to boot"
    # The first pages of a fresh simulator take up to 20 seconds
    run "$phone" "$(app after view)" warm-up.txt
    for test in "${tests[@]}"; do
        for one in after before; do
            run "$phone" "$(app $one "$test")" "$version-$one-$test.txt"
        done
    done
    python3 "$here/compare.py" results "$version" || bad=1
    grep -a -A 4 -E '^FAIL|Received signal|zombie|deallocated instance' results/"$version"-after-*.txt | cut -c1-300 | head -150
    limited 120 xcrun simctl shutdown "$phone"
    limited 120 xcrun simctl delete "$phone"
done < results/runtimes.txt
exit $bad
