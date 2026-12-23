#!/bin/bash
# usage: check.sh <std> <file>...: syntax check of Windows sources against Qt, mingw-w64 and the WebView2 SDK
std=$1; shift
Q=/qt/6.12.1/mingw_64/include
V=6.12.1
inc="-I/shim -I/check/shim -isystem $Q"
for m in QtCore QtGui QtQml QtQuick QtNetwork QtWebChannel QtTest QtQmlIntegration QtQmlModels QtOpenGL; do
  inc="$inc -isystem $Q/$m"
done
inc="$inc -isystem $Q/QtGui/$V -isystem $Q/QtGui/$V/QtGui -isystem $Q/QtCore/$V -isystem $Q/QtCore/$V/QtCore -isystem /sdk/build/native/include"
mkdir -p /shim
ln -sf /usr/share/mingw-w64/include/eventtoken.h /shim/EventToken.h
status=0
for f in "$@"; do
  x86_64-w64-mingw32-g++-posix -fsyntax-only -std=$std -Wall -Wextra -DNOMINMAX -DUNICODE -D_UNICODE $EXTRA $inc "$f" || status=1
done
exit $status
