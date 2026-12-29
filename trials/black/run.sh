#!/bin/bash
# run.sh <clone of the library> <program> <rounds>: all scenarios again and again, with a look at the window after each.
here=$(cd "$(dirname "$0")" && pwd)
bad=0
for i in $(seq "$3"); do
    results="$PWD/results/$i"
    mkdir -p "$results"
    PYTHONPATH="$here" QT_LOGGING_RULES='qt.rhi.general=true;qt.scenegraph.general=true' uv run --directory "$1/test-app/e2e" \
        pytest --desktop -p watch --app="$2" --results="$results" > "$results/pytest.txt" 2>&1 || bad=1
    echo "ROUND $i: $(tail -1 "$results/pytest.txt")"
    grep -E '^(FAILED|ERROR|E  .*Error)' "$results/pytest.txt" | cut -c1-300
    if [ -f "$results/watch.txt" ]; then
        sed 's/^/WATCH /' "$results/watch.txt"
        grep -a -i -E 'command buffer|metal|iogpu|ioaccel|gpu.*(error|hang|reset|restart|fault)|paravirt|submissions' "$results/system.log" | cut -c1-300 | head -40
    fi
done
echo "WINDOWS LOST: $(cat results/*/watch.txt 2> /dev/null | grep -c '^EMPTY') in $3 rounds"
grep -a -h -o -E 'Metal device: .*|Creating QRhi.*|Graphics API.*' results/1/app.log | sort | uniq -c | head -5
exit $bad
