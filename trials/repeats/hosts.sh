#!/bin/bash
# Which hosts does the engine ask while a page of the web is on show? Its net
# log tells. Each part but "again" starts with an empty data folder, since the
# engine keeps what it has asked for.
export MWV_PUBLIC=1
data="$(cygpath "$LOCALAPPDATA")/tst_view/WebView2"
webview='HKLM:\SOFTWARE\Policies\Microsoft\Edge\WebView2'
edge='HKLM:\SOFTWARE\Policies\Microsoft\Edge'
policy() { powershell -NoProfile -Command "New-Item -Force -Path '$1' | Out-Null; New-ItemProperty -Force -Path '$1' -Name ExperimentationAndConfigurationServiceControl -PropertyType DWord -Value 0 | Out-Null; Get-ItemProperty -Path '$1'" | grep Experimentation; }
noPolicy() { powershell -NoProfile -Command "Remove-ItemProperty -Path '$1' -Name ExperimentationAndConfigurationServiceControl"; }
part() {
  file="$(cygpath "$LOCALAPPDATA")/net-$1.json"
  export MWV_ARGS="--log-net-log=$(cygpath -w "$file") --net-log-capture-mode=IncludeSensitive $2"
  if [ "$1" != again ]; then
    for i in 1 2 3 4 5 6; do rm -rf "$data" 2> /dev/null; [ -e "$data" ] || break; sleep 3; done
    [ -e "$data" ] && echo "the data folder is still there"
  fi
  echo "=== $1"
  bin/tst_view.exe publicPage 2>&1 | grep -E "ENDS|FAIL|SKIP"
  sleep 5
  python trials/repeats/hosts.py "$file"
}
part library
part again
part quiet --disable-background-networking
policy "$webview"; part policy-of-webview2; noPolicy "$webview"
policy "$edge"; part policy-of-edge; noPolicy "$edge"
part library-at-the-end
exit 0
