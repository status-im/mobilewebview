package org.mobilewebview;

import android.content.Context;
import android.util.Log;
import android.webkit.CookieManager;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicReference;

/**
 * Self-fetch download worker (ADR 0005). Reuses WebView cookies + User-Agent.
 * Registers completed files with the system Downloads UI (DownloadMediaStore.publishes).
 * Pause keeps the partial file; resume uses HTTP Range + append.
 */
final class DownloadFetcher {
    private static final String TAG = "MobileWebView";
    private static final int BUFFER_SIZE = 64 * 1024;
    private static final long PROGRESS_THROTTLE_MS = 100;

    interface Callbacks {
        void onProgress(long downloadId, long receivedBytes, long totalBytes);
        void onFinished(long downloadId, boolean ok, String error);
    }

    /** The view's local content: the grant checked when a copy opens the file, and the file. */
    interface Local {
        LocalReadGrant readGrant();

        LocalPreview.Documents localDocuments();
    }

    private enum State {
        RUNNING,
        PAUSING,
        // The file is whole, or the download has failed: only a cancel can still come.
        ENDING,
        // Cancelled, or superseded by the worker of a resume.
        STOPPED
    }

    /** One run of a download. A resume starts another one and never revives this one. */
    private static final class Worker {
        final AtomicReference<State> state = new AtomicReference<>(State.RUNNING);
        volatile Future<?> future;

        boolean isRunning() {
            return state.get() == State.RUNNING;
        }

        /** Keeps the whole file: a pause after the last byte comes too late. */
        boolean finish() {
            return state.compareAndSet(State.RUNNING, State.ENDING)
                    || state.compareAndSet(State.PAUSING, State.ENDING);
        }
    }

    private static final class Session {
        final String url;
        final String destination;
        volatile String userAgent;
        volatile boolean offTheRecord;
        volatile Context context;
        volatile Worker worker;
        // Whether the file at the destination is this download's own.
        private boolean opened = false;

        Session(String url, String destination, String userAgent, boolean offTheRecord,
                Context context) {
            this.url = url;
            this.destination = destination;
            this.userAgent = userAgent;
            this.offTheRecord = offTheRecord;
            this.context = context;
        }

        // The network can wake a stopped worker a minute later, when the path may be
        // another download's. So a worker touches the file only in the methods below,
        // and cancel() waits for them: once it returns, the path is free.

        /** Bytes kept from before a pause. */
        synchronized long keptBytes() {
            return opened && !DownloadIo.isContentUri(destination)
                    ? RangeFetchPolicy.existingFileLength(new File(destination)) : 0L;
        }

        /** Null for a stopped worker. */
        synchronized OutputStream open(Worker worker, long offset) throws Exception {
            if (!worker.isRunning()) {
                return null;
            }
            OutputStream out = DownloadIo.openDestination(destination, context, offset);
            opened = true;
            return out;
        }

        /** False for a stopped worker. */
        synchronized boolean write(Worker worker, OutputStream out, byte[] buf, int count)
                throws IOException {
            if (!worker.isRunning()) {
                return false;
            }
            out.write(buf, 0, count);
            return true;
        }

        /** Removes the file of a failed download. False for a stopped worker. */
        synchronized boolean abandon(Worker worker) {
            if (!worker.state.compareAndSet(State.RUNNING, State.ENDING)) {
                return false;
            }
            discard();
            return true;
        }

        /** Leaves a file that was there before, unless the download has written over it. */
        synchronized void discard() {
            if (opened || DownloadIo.isContentUri(destination)) {
                DownloadIo.cleanupPartial(destination, context);
            }
        }
    }

    private final ExecutorService mExecutor = Executors.newCachedThreadPool();
    private final Map<Long, Session> mSessions = new ConcurrentHashMap<>();
    private final Callbacks mCallbacks;
    private final Local mLocal;

    DownloadFetcher(Callbacks callbacks) {
        this(callbacks, null);
    }

    DownloadFetcher(Callbacks callbacks, Local local) {
        mCallbacks = callbacks;
        mLocal = local;
    }

