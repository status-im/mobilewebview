#!/bin/bash
# Do the tests notice when a part of the repairs is taken out?
# broken.sh <library> <build folder>
library=$1 build=$2 bad=0
engine=$library/mobilewebview/src/darwin/mobilewebviewbackend_darwin.mm

try() { # <program> <test> <file> <sed script>
    cp "$3" kept
    sed -i '' "$4" "$3"
    cmp -s kept "$3" && { echo "NOTHING CHANGED: $2"; bad=1; }
    cmake --build "$build" --parallel --target "$1" > broken.log 2>&1 || { echo "DOES NOT BUILD: $2"; tail -20 broken.log; bad=1; }
    if "$(find "$build" -name "$1" -type f -perm +111 | head -1)" "$2" > broken.txt 2>&1; then
        echo "STILL GREEN: $2"
        bad=1
    else
        echo "red as it should be: $2"
        grep -a -A 3 '^FAIL' broken.txt | head -8
    fi
    cp kept "$3"
}

grants=$library/mobilewebview/src/darwin/filegrants.mm
try tst_local_files htmlMayHaveAFileAddress "$grants" 's/self.handedOver = address;/self.handedOver = nil;/'
# Only the system of macOS 27 lets such a page read the files beside it.
[ "$(sw_vers -productVersion | cut -d. -f1)" -lt 27 ] || try tst_local_files htmlMayHaveAFileAddress "$grants" 's/(!access || isOneFile(access))/isOneFile(access)/; s/setOwnFileOnly(webView, true);//'
try tst_local_files htmlMayHaveAFileAddress "$engine" 's/ | QUrl::NormalizePathSegments//'
exit $bad
