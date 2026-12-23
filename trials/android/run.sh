#!/usr/bin/env bash
# Runs the app on the emulator and prints what its tests said: run.sh <checkout>
set -u
build="$1/build/android-emulator/android-build"
app=$(sed -n 's/.*package="\([^"]*\)".*/\1/p' "$build/AndroidManifest.xml" | head -1)
adb shell dumpsys webviewupdate | grep -i "current webview" || true
adb install -r "$build/build/outputs/apk/debug/android-build-debug.apk"
adb logcat -G 16M; adb logcat -c
adb shell monkey -p "$app" -c android.intent.category.LAUNCHER 1 > /dev/null
for _ in $(seq 300); do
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
echo "== what the library said about its scripts"
adb logcat -d -v raw -s MobileWebView:V BridgeScriptInjector:V | grep -iE "document.start|refused|failed" | sort | uniq -c
adb logcat -d -s LIVE:I | grep -q "DONE, failed: 0"