    void start(long downloadId,
               String url,
               String destination,
               String userAgent,
               boolean offTheRecord,
               Context context) {
        cancel(downloadId);
        Session session = new Session(url, destination, userAgent, offTheRecord, context);
        mSessions.put(downloadId, session);
        startFetch(downloadId, session);
    }

    void pause(long downloadId) {
        Session session = mSessions.get(downloadId);
        if (session == null
                || !session.worker.state.compareAndSet(State.RUNNING, State.PAUSING)) {
            return;
        }
        session.worker.future.cancel(true);
        // Keep mSessions + partial file for resume. Do not call onFinished.
    }

    void resume(long downloadId, String userAgent, boolean offTheRecord, Context context) {
        Session session = mSessions.get(downloadId);
        if (session == null) {
            mCallbacks.onFinished(downloadId, false, "Resume data unavailable");
            return;
        }
        if (userAgent != null && !userAgent.isEmpty()) {
            session.userAgent = userAgent;
        }
        session.offTheRecord = offTheRecord;
        session.context = context;
        if (session.worker.state.compareAndSet(State.PAUSING, State.STOPPED)) {
            startFetch(downloadId, session);
        }
    }

    void cancel(long downloadId) {
        Session session = mSessions.remove(downloadId);
        if (session == null) {
            return;
        }
        session.worker.state.set(State.STOPPED);
        session.worker.future.cancel(true);
        if (DownloadIo.isContentUri(session.destination)) {
            // The provider may take its time, and the caller is the Qt thread.
            mExecutor.execute(session::discard);
        } else {
            session.discard();
        }
    }

    void cancelAll() {
        for (Long id : mSessions.keySet()) {
            cancel(id);
        }
    }

    private void startFetch(long downloadId, Session session) {
        final Worker worker = new Worker();
        session.worker = worker;
        worker.future = mExecutor.submit(() -> fetch(downloadId, session, worker));
    }

    private void fetch(long downloadId, Session session, Worker worker) {
        if (LocalReadGrant.isLocal(session.url)) {
            copyLocal(downloadId, session, worker);
            return;
        }
        HttpURLConnection conn = null;
        OutputStream out = null;
        try {
            long offset = session.keptBytes();
            URL current = new URL(session.url);
            int redirects = 0;
            while (true) {
                if (!worker.isRunning()) {
                    return;
                }

                conn = (HttpURLConnection) current.openConnection();
                conn.setInstanceFollowRedirects(false);
                conn.setConnectTimeout(30_000);
                conn.setReadTimeout(60_000);
                if (session.userAgent != null && !session.userAgent.isEmpty()) {
                    conn.setRequestProperty("User-Agent", session.userAgent);
                }
                String cookies = CookieManager.getInstance().getCookie(current.toString());
                if (cookies != null && !cookies.isEmpty()) {
                    conn.setRequestProperty("Cookie", cookies);
                }
                String range = RangeFetchPolicy.rangeHeader(offset);
                if (range != null) {
                    conn.setRequestProperty("Range", range);
                }

                int code = conn.getResponseCode();
                if (code >= 300 && code < 400) {
                    String location = conn.getHeaderField("Location");
                    conn.disconnect();
                    if (location == null || location.isEmpty() || ++redirects > 10) {
                        fail(downloadId, session, worker, "Too many redirects");
                        return;
                    }
                    current = new URL(current, location);
                    continue;
                }
                if (offset > 0 && (code == 200 || code == 416)) {
                    // The server does not go on from there: start over without Range.
                    conn.disconnect();
                    offset = 0;
                    continue;
                }
                if (code < 200 || code >= 300) {
                    fail(downloadId, session, worker, "HTTP " + code);
                    return;
                }
                break;
            }

            long total = conn.getContentLengthLong();
            if (RangeFetchPolicy.isPartialContent(conn.getResponseCode())) {
                total = RangeFetchPolicy.totalFromContentRange(
                    conn.getHeaderField("Content-Range"),
                    total >= 0 ? total + offset : -1);
            }

            out = session.open(worker, offset);
            if (out == null) {
                return;
            }
            try (InputStream in = conn.getInputStream()) {
                if (!copy(downloadId, session, worker, in, out, offset, total)) {
                    return;
                }
            }
            complete(downloadId, session, worker, conn.getContentType());
        } catch (Exception e) {
            fail(downloadId, session, worker, e, "Download failed: " + session.url);
        } finally {
            if (out != null) {
                try {
                    out.close();
                } catch (Exception ignored) {
                }
            }
            if (conn != null) {
                conn.disconnect();
            }
        }
    }

