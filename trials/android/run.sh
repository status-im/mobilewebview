#!/usr/bin/env bash
# Runs the app on the emulator and prints what its tests said: run.sh <checkout>
set -u
build="$1/build/android-emulator/android-build"
app=$(sed -n 's/.*package="\([^"]*\)".*/\1/p' "$build/AndroidManifest.xml" | head -1)
adb shell dumpsys webviewupdate | grep -i "current webview" || true
adb install -r "$build/build/outputs/apk/debug/android-build-debug.apk"
adb logcat -G 16M; adb logcat -c
adb shell monkey -p "$app" -c android.intent.category.LAUNCHER 1 > /dev/null
for _ in $(seq 150); do
  adb logcat -d -s LIVE:I | grep -q "DONE, failed" && break
  sleep 2
done
adb logcat -d -v raw -s LIVE:I
if ! adb logcat -d -s LIVE:I | grep -q "DONE, failed"; then
  echo "== no end in sight; crash log and the last lines"
  adb logcat -d -b crash | tail -60
  adb logcat -d -v time | grep -vE "chatty|ConnectivityService" | tail -150
  exit 1
fi
echo "== what the library said"
adb logcat -d -v raw | grep "origin off the list" | grep callsAt | sed -E 's/.*callsAtDocumentStart\(([^)]*)\).*(127.0.0.1:[0-9]+).*(direct|bridged) ([0-9]+) run ([0-9]+).*/\1: taken for \2, sent by \4, \3, run \5/' | sort | uniq -c | sort -k2 | head -40
adb logcat -d -s LIVE:I | grep -q "DONE, failed: 0"
