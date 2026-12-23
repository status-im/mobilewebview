#!/bin/bash
# Starts the test-app in the emulator and lives as long as it does.
trap 'adb shell am force-stop "$PHONE_APP"; exit 0' TERM
adb shell am force-stop "$PHONE_APP"
adb logcat -c
adb forward "tcp:$MWV_AGENT_PORT" tcp:17321
adb shell am start -W -n "$PHONE_APP/org.mobilewebview.testapp.TestAppActivity"
adb logcat --pid="$(adb shell pidof "$PHONE_APP")" &
while adb shell pidof "$PHONE_APP" > /dev/null; do sleep 1 & wait $!; done
kill %1
