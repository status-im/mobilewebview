#!/bin/bash
# The tests of every commit on the sources of the commit before: what do they catch?
# run.sh <clone of the library at BASE> <number of the first one> <number of the last one>
here=$(cd "$(dirname "$0")/../chain" && pwd)
clone=$(cd "$1" && pwd)
tests=(--include='mobilewebview/tests/*' --include='test-app/e2e/*')
mkdir -p results
git -C "$clone" apply --index "$here"/steps/0-*.patch || exit 1
for patch in "$here"/steps/[1-9]-*.patch; do
    name=$(basename "$patch" .patch) number=${patch##*/} number=${number%%-*}
    [ "$number" -le "$3" ] || break
    if [ "$number" -lt "$2" ]; then
        git -C "$clone" apply --index "$patch" || { echo "DOES NOT APPLY: $name"; exit 1; }
        continue
    fi
    git -C "$clone" apply --index "${tests[@]}" "$patch" || { echo "DOES NOT APPLY: $name"; exit 1; }
    echo "### $name"
    if ! { cmake -S "$clone/test-app" -B build -G Ninja -DCMAKE_OSX_DEPLOYMENT_TARGET=14.4 -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
        && cmake --build build --parallel; } > "results/$name-build.log" 2>&1; then
        echo "DOES NOT BUILD: $name"
        grep -E -A 4 'error|Error' "results/$name-build.log" | head -40
        exit 1
    fi
    programs=$(grep -o '^+++ b/mobilewebview/tests/tst_[a-z_]*' "$patch" | sed 's/.*\///' | sort -u | paste -s -d '|' -)
    grep -q '^+++ b/mobilewebview/tests/engine_skips.txt' "$patch" && programs="$programs|tst_navigation|tst_view|tst_local_files|tst_storage_profiles"
    if [ -n "${programs#|}" ]; then
        MOBILEWEBVIEW_ENGINE_REQUIRED=1 ctest --test-dir build/mobilewebview --output-on-failure --timeout 300 -R "^(${programs#|})$" > "results/$name-tests.log" 2>&1
        grep -E '^FAIL|Received signal|\*\*\*' "results/$name-tests.log" | cut -c1-230 | head -60
    fi
    uv run --directory "$clone/test-app/e2e" pytest --desktop -rxXs --app="$PWD/build/MobileWebViewTest.app/Contents/MacOS/MobileWebViewTest" \
        --results="$PWD/results/$name" > "results/$name-scenarios.log" 2>&1
    grep -E '^(FAILED|ERROR)|passed|failed' "results/$name-scenarios.log" | cut -c1-230 | tail -25
    git -C "$clone" apply --index "${tests[@]/include/exclude}" "$patch" || { echo "THE REST DOES NOT APPLY: $name"; exit 1; }
done
