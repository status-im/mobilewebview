#!/usr/bin/env bash
# Runs the app on the emulator and prints what its tests said: run.sh <checkout>
set -u
build="$1/build/android-emulator/android-build"
app=$(sed -n 's/.*package="\([^"]*\)".*/\1/p' "$build/AndroidManifest.xml" | head -1)
adb shell dumpsys webviewupdate | grep -i "current webview" || true
adb install -r "$build/build/outputs/apk/debug/android-build-debug.apk"
adb logcat -G 16M
# Clearing stops short now and then, and the verdict of the run before would pass for this one.
until adb logcat -c && ! adb logcat -d -s LIVE:I | grep "DONE, failed" > /dev/null; do sleep 1; done
start() { adb shell am force-stop "$app"; adb shell monkey -p "$app" -c android.intent.category.LAUNCHER 1 > /dev/null; }
adb shell run-as "$app" rm -f cache/live.txt
start
for n in $(seq 300); do
  adb logcat -d -s LIVE:I | grep -q "DONE, failed" && break
  sleep 2
  # A page may ask whether to leave it once the user has touched it.
  adb shell input tap 100 150
  [ -n "$(adb shell pidof "$app")" ] || { sleep 3; break; }
  # Now and then Qt does not come to call main(): its thread waits for work, and nothing has run yet.
  if [ $((n % 20)) = 0 ] && ! adb shell run-as "$app" ls cache/live.txt 2>&1 | grep -q '^cache/live.txt'; then
    echo "== main() was not reached, starting again"
    start
  fi
done
adb logcat -d -v raw -s LIVE:I
if ! adb logcat -d -s LIVE:I | grep -q "DONE, failed"; then
  echo "== no end in sight; what the tests said so far"
  adb root > /dev/null; sleep 3
  adb shell "cat /data/data/$app/cache/live.txt" | tail -60
  pid=$(adb shell pidof "$app")
  echo "== where the app is, pid $pid"
  adb shell dumpsys activity activities | grep -E "mResumedActivity|topResumedActivity|ResumedActivity:" | head -5
  adb shell dumpsys window | grep -E "mCurrentFocus|mFocusedApp" | head -5
  adb shell "debuggerd -j $pid" | grep -A45 '^"main"'
  adb shell "debuggerd -b $pid" > stacks.txt
  grep -E -A40 '^"(qtMainLoopThread|QtThread|main|bileWebViewTest|.*qtMainLoop.*)"' stacks.txt | cut -c1-220 | head -150
  grep -E '^"' stacks.txt | head -80
  echo "== crash log and the last lines"
  adb logcat -d -b crash | tail -40
  adb logcat -d -v time | grep -vE "chatty|ConnectivityService|logd" | tail -120
  exit 1
fi
echo "== what the tests told"
adb shell run-as "$app" cat cache/live.txt | grep -E "TELLS|FAIL!|Totals" | sort | uniq
# What the system said while a page did not come, and in the round before.
adb logcat -d -v threadtime > all.txt
for n in $(adb shell run-as "$app" cat cache/live.txt | sed -n 's/.*TELLS goes on at once \([0-9]*\): not asked.*/\1/p' | head -3); do
  for k in $((n - 1)) $n; do
    echo "== the system in round $k"
    awk -v a="CASE goes on at once $k\$" -v b="CASE goes on at once $((k + 1))\$" '$0 ~ a {on = 1} $0 ~ b {on = 0} on' all.txt \
      | grep -v -E "SAYS (heard|C\+\+ message)|input|monkey" | cut -c1-240 | head -90
  done
done
echo "== what the library said about its scripts"
adb logcat -d -v raw -s MobileWebView:V BridgeScriptInjector:V | grep -iE "document.start|refused|failed" | sort | uniq -c
adb logcat -d -s LIVE:I | grep -q "DONE, failed: 0"
