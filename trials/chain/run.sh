#!/bin/bash
# Builds the commits of the series one after another and runs their tests.
# run.sh <clone of the library at BASE> <number of the first one> <number of the last one>
here=$(cd "$(dirname "$0")" && pwd)
clone=$(cd "$1" && pwd)
mkdir -p results
bad=0
for patch in "$here"/steps/*.patch; do
    name=$(basename "$patch" .patch) number=${patch##*/} number=${number%%-*}
    [ "$number" -le "$3" ] || break
    git -C "$clone" apply --index "$patch" || { echo "DOES NOT APPLY: $name"; exit 1; }
    [ "$number" -ge "$2" ] || continue
    echo "### $name"
    if ! { cmake -S "$clone/test-app" -B build -G Ninja -DCMAKE_OSX_DEPLOYMENT_TARGET=14.4 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
        && cmake --build build --parallel; } > "results/$name-build.log" 2>&1; then
        echo "DOES NOT BUILD: $name"
        grep -E -A 4 'error|Error' "results/$name-build.log" | head -40
        bad=1
        continue
    fi
    skipped=()
    case $name in *join | *history | *dialogs) ;; *) skipped=(-E tst_download_files) ;; esac
    MOBILEWEBVIEW_ENGINE_REQUIRED=1 ctest --test-dir build/mobilewebview --output-on-failure --no-tests=error --timeout 300 "${skipped[@]}" \
        > "results/$name-tests.log" 2>&1 || { bad=1; echo "TESTS FAILED: $name"; }
    grep -E '^FAIL|^   (Actual|Expected|Loc)|tests passed|\*\*\*' "results/$name-tests.log" | cut -c1-260 | head -40
    uv run --directory "$clone/test-app/e2e" pytest --desktop -rxXs --app="$PWD/build/MobileWebViewTest.app/Contents/MacOS/MobileWebViewTest" \
        --results="$PWD/results/$name" > "results/$name-scenarios.log" 2>&1 || { bad=1; echo "SCENARIOS FAILED: $name"; }
    grep -E '^(FAILED|ERROR|XPASS|E   )|passed|failed' "results/$name-scenarios.log" | cut -c1-260 | tail -25
done
exit $bad
