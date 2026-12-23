#!/bin/bash
# Boots the emulator, unless it lives, and installs the test-app.
if [ "$(adb get-state 2> /dev/null)" != device ]; then
  echo "emulators before: $(pgrep -f qemu-system | wc -l)"
  sudo dmesg | grep -iE "segfault|qemu|out of memory" | tail -5
  pkill -9 -f qemu-system
  adb kill-server
  rm -f "$ANDROID_AVD_HOME"/probe.avd/*.lock
  nohup "$ANDROID_HOME/emulator/emulator" -avd probe -no-window -no-audio -no-boot-anim -no-snapshot -gpu swiftshader_indirect -memory 4096 >> emulator.log 2>&1 &
  timeout 600 adb wait-for-device shell 'while [ "$(getprop sys.boot_completed)" != 1 ]; do sleep 2; done' || exit 1
  # A system that has just booted applies its theme, and starts every activity anew.
  sleep 40
  adb shell input keyevent 82
fi
adb install -r build/android-emulator/android-build/build/outputs/apk/debug/android-build-debug.apk
