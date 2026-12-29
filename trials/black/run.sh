#!/bin/bash
# The same scenario again and again, with the library after the repairs and before them, in turns.
# run.sh build <clone of the library at BASE>
# run.sh watch <turns> <repeats> <scenario>...
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p results
if [ "$1" = build ]; then
    clone=$(cd "$2" && pwd)
    for one in after before old; do
        git -C "$clone" worktree add --detach "$PWD/$one" HEAD > /dev/null 2>&1
    done
    git -C "$PWD/after" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/before" apply "$here/../macos/tree.patch" || exit 1
    git -C "$PWD/old" apply "$here/../ios/all.patch" || exit 1
    rm -rf before/mobilewebview/{src,include,CMakeLists.txt}
    cp -R old/mobilewebview/{src,include,CMakeLists.txt} before/mobilewebview/
    for one in after before; do
        { cmake -S "$one/test-app" -B "build-$one" -G Ninja -DCMAKE_OSX_DEPLOYMENT_TARGET=14.4 -DCMAKE_BUILD_TYPE=Release \
            && cmake --build "build-$one" --parallel; } > "results/build-$one.log" 2>&1 \
            || { echo "BUILD FAILED $one"; grep -E -A 6 'error|FAILED' "results/build-$one.log" | head -60; exit 1; }
        echo "built $one"
    done
    exit
fi
turns=$2 repeats=$3
shift 3
for turn in $(seq "$turns"); do
    for scenario in "$@"; do
        for one in after before; do
            results="$PWD/results/$one-$turn-${scenario##*::}"
            mkdir -p "$results"
            PYTHONPATH="$here" uv run --with pytest-repeat --directory after/test-app/e2e pytest --desktop -p watch --count "$repeats" --durations 2 \
                --app="$PWD/build-$one/MobileWebViewTest.app/Contents/MacOS/MobileWebViewTest" --results="$results" "$scenario" > "$results/pytest.txt" 2>&1
            echo "TURN $turn $one ${scenario##*::}: $(grep -a '^LIVES' "$results/pytest.txt") | $(tail -1 "$results/pytest.txt")"
            grep -a -E '^(FAILED|ERROR)' "$results/pytest.txt" | cut -c1-260 | sort | uniq -c | head -5
            [ -f "$results/metal.log" ] && grep -a -o -E 'command buffer was aborted.*' "$results/metal.log" | sort | uniq -c | sort -rn | head -4
        done
    done
done
for scenario in "$@"; do
    for one in after before; do
        cat results/$one-*-"${scenario##*::}"/pytest.txt | python3 -c '
import re, sys
found = re.findall(r"^LIVES (\d+) apps, (\d+) scenarios, (\d+) windows", sys.stdin.read(), re.M)
print("SUM", *sys.argv[1:], *(sum(int(one[i]) for one in found) for i in range(3)), "(apps, scenarios, windows lost)")' "$one" "${scenario##*::}"
    done
done
