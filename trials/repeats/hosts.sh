#!/bin/bash
# Which hosts does the engine ask while a page of the web is on show? Its net
# log tells, and so do the names that the system has looked up. First as the
# library sets it up, then with SmartScreen on, which shows that both would tell.
export MWV_PUBLIC=1
for variant in "" smartscreen; do
  export MWV_VARIANT=$variant
  file="$(cygpath "$LOCALAPPDATA")/net-${variant:-library}.json"
  export WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS="--log-net-log=$(cygpath -w "$file") --net-log-capture-mode=IncludeSensitive"
  echo "=== variant '$variant'"
  powershell -NoProfile -Command "Clear-DnsClientCache"
  bin/tst_view.exe publicPage > view.log 2>&1 &
  sleep 12
  powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name='msedgewebview2.exe'\" | Where-Object { \$_.CommandLine -notmatch '--type=' } | ForEach-Object { 'COMMAND ' + \$_.CommandLine }"
  wait
  grep -E "ENDS|PASS|FAIL|SKIP" view.log
  powershell -NoProfile -Command "Get-DnsClientCache | ForEach-Object { 'DNS ' + \$_.Entry } | Sort-Object -Unique"
  ls -la "$file" || true
  if [ -f "$file" ]; then python trials/repeats/hosts.py "$file"; fi
done
exit 0
