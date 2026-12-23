#!/usr/bin/env bash
# Compile all of mobilewebview's Android Java against the SDK platform the
# Makefile builds with, then check the methods the C++ side looks up in it.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/java-android"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
ANDROID_JAR="$SDK/platforms/android-${ANDROID_COMPILE_SDK:-36}/android.jar"

if [ ! -f "$ANDROID_JAR" ]; then
  echo "Not found: $ANDROID_JAR. Set ANDROID_SDK_ROOT, or ANDROID_COMPILE_SDK to a platform you have." >&2
  exit 1
fi

rm -rf "$OUT"
mkdir -p "$OUT/stubs"

# androidx.webkit comes from the test stubs. They bring android classes of their
# own, so the real ones go first in the class path.
find "$ROOT/mobilewebview/android/tests/jvm" -name '*.java' -print0 | xargs -0 javac -d "$OUT/stubs"
CLASSPATH="$ANDROID_JAR:$OUT/stubs"

echo "Compiling Android Java against $ANDROID_JAR..."
javac -nowarn -d "$OUT" -cp "$CLASSPATH" \
  "$ROOT"/mobilewebview/android/src/org/mobilewebview/*.java \
  "$ROOT"/mobilewebview/android/tests/org/mobilewebview/JniSignaturesTest.java

java -cp "$OUT:$CLASSPATH" org.mobilewebview.JniSignaturesTest \
  "$ROOT/mobilewebview/src/android/mobilewebviewbackend_android.cpp"
