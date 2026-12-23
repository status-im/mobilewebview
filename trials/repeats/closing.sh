#!/usr/bin/env bash
# Runs the tests of closing views over and over, each for some minutes.
folder=$1
minutes=$2
export MOBILEWEBVIEW_ENGINE_REQUIRED=1 QT_FORCE_STDERR_LOGGING=1

repeat() {
  local end=$((SECONDS + minutes * 60)) runs=0 bad=0
  while ((SECONDS < end)); do
    runs=$((runs + 1))
    if ! "$folder/$1.exe" "$2" > out.txt 2>&1; then
      bad=$((bad + 1))
      echo "BAD $runs of $1 $2"
      grep -a -A4 "FAIL\|PROCESS FAILED\|QFATAL" out.txt | head -20
    fi
  done
  echo "TOTAL $1 $2: $bad bad of $runs"
}

repeat tst_windows_data profileOutlivesItsLastView
repeat tst_windows_processes "viewsMayCloseAsSoonAsTheyComeUp:before its first load"
repeat tst_windows_processes "viewsMayCloseAsSoonAsTheyComeUp:before its page comes"
