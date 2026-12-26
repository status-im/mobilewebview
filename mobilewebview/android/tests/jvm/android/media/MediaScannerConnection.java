package android.media;

import android.content.Context;
import android.net.Uri;

/** Minimal JVM-test stub; not used on device. */
public final class MediaScannerConnection {
    public interface OnScanCompletedListener {
        void onScanCompleted(String path, Uri uri);
    }

    /** Runs in place of the scan. */
    public static volatile Runnable onScan = null;

    private MediaScannerConnection() {
    }

    public static void scanFile(Context context,
                                String[] paths,
                                String[] mimeTypes,
                                OnScanCompletedListener callback) {
        final Runnable hook = onScan;
        if (hook != null) {
            hook.run();
        }
    }
}
