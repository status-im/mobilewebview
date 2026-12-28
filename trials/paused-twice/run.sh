#!/bin/bash
# Is a file whole after several pauses: with the repair, without it, and with the
# data of the first pause on every system. On this Mac and in a simulator of every iOS that it has.
# run.sh build <this folder> <clone of the library before the repair> <Qt>
# run.sh mac | ios
what=$1
mkdir -p results
bad=0

limited() { # <seconds> <command...>
    perl -e 'alarm shift; exec @ARGV' "$@"
}

if [ "$what" = build ]; then
    here=$(cd "$2" && pwd) clone=$(cd "$3" && pwd) qt=$4
    variant() { # <name>
        git -C "$clone" worktree add --detach "$PWD/$1" HEAD > /dev/null 2>&1
        git -C "$PWD/$1" apply "$here/repair.patch" || exit 1
        cp "$here/tst_download_stress.mm" "$here/../refused-files/ios-files.plist.in" "$1/mobilewebview/tests/"
        cat "$here/../refused-files/more.cmake" >> "$1/mobilewebview/tests/CMakeLists.txt"
    }
    variant after
    variant before && git -C "$PWD/before" checkout HEAD -- mobilewebview/src
    variant broken && sed -i '' 's/if (@available(macOS 26.4, iOS 26.4, \*)) {/if (true) {/' broken/mobilewebview/src/darwin/downloaddelegate.mm
    git -C "$PWD/broken" diff -U0 -- mobilewebview/src | grep '^[-+] '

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
    build broken ios ios_files
    exit $bad
fi

tell() { # <what> <file> <should it pass>
    local end
    end=$(grep -a Totals: "$2" || echo "did not end")
    echo "== $1: $end"
    grep -a -A 3 -E '^FAIL|Received signal' "$2" | cut -c1-220 | head -60
    grep -a -E '^SKIP' "$2" | cut -c1-160 | head -10
    grep -a -E '^QINFO' "$2" | cut -c1-330 | head -40
    grep -a -o -E '\*\*\* [-+]\[[^]]*\]: message.*' "$2" | sort | uniq -c | head -5
    case "$end" in *" 0 failed"*) ;; *) [ "$3" = passes ] && bad=1 ;; esac
}
only=(fileIsWholeAfterSeveralPauses)

if [ "$what" = mac ]; then
    echo "### macOS $(sw_vers -productVersion)"
    for n in 1 2 3; do
        NSZombieEnabled=YES limited 600 build-after-mac/tests/tst_download_files -maxwarnings 0 > "results/mac-$n.txt" 2>&1
        tell "macOS, with the repair, run $n" "results/mac-$n.txt" passes
    done
    COUNT=300 PAUSES=4 REFUSE=0 REFUSE_NEW=0 STRICT_START=1 limited 500 build-after-mac/tests/tst_download_stress many > results/mac-stress.txt 2>&1
    tell "macOS, stress with up to four pauses" results/mac-stress.txt passes
    COUNT=300 PAUSES=4 REFUSE=0 REFUSE_NEW=0 STRICT_START=1 FREEZE=1 TOGETHER=10 limited 500 build-after-mac/tests/tst_download_stress many > results/mac-stress-freeze.txt 2>&1
    tell "macOS, the same with a WebKit that stands still at times" results/mac-stress-freeze.txt passes
    limited 400 build-before-mac/tests/tst_download_files "${only[@]}" > results/mac-old.txt 2>&1
    tell "macOS, WITHOUT the repair" results/mac-old.txt fails
    limited 400 build-broken-mac/tests/tst_download_files "${only[@]}" > results/mac-broken.txt 2>&1
    tell "macOS, always the data of the first pause" results/mac-broken.txt fails
    exit $bad
fi

run() { # <phone> <app> <file> <arguments...>
    local phone=$1 app=$2 out="$PWD/results/$3" id pid
    shift 3
    id=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$app/Info.plist")
    limited 180 xcrun simctl install "$phone" "$app"
    : > "$out"
    pid=$(SIMCTL_CHILD_QT_FORCE_STDERR_LOGGING=1 SIMCTL_CHILD_NSZombieEnabled=YES \
        limited 180 xcrun simctl launch --terminate-running-process --stdout="$out" --stderr="$out" "$phone" "$id" -maxwarnings 0 "$@" | sed 's/.*: //')
    [ -n "$pid" ] || { echo "did not start"; return; }
    for _ in $(seq 200); do
        sleep 3
        grep -a -q Totals: "$out" && break
        kill -0 "$pid" 2> /dev/null || { sleep 2; break; }
    done
}
boot() { # <phone>
    limited 600 xcrun simctl bootstatus "$1" -b > /dev/null || echo "slow to boot"
    # The first pages of a fresh simulator take up to 20 seconds
    run "$1" $new/ios_files.app warm-up.txt completedFileOutlivesTheView
    run "$1" $new/ios_files.app warm-up.txt completedFileOutlivesTheView
    grep -a Totals: results/warm-up.txt
}
new=build-after-ios/tests/Release-iphonesimulator
limited 300 xcrun simctl list runtimes -j | python3 -c '
import json, sys
for one in json.load(sys.stdin)["runtimes"]:
    if one["isAvailable"] and one.get("platform") == "iOS":
        phones = [d["identifier"] for d in one.get("supportedDeviceTypes", []) if "iPhone" in d["name"]]
        print(one["identifier"], one["version"], one["buildversion"], phones[-1])
' > results/runtimes.txt
cat results/runtimes.txt
while read -r runtime version number type; do
    phone=$(limited 300 xcrun simctl create probe "$type" "$runtime") || continue
    name="ios-$version"
    echo "### iOS $version ($number)"
    boot "$phone"
    for n in 1 2; do
        run "$phone" $new/ios_files.app "$name-$n.txt"
        if ! grep -a -q Totals: "results/$name-$n.txt"; then
            echo "run $n did not end, once more after a restart"
            limited 120 xcrun simctl shutdown "$phone"
            boot "$phone"
            run "$phone" $new/ios_files.app "$name-$n.txt"
        fi
        tell "iOS $version, with the repair, run $n" "results/$name-$n.txt" passes
    done
    export SIMCTL_CHILD_COUNT=200 SIMCTL_CHILD_PAUSES=4 SIMCTL_CHILD_REFUSE=0 SIMCTL_CHILD_REFUSE_NEW=0 SIMCTL_CHILD_STRICT_START=1
    run "$phone" $new/ios_stress.app "$name-stress.txt" many
    tell "iOS $version, stress with up to four pauses" "results/$name-stress.txt" passes
    unset SIMCTL_CHILD_COUNT SIMCTL_CHILD_PAUSES SIMCTL_CHILD_REFUSE SIMCTL_CHILD_REFUSE_NEW SIMCTL_CHILD_STRICT_START
    for one in before broken; do
        run "$phone" build-$one-ios/tests/Release-iphonesimulator/ios_files.app "$name-$one.txt" "${only[@]}"
        tell "iOS $version, $([ $one = before ] && echo 'WITHOUT the repair' || echo 'always the data of the first pause')" "results/$name-$one.txt" fails
    done
    limited 120 xcrun simctl shutdown "$phone"
    limited 120 xcrun simctl delete "$phone"
done < results/runtimes.txt
exit $bad