    // A content:// download: a copy of the one file the view's Read Grant lets
    // it copy out, checked right before the file opens.
    private void copyLocal(long downloadId, Session session, Worker worker) {
        try {
            if (mLocal == null || !mLocal.readGrant().permitsCopyOut(session.url)) {
                throw new IOException("The Read Grant does not cover the file");
            }
            LocalPreview.Documents files = mLocal.localDocuments();
            try (InputStream in = files.open(session.url)) {
                if (!worker.isRunning()) {
                    return;
                }
                long offset = session.keptBytes();
                skipFully(in, offset);
                long total = files.size(session.url);
                try (OutputStream out = session.open(worker, offset)) {
                    if (out == null
                            || !copy(downloadId, session, worker, in, out, offset, total)) {
                        return;
                    }
                }
            }
            complete(downloadId, session, worker, files.mimeType(session.url));
        } catch (Exception e) {
            // The URL stays out of the log: a content:// URI can carry an account.
            fail(downloadId, session, worker, e, "Local copy failed");
        }
    }

    // Copies in to out from the offset; false when the worker was stopped or superseded.
    private boolean copy(long downloadId, Session session, Worker worker,
                         InputStream in, OutputStream out, long offset, long total)
            throws IOException {
        byte[] buf = new byte[BUFFER_SIZE];
        long received = offset;
        long lastNotify = 0;
        int n;
        while ((n = in.read(buf)) != -1) {
            if (!session.write(worker, out, buf, n)) {
                return false;
            }
            received += n;
            long now = System.currentTimeMillis();
            if (now - lastNotify >= PROGRESS_THROTTLE_MS) {
                mCallbacks.onProgress(downloadId, received, total);
                lastNotify = now;
            }
        }
        if (worker.state.get() == State.STOPPED) {
            return false; // superseded on clean EOF — no stale progress or completion
        }
        mCallbacks.onProgress(downloadId, received, total >= 0 ? total : received);
        return true;
    }

    private void complete(long downloadId, Session session, Worker worker, String mimeType) {
        if (!worker.finish()) {
            return;
        }
        if (DownloadMediaStore.publishes(session.url, session.offTheRecord)) {
            DownloadMediaStore.registerCompleted(session.destination, session.context, mimeType);
        }
        end(downloadId, session, true, null);
    }

    private void fail(long downloadId, Session session, Worker worker, Exception e,
                      String logMessage) {
        if (worker.isRunning()) {
            Log.e(TAG, logMessage, e);
        }
        fail(downloadId, session, worker,
                e.getMessage() != null ? e.getMessage() : "Download failed");
    }

    private void fail(long downloadId, Session session, Worker worker, String error) {
        if (session.abandon(worker)) {
            end(downloadId, session, false, error);
        }
    }

    // Tells before the session goes: a resume that finds none reports a failure.
    private void end(long downloadId, Session session, boolean ok, String error) {
        if (mSessions.get(downloadId) == session) {
            mCallbacks.onFinished(downloadId, ok, error);
            mSessions.remove(downloadId, session);
        }
    }

    private static void skipFully(InputStream in, long count) throws IOException {
        long left = count;
        while (left > 0) {
            long skipped = in.skip(left);
            if (skipped <= 0) {
                if (in.read() < 0) {
                    throw new IOException("The file is shorter than the part already copied");
                }
                skipped = 1;
            }
            left -= skipped;
        }
    }
}
