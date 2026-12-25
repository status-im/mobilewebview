#!/usr/bin/env bash
# Compile and run JVM unit tests for mobilewebview Android helpers (pure Java, no android.jar).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/java-tests"
ANDROID_SRC="$ROOT/mobilewebview/android/src/org/mobilewebview"
ANDROID_TEST="$ROOT/mobilewebview/android/tests/org/mobilewebview"
JVM_SHADOW="$ROOT/mobilewebview/android/tests/jvm"

mkdir -p "$OUT"

SOURCES=(
  "$JVM_SHADOW/android/content/Context.java"
  "$JVM_SHADOW/android/util/Log.java"
  "$JVM_SHADOW/android/webkit/ValueCallback.java"
  "$JVM_SHADOW/android/webkit/JavascriptInterface.java"
  "$JVM_SHADOW/android/webkit/WebView.java"
  "$JVM_SHADOW/android/webkit/WebResourceResponse.java"
  "$JVM_SHADOW/android/webkit/CookieManager.java"
  "$JVM_SHADOW/android/webkit/WebSettings.java"
  "$JVM_SHADOW/android/webkit/WebStorage.java"
  "$JVM_SHADOW/androidx/webkit/WebViewFeature.java"
  "$JVM_SHADOW/androidx/webkit/WebViewCompat.java"
  "$JVM_SHADOW/androidx/webkit/ScriptHandler.java"
  "$JVM_SHADOW/androidx/webkit/WebMessageCompat.java"
  "$JVM_SHADOW/androidx/webkit/JavaScriptReplyProxy.java"
  "$JVM_SHADOW/androidx/webkit/WebStorageCompat.java"
  "$JVM_SHADOW/androidx/webkit/Profile.java"
  "$JVM_SHADOW/androidx/webkit/ProfileStore.java"
  "$JVM_SHADOW/android/net/Uri.java"
  "$JVM_SHADOW/android/content/ContentResolver.java"
  "$JVM_SHADOW/android/content/ContentValues.java"
  "$JVM_SHADOW/android/media/MediaScannerConnection.java"
  "$JVM_SHADOW/android/os/Build.java"
  "$JVM_SHADOW/android/os/Handler.java"
  "$JVM_SHADOW/android/os/Looper.java"
  "$JVM_SHADOW/android/os/Environment.java"
  "$JVM_SHADOW/android/provider/MediaStore.java"
  "$ANDROID_SRC/WebViewProfileManager.java"
  "$ANDROID_SRC/DataClearManager.java"
  "$ANDROID_SRC/OriginUtils.java"
  "$ANDROID_SRC/BridgeScriptBuilder.java"
  "$ANDROID_SRC/PendingActionQueue.java"
  "$ANDROID_SRC/WebViewUrlPolicy.java"
  "$ANDROID_SRC/BridgeInjectorHost.java"
  "$ANDROID_SRC/BridgeState.java"
  "$ANDROID_SRC/PageScript.java"
  "$ANDROID_SRC/ScriptGuard.java"
  "$ANDROID_SRC/ScriptInjectionPhase.java"
  "$ANDROID_SRC/BridgeScriptInjector.java"
  "$ANDROID_SRC/RangeFetchPolicy.java"
  "$ANDROID_SRC/DownloadProbe.java"
  "$ANDROID_SRC/RequestUserAgent.java"
  "$ANDROID_SRC/LocalReadGrant.java"
  "$ANDROID_SRC/PreviewHtml.java"
  "$ANDROID_SRC/PdfViewer.java"
  "$ANDROID_SRC/MediaPage.java"
  "$ANDROID_SRC/PdfTextLayer.java"
  "$ANDROID_SRC/LocalPreview.java"
  "$ANDROID_SRC/PreviewCopies.java"
  "$ANDROID_SRC/WebViewSettingsPolicy.java"
  "$ANDROID_SRC/ProbeRequest.java"
  "$ANDROID_SRC/DownloadIo.java"
  "$ANDROID_SRC/DownloadMediaStore.java"
  "$ANDROID_SRC/DownloadFetcher.java"
  "$ANDROID_SRC/SelfFetchDownloads.java"
  "$ANDROID_SRC/NativeBridgeHost.java"
  "$ANDROID_SRC/MobileWebViewNativeBridge.java"
  "$ANDROID_SRC/PageMessageListener.java"
  "$ANDROID_SRC/MediaPlaybackTracker.java"
  "$ANDROID_SRC/RendererRecovery.java"
  "$ANDROID_SRC/PageOnShow.java"
  "$ANDROID_SRC/MessageOrder.java"
  "$ANDROID_TEST/OriginUtilsTest.java"
  "$ANDROID_TEST/BridgeScriptBuilderTest.java"
  "$ANDROID_TEST/MobileWebViewPendingActionsTest.java"
  "$ANDROID_TEST/WebViewUrlPolicyTest.java"
  "$ANDROID_TEST/TestAssert.java"
  "$ANDROID_TEST/FakePages.java"
  "$ANDROID_TEST/FakeBridgeInjectorHost.java"
  "$ANDROID_TEST/FakeNativeBridgeHost.java"
  "$ANDROID_TEST/ScriptGuardTest.java"
  "$ANDROID_TEST/BridgeScriptInjectorTest.java"
  "$ANDROID_TEST/WebViewProfileManagerTest.java"
  "$ANDROID_TEST/DataClearManagerTest.java"
  "$ANDROID_TEST/RangeFetchPolicyTest.java"
  "$ANDROID_TEST/DownloadProbeTest.java"
  "$ANDROID_TEST/RequestUserAgentTest.java"
  "$ANDROID_TEST/WebViewSettingsPolicyTest.java"
  "$ANDROID_TEST/LocalReadGrantTest.java"
  "$ANDROID_TEST/PdfViewerTest.java"
  "$ANDROID_TEST/PreviewHtmlTest.java"
  "$ANDROID_TEST/PdfTextLayerTest.java"
  "$ANDROID_TEST/LocalPreviewTest.java"
  "$ANDROID_TEST/PreviewCopiesTest.java"
  "$ANDROID_TEST/ProbeRequestTest.java"
  "$ANDROID_TEST/DownloadFetcherRaceTest.java"
  "$ANDROID_TEST/DownloadMediaStoreTest.java"
  "$ANDROID_TEST/SelfFetchDownloadsTest.java"
  "$ANDROID_TEST/MobileWebViewNativeBridgeTest.java"
  "$ANDROID_TEST/PageMessageListenerTest.java"
  "$ANDROID_TEST/MediaPlaybackTrackerTest.java"
  "$ANDROID_TEST/RendererRecoveryTest.java"
  "$ANDROID_TEST/PageOnShowTest.java"
  "$ANDROID_TEST/MessageOrderTest.java"
)

