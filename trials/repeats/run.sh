#!/bin/bash
# Runs a test many times: run.sh <times> <program> [functions...]
# Shows the log of the first runs that failed and what crashed in them.
times=$1; program=$2; shift 2
exe=$(find bin build -type f \( -name "$program.exe" -o -name "$program" \) 2>/dev/null | head -1)
cdb="/c/Program Files (x86)/Windows Kits/10/Debuggers/x64/cdb.exe"
ls -la "$cdb" || true
touch started
failed=0
for i in $(seq "$times"); do
  if "$exe" "$@" > repeat.log 2>&1; then
    echo "repeat $i of $program: passed"
    grep -E "MIXED|ENDS" repeat.log
    if [ "$SHOW" = 1 ] || grep -q WEIRD repeat.log; then tail -300 repeat.log; fi
  else
    failed=$((failed + 1))
    echo "repeat $i of $program: FAILED"
    if [ "$failed" -le 4 ]; then grep -v "^PASS" repeat.log | tail -400; fi
  fi
done
echo "REPEATED variant '$MWV_VARIANT' $program $*: $failed of $times failed"
command -v cygpath > /dev/null || exit 0
dumps=$(find "$(cygpath "$LOCALAPPDATA")" "$(cygpath "$APPDATA")" -name "*.dmp" -newer started 2>/dev/null)
echo "DUMPS:"; echo "$dumps"
if [ -x "$cdb" ]; then
  echo "$dumps" | head -3 | while read -r dump; do
    [ -n "$dump" ] || continue
    echo "=== $dump"
    timeout 240 "$cdb" -z "$(cygpath -w "$dump")" -y 'srv*C:\symbols*https://msdl.microsoft.com/download/symbols' \
      -c ".lines -e; .ecxr; kc 60; lm m msedge*; q" 2>&1 | tail -120
  done
fi
exit 0
