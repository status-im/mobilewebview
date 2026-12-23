#!/bin/bash
# Which hosts does the engine ask while a page of the web is on show? Its net
# log tells. First as the library sets it up, then with SmartScreen on, which
# shows that the log would tell of it.
export MWV_PUBLIC=1
for variant in "" smartscreen; do
  export MWV_VARIANT=$variant
  file="net-${variant:-library}.json"
  export WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS="--log-net-log=$(cygpath -w "$PWD/$file") --net-log-capture-mode=IncludeSensitive"
  echo "=== variant '$variant'"
  bin/tst_view.exe publicPage 2>&1 | grep -E "ENDS|PASS|FAIL|SKIP"
  sleep 5
  python trials/repeats/hosts.py "$file"
done
