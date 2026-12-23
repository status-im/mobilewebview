#!/bin/bash
# Runs the scenarios without --desktop behind the window of another program, which has to keep the keyboard.
front() { lsappinfo info -only name "$(lsappinfo front)"; }
swiftc trials/cover.swift -o cover || exit 1
MWV_AGENT_PORT=0 "$1" > /dev/null 2>&1 & app=$!
sleep 6
echo "FRONT with an app that Qt activates: $(front)"
kill $app
./cover & cover=$!
sleep 3
echo "FRONT before: $(front)"
(while sleep 1; do front; done) > fronts.txt & watch=$!
uv run --directory test-app/e2e pytest -v --app="$1" --results="$PWD/results/background" || echo "BACKGROUND RUN FAILED"
kill $watch
echo "FRONT after: $(front)"
sort fronts.txt | uniq -c | sed 's/^/FRONT seen: /'
kill $cover
