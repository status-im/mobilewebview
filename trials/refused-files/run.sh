#!/bin/bash
# Builds the tests of the download files with the repair, without it and with a breakage,
# runs them on this Mac and in a simulator of every iOS that it has.
# run.sh <this folder> <clone of the library before the repair> <Qt>
here=$(cd "$1" && pwd) clone=$(cd "$2" && pwd) qt=$3
mkdir -p results
bad=0

variant() { # <name>
    git -C "$clone" worktree add --detach "$PWD/$1" HEAD > /dev/null 2>&1
    git -C "$PWD/$1" apply "$here/repair.patch" || exit 1
    cp "$here/tst_download_stress.mm" "$here/ios-files.plist.in" "$1/mobilewebview/tests/"
    cat "$here/more.cmake" >> "$1/mobilewebview/tests/CMakeLists.txt"
}
variant after
variant before && git -C "$PWD/before" checkout HEAD -- mobilewebview/src
variant broken && sed -i '' '/that was the size of the compressed file/d; /valueForHTTPHeaderField:@"Content-Encoding"/d' broken/mobilewebview/src/darwin/downloaddelegate.mm
git -C "$PWD/broken" diff --stat

build() { # <variant> <mac | ios> <targets...>
    local one=$1 kind=$2 dir="build-$1-$2" log="results/build-$1-$2.log"
    shift 2
    if [ "$kind" = mac ]; then
        { cmake -S "$one/mobilewebview" -B "$dir" -G Ninja -DBUILD_TESTING=ON -DCMAKE_PREFIX_PATH="$qt/macos" -Wno-dev \
            && cmake --build "$dir" --parallel --target "$@"; } > "$log" 2>&1
    else
        { "$qt/ios_simulator_arm64/bin/qt-cmake" -S "$one/mobilewebview" -B "$dir" -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
            -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_ARCHITECTURES=arm64 -DQT_HOST_PATH="$qt/macos" -DBUILD_TESTING=ON -Wno-dev \
            && cmake --build "$dir" --config Release --target "$@"; } > "$log" 2>&1
    fi || { echo "BUILD FAILED $dir"; grep -E 'error|Error' "$log" | head -20; tail -20 "$log"; bad=1; return 1; }
    echo "built $dir"
}
build after mac tst_download_files tst_download_stress
build before mac tst_download_files
build broken mac tst_download_files
build after ios ios_files ios_stress
build before ios ios_files

tell() { # <what> <file> <should it pass>
    local end
    end=$(grep -a Totals: "$2" || echo "did not end")
    echo "== $1: $end"
    grep -a -A 3 -E '^FAIL|^SKIP|Received signal' "$2" | cut -c1-220 | head -40
    grep -a -E '^QINFO' "$2" | cut -c1-330 | head -30
    grep -a -o -E '\*\*\* [-+]\[[^]]*\]: message.*' "$2" | sort | uniq -c | head -5
    case "$end" in *" 0 failed"*) ;; *) [ "$3" = passes ] && bad=1 ;; esac
}
old=("resumeWithoutTheRest:error page" "resumeWithoutTheRest:rest cut short" "fileRemovedWhilePaused:server refuses" "httpErrorIsNoFile:by the host")

echo "### macOS $(sw_vers -productVersion)"
for n in 1 2 3; do
    NSZombieEnabled=YES build-after-mac/tests/tst_download_files -maxwarnings 0 > "results/mac-$n.txt" 2>&1
    tell "macOS, with the repair, run $n" "results/mac-$n.txt" passes
done
COUNT=300 build-after-mac/tests/tst_download_stress many > results/mac-stress.txt 2>&1
tell "macOS, stress" results/mac-stress.txt passes
COUNT=300 PAUSES=4 REFUSE=15 FREEZE=1 TOGETHER=10 build-after-mac/tests/tst_download_stress many > results/mac-stress-pauses.txt 2>&1
tell "macOS, stress with up to four pauses" results/mac-stress-pauses.txt passes
NSZombieEnabled=YES build-after-mac/tests/tst_download_stress viewsThatGo > results/mac-stress-views.txt 2>&1
tell "macOS, views that go" results/mac-stress-views.txt passes
build-before-mac/tests/tst_download_files "${old[@]}" > results/mac-old.txt 2>&1
tell "macOS, WITHOUT the repair" results/mac-old.txt fails
build-broken-mac/tests/tst_download_files resumeThatStartsOver > results/mac-broken.txt 2>&1
tell "macOS, with the breakage" results/mac-broken.txt fails

run() { # <phone> <app> <file> <arguments...>
    local phone=$1 app=$2 out="$PWD/results/$3" id pid
    shift 3
    id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")
    xcrun simctl install "$phone" "$app"
    : > "$out"
    pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_NSZombieEnabled=YES \
        xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" "$id" -maxwarnings 0 "$@" | sed 's/.*: //')
    for _ in $(seq 200); do
        sleep 3
        grep -a -q Totals: "$out" && break
        kill -0 "$pid" 2> /dev/null || { sleep 2; break; }
    done
}
new=build-after-ios/tests/Release-iphonesimulator
xcrun simctl list runtimes -j | python3 -c '
import json, sys
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS":
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        print(one["identifier"], one["version"], one["buildversion"], phones[-1])
' > results/runtimes.txt
cat results/runtimes.txt
while read -r runtime version number type; do
    phone=$(xcrun simctl create probe "$type" "$runtime") || continue
    xcrun simctl bootstatus "$phone" -b > /dev/null
    name="ios-$version"
    echo "### iOS $version ($number)"
    for n in 1 2; do
        run "$phone" $new/ios_files.app "$name-$n.txt"
        tell "iOS $version, with the repair, run $n" "results/$name-$n.txt" passes
    done
    export SIMCTL_CHILD_COUNT=200
    run "$phone" $new/ios_stress.app "$name-stress.txt" many
    tell "iOS $version, stress" "results/$name-stress.txt" passes
    export SIMCTL_CHILD_PAUSES=4 SIMCTL_CHILD_REFUSE=15
    run "$phone" $new/ios_stress.app "$name-stress-pauses.txt" many
    tell "iOS $version, stress with up to four pauses" "results/$name-stress-pauses.txt" passes
    unset SIMCTL_CHILD_COUNT SIMCTL_CHILD_PAUSES SIMCTL_CHILD_REFUSE
    run "$phone" build-before-ios/tests/Release-iphonesimulator/ios_files.app "$name-old.txt" "${old[@]}"
    tell "iOS $version, WITHOUT the repair" "results/$name-old.txt" fails
    xcrun simctl shutdown "$phone"
    xcrun simctl delete "$phone"
done < results/runtimes.txt
exit $bad