echo "Compiling Java tests..."
javac -d "$OUT" "${SOURCES[@]}"

TESTS=(
  org.mobilewebview.OriginUtilsTest
  org.mobilewebview.BridgeScriptBuilderTest
  org.mobilewebview.MobileWebViewPendingActionsTest
  org.mobilewebview.WebViewUrlPolicyTest
  org.mobilewebview.ScriptGuardTest
  org.mobilewebview.BridgeScriptInjectorTest
  org.mobilewebview.WebViewProfileManagerTest
  org.mobilewebview.DataClearManagerTest
  org.mobilewebview.RangeFetchPolicyTest
  org.mobilewebview.DownloadProbeTest
  org.mobilewebview.RequestUserAgentTest
  org.mobilewebview.WebViewSettingsPolicyTest
  org.mobilewebview.LocalReadGrantTest
  org.mobilewebview.PdfViewerTest
  org.mobilewebview.PreviewHtmlTest
  org.mobilewebview.PdfTextLayerTest
  org.mobilewebview.LocalPreviewTest
  org.mobilewebview.PreviewCopiesTest
  org.mobilewebview.ProbeRequestTest
  org.mobilewebview.DownloadFetcherRaceTest
  org.mobilewebview.DownloadMediaStoreTest
  org.mobilewebview.SelfFetchDownloadsTest
  org.mobilewebview.MobileWebViewNativeBridgeTest
  org.mobilewebview.PageMessageListenerTest
  org.mobilewebview.MediaPlaybackTrackerTest
  org.mobilewebview.RendererRecoveryTest
  org.mobilewebview.PageOnShowTest
  org.mobilewebview.MessageOrderTest
)

for test in "${TESTS[@]}"; do
  echo "Running $test..."
  java -Dmwv.tests="$ROOT/mobilewebview/tests" -cp "$OUT" "$test"
done

echo "All Java tests passed."
