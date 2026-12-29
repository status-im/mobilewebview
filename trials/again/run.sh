#!/bin/bash
# Some tests again and again in iOS simulators, with the repairs of macOS and without them.
# run.sh build <clone of the library at BASE> <Qt> <test>...
# run.sh ios <versions, as a pattern> <test> <function or function:row> [<test> <function>...]
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p results

limited() { # <seconds> <command...>
    perl -e 'alarm shift; exec @ARGV' "$@"
}

if [ "$1" = build ]; then
    clone=$(cd "$2" && pwd) qt=$3
    shift 3
    for one in after before old; do
        git -C "$clone" worktree add --detach "$PWD/$one" HEAD > /dev/null 2>&1
    done
    git -C "$PWD/after" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/before" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/old" apply "$here/../ios/all.patch" || exit 1
    rm -rf before/mobilewebview/{src,include,CMakeLists.txt}
    cp -R old/mobilewebview/{src,include,CMakeLists.txt} before/mobilewebview/
    for one in after before; do
        python3 "$here/trace.py" "$one/mobilewebview/tests/tst_storage_profiles.cpp" || exit 1
        cp "$here/../refused-files/ios-files.plist.in" "$here/../ios/in_app.h" "$one/mobilewebview/tests/"
        cat "$here/../ios/more.cmake" >> "$one/mobilewebview/tests/CMakeLists.txt"
        { "$qt/ios_simulator_arm64/bin/qt-cmake" -S "$one/mobilewebview" -B "build-$one" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
            -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DQT_HOST_PATH="$qt/macos" -DBUILD_TESTING=ON -Wno-dev \
            && cmake --build "build-$one" --config Release --target "${@/#/ios_}"; } > "results/build-$one.log" 2>&1 \
            || { echo "BUILD FAILED $one"; grep -E 'error|Error' "results/build-$one.log" | head -30; exit 1; }
        echo "built $one"
    done
    exit
fi

some() { # <phone> <version> <variant> <test> <function> <number of the first run>: five runs
    local app="build-$3/tests/Release-iphonesimulator/ios_$4.app" id out pid
    id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")
    limited 180 xcrun simctl install "$1" "$app"
    for n in $(seq "$6" $(($6 + 4))); do
        out="$PWD/results/$2-$4-$3-$n.txt"
        : > "$out"
        pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_MOBILEWEBVIEW_ENGINE_REQUIRED=1 \
            limited 120 xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$1" "$id" -maxwarnings 0 "$5" | sed 's/.*: //')
        for _ in $(seq 90); do
            sleep 1
            grep -a -q Totals: "$out" && break
            [ -n "$pid" ] && kill -0 "$pid" 2> /dev/null || { sleep 1; break; }
        done
    done
}

versions=$2
shift 2
limited 300 xcrun simctl list runtimes -j | python3 -c '
import json, re, sys
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS" and re.fullmatch(sys.argv[1], one["version"]):
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        print(one["identifier"], one["version"], one["buildversion"], phones[-1])
' "$versions" > results/runtimes.txt
cat results/runtimes.txt
while read -r runtime version number type; do
    phone=$(limited 300 xcrun simctl create probe "$type" "$runtime") || continue
    echo "### iOS $version ($number)"
    limited 600 xcrun simctl bootstatus "$phone" -b > /dev/null || echo "slow to boot"
    for first in 1 6 11 16 21; do
        for ((i = 1; i < $#; i += 2)); do
            for one in after before; do
                some "$phone" "$version-$number" $one "${@:i:1}" "${@:i+1:1}" $first
            done
        done
    done
    for ((i = 1; i < $#; i += 2)); do
        for one in after before; do
            files=(results/"$version-$number-${*:i:1}-$one"-*.txt)
            echo "== iOS $version, $one, ${*:i:1} ${*:i+1:1}: $(grep -a -l ' 0 failed' "${files[@]}" | wc -l) of ${#files[@]} passed"
            grep -a -h -o 'Totals.*' "${files[@]}" | sed 's/.*, //' | sort -n | paste -s -d ' ' -
            grep -a -h -A 3 '^FAIL' "${files[@]}" | cut -c1-260 | head -12
            grep -a -h 'TRACE' "${files[@]}" | sed 's/.*TRACE//' | cut -c1-600 | head -25
        done
    done
    limited 120 xcrun simctl shutdown "$phone"
    limited 120 xcrun simctl delete "$phone"
done < results/runtimes.txt
