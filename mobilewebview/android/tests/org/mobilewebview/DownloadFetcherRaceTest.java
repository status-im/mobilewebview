package org.mobilewebview;

import android.content.ContentResolver;
import android.content.Context;
import android.media.MediaScannerConnection;
import android.net.Uri;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.List;
import java.util.Random;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.Executors;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.locks.LockSupport;
import java.util.function.BooleanSupplier;

/**
 * Stopped workers: a worker parks in a blocking read, the user pauses or cancels,
 * and the network wakes it much later. It must neither touch the file at its path,
 * which may be another download's by then, nor report.
 */
public final class DownloadFetcherRaceTest {
    private static final byte[] PAYLOAD = "0123456789".getBytes();
    private static final byte[] OTHER = "a file of another download".getBytes();
    private static final int FIRST_CHUNK = 4;

    private static final class RecordedFinish {
        final boolean ok;
        final String error;

        RecordedFinish(boolean ok, String error) {
            this.ok = ok;
            this.error = error;
        }
    }

    public static void main(String[] args) throws Exception {
        pausedThenResumedDownloadSurvivesStaleWorkerDeath();
        stoppedWorkerLeavesTheNextFileAlone();
        supersededWorkerLeavesTheFileAlone();
        stoppedLocalCopyLeavesTheFileAlone();
        pausedDownloadHearsNoAnswer();
        resumedWorkerWaitsForTheLastWrite();
        pausesWithoutAGapKeepEveryByte();
        resumeWithoutAPauseChangesNothing();
        cancelWhileTheFileOpensLeavesNothing();
        cancelDoesNotWaitForTheProvider();
        pauseAfterTheLastByteComesTooLate();
        cancelAfterTheLastByteLeavesNothing();
        downloadWithoutAnAnswerLeavesTheFileThatWasThere();
        resumeBeforeTheFirstByteStartsFromZero();
        failedResumeLeavesNoPartialFile();
        resumeStartsOverWhenTheServerDoesNotGoOn();
        System.out.println("DownloadFetcherRaceTest passed");
        // DownloadFetcher pool threads idle for 60s before the JVM may exit.
        System.exit(0);
    }

    private static void pausedThenResumedDownloadSurvivesStaleWorkerDeath() throws Exception {
        File dest = File.createTempFile("mwv-race-", ".bin");
        //noinspection ResultOfMethodCallIgnored
        dest.delete();

        ConcurrentLinkedQueue<HttpExchange> parked = new ConcurrentLinkedQueue<>();
        HttpServer server = HttpServer.create(new InetSocketAddress(0), 0);
        server.createContext("/file", exchange -> {
            String range = exchange.getRequestHeaders().getFirst("Range");
            if (range == null) {
                // Worker A: first chunk, then hold the connection open.
                exchange.getResponseHeaders().set("Content-Type", "application/octet-stream");
                exchange.sendResponseHeaders(200, PAYLOAD.length);
                OutputStream out = exchange.getResponseBody();
                out.write(PAYLOAD, 0, FIRST_CHUNK);
                out.flush();
                parked.add(exchange); // intentionally not closed
                return;
            }
            // Worker B: honour "bytes=N-" with a 206 and the remainder.
            long offset = Long.parseLong(range.substring("bytes=".length(), range.length() - 1));
            int remaining = PAYLOAD.length - (int) offset;
            exchange.getResponseHeaders().set("Content-Range",
                    "bytes " + offset + "-" + (PAYLOAD.length - 1) + "/" + PAYLOAD.length);
            exchange.sendResponseHeaders(206, remaining);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(PAYLOAD, (int) offset, remaining);
            }
        });
        server.start();

        CountDownLatch firstProgress = new CountDownLatch(1);
        CountDownLatch finished = new CountDownLatch(1);
        List<RecordedFinish> finishes = new CopyOnWriteArrayList<>();

        DownloadFetcher fetcher = new DownloadFetcher(new DownloadFetcher.Callbacks() {
            @Override
            public void onProgress(long downloadId, long receivedBytes, long totalBytes) {
                if (receivedBytes >= FIRST_CHUNK) {
                    firstProgress.countDown();
                }
            }

            @Override
            public void onFinished(long downloadId, boolean ok, String error) {
                finishes.add(new RecordedFinish(ok, error));
                finished.countDown();
            }
        });

        try {
            String url = "http://127.0.0.1:" + server.getAddress().getPort() + "/file";
            fetcher.start(1L, url, dest.getAbsolutePath(), "UA-test", true, null);

            TestAssert.assertTrue("worker A never reported progress",
                    firstProgress.await(10, TimeUnit.SECONDS));

            fetcher.pause(1L);
            // Give the partial write a moment to land before resume computes its offset.
            waitForFileLength(dest, FIRST_CHUNK);

            fetcher.resume(1L, "UA-test", true, null);
            TestAssert.assertTrue("worker B never finished",
                    finished.await(10, TimeUnit.SECONDS));

            // Kill worker A's parked connection after B is done: its interrupt/EOF
            // must not be treated as this download's outcome.
            for (HttpExchange exchange : parked) {
                exchange.close();
            }
            Thread.sleep(500);

            TestAssert.assertEquals(1, finishes.size());
            TestAssert.assertTrue("resumed download must finish ok, got: "
                    + finishes.get(0).error, finishes.get(0).ok);
            TestAssert.assertTrue("file must survive the stale worker", dest.exists());
            byte[] written = Files.readAllBytes(dest.toPath());
            TestAssert.assertEquals(PAYLOAD.length, written.length);
            for (int i = 0; i < PAYLOAD.length; ++i) {
                TestAssert.assertEquals(PAYLOAD[i], written[i]);
            }
        } finally {
            server.stop(0);
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    private static void waitForFileLength(File file, long atLeast) throws InterruptedException {
        for (int i = 0; i < 100; ++i) {
            if (file.length() >= atLeast) {
                return;
            }
            Thread.sleep(20);
        }
        throw new AssertionError("partial file never reached " + atLeast + " bytes");
    }

    /** How the user stops a download for good. */
    private enum Stop {
        CANCEL, PAUSE_AND_CANCEL, CLOSE_VIEW;

        void apply(DownloadFetcher fetcher) {
            if (this == PAUSE_AND_CANCEL) {
                fetcher.pause(1L);
            }
            if (this == CLOSE_VIEW) {
                fetcher.cancelAll();
            } else {
                fetcher.cancel(1L);
            }
        }
    }

    /** What wakes a worker that waits for the network. */
    private enum Wake {
        BYTES, END, REDIRECT, SERVER_ERROR;

        /** Those that can come once the server has sent that many bytes. */
        static List<Wake> after(int bytes) {
            return bytes > 0 ? Arrays.asList(BYTES, END) : Arrays.asList(values());
        }
    }

    private static void stoppedWorkerLeavesTheNextFileAlone() throws Exception {
        for (Stop stop : Stop.values()) {
            for (int sent : new int[] {0, FIRST_CHUNK}) {
                for (Wake wake : Wake.after(sent)) {
                    String name = stop + " after " + sent + " bytes, " + wake;
                    try (Transfer transfer = new Transfer()) {
                        transfer.start();
                        Request request = transfer.request();
                        transfer.receive(request, sent);
                        stop.apply(transfer.fetcher);
                        transfer.assertFile(name + ", right after the stop", null);
                        Files.write(transfer.dest.toPath(), OTHER);
                        transfer.wakeStopped(name, request, wake, 0);
                        transfer.assertFile(name, OTHER);
                        transfer.assertTold(name);
                    }
                }
            }
        }
    }

    private static void supersededWorkerLeavesTheFileAlone() throws Exception {
        for (int sent : new int[] {0, FIRST_CHUNK}) {
            for (Wake wake : Wake.after(sent)) {
                for (boolean finished : new boolean[] {true, false}) {
                    String name = "after " + sent + " bytes, " + wake
                            + (finished ? " after the end" : " in the middle");
                    try (Transfer transfer = new Transfer()) {
                        transfer.start();
                        Request first = transfer.request();
                        transfer.receive(first, sent);
                        transfer.pauseAndResume();
                        Request second = transfer.request();
                        transfer.receive(second, 3);
                        if (finished) {
                            second.sendRest();
                            transfer.waitForWorkers(1);
                        }
                        transfer.wakeStopped(name, first, wake, finished ? 0 : 1);
                        if (!finished) {
                            second.sendRest();
                            transfer.waitForWorkers(0);
                        }
                        transfer.assertFile(name, PAYLOAD);
                        transfer.assertTold(name, "ok");
                    }
                }
            }
        }
    }

    private static void stoppedLocalCopyLeavesTheFileAlone() throws Exception {
        for (boolean resumed : new boolean[] {true, false}) {
            String name = resumed ? "resumed copy" : "cancelled copy";
            SlowFile file = new SlowFile();
            try (Transfer transfer = new Transfer(PAYLOAD, false, file)) {
                transfer.fetcher.start(1L, SlowFile.URL, transfer.dest.getPath(), "", true, null);
                waitUntil("no progress", () -> transfer.received == FIRST_CHUNK);
                if (resumed) {
                    transfer.pauseAndResume();
                } else {
                    transfer.fetcher.cancel(1L);
                    Files.write(transfer.dest.toPath(), OTHER);
                }
                file.rest.release(2);
                transfer.waitForWorkers(0);
                transfer.assertFile(name, resumed ? PAYLOAD : OTHER);
                transfer.assertTold(name, resumed ? new String[] {"ok"} : new String[0]);
            }
        }
    }

    private static void pausedDownloadHearsNoAnswer() throws Exception {
        for (Wake wake : Wake.values()) {
            try (Transfer transfer = new Transfer()) {
                transfer.start();
                Request request = transfer.request();
                transfer.fetcher.pause(1L);
                transfer.wakeStopped(wake.toString(), request, wake, 0);
                transfer.assertFile(wake.toString(), null);
                transfer.assertTold(wake.toString());
            }
        }
    }

    private static void resumedWorkerWaitsForTheLastWrite() throws Exception {
        SlowDocument document = new SlowDocument();
        try (Transfer transfer = new Transfer()) {
            transfer.startInto(document);
            transfer.request().sendRest();
            waitUntil("no write", () -> document.calls.contains("write"));
            transfer.pauseAndResume();
            TestAssert.assertNull(transfer.requests.poll(200, TimeUnit.MILLISECONDS));
            document.taken.release();
            transfer.request();
        }
    }

    // Every pause stops a worker between two chunks, or in the middle of one.
    private static void pausesWithoutAGapKeepEveryByte() throws Exception {
        byte[] body = new byte[1 << 20];
        new Random(1).nextBytes(body);
        for (int i = 0; i < 60; ++i) {
            try (Transfer transfer = new Transfer(body, true, null)) {
                transfer.start();
                long received = 0;
                while (transfer.finishes.isEmpty()) {
                    if (transfer.received > received) {
                        received = transfer.received;
                        transfer.pauseAndResume();
                    }
                }
                transfer.waitForWorkers(0);
                transfer.assertFile("download " + i, body);
                // The last resume can come after the end, when there is nothing to resume.
                TestAssert.assertEquals("ok", transfer.finishes.get(0));
            }
        }
    }

    private static void resumeWithoutAPauseChangesNothing() throws Exception {
        try (Transfer transfer = new Transfer()) {
            transfer.start();
            Request request = transfer.request();
            transfer.resume();
            request.sendRest();
            transfer.waitForWorkers(0);
            transfer.assertFile("resumed", PAYLOAD);
            transfer.assertTold("resumed", "ok");
        }
    }

    private static void cancelWhileTheFileOpensLeavesNothing() throws Exception {
        Random random = new Random(1);
        for (int i = 0; i < 100; ++i) {
            try (Transfer transfer = new Transfer(PAYLOAD, true, null)) {
                transfer.start();
                TestAssert.assertTrue("no request came, told " + transfer.finishes,
                        transfer.answered.await(10, TimeUnit.SECONDS));
                LockSupport.parkNanos(random.nextInt(300_000));
                transfer.fetcher.cancel(1L);
                transfer.waitForWorkers(0);
                if (transfer.finishes.isEmpty()) {
                    transfer.assertFile("download " + i, null);
                }
            }
        }
    }

    private static void cancelDoesNotWaitForTheProvider() throws Exception {
        SlowDocument document = new SlowDocument();
        try (Transfer transfer = new Transfer()) {
            transfer.startInto(document);
            Request request = transfer.request();
            request.send(FIRST_CHUNK);
            waitUntil("no write", () -> document.calls.contains("write"));
            transfer.fetcher.cancel(1L);
            document.calls.add("cancelled");
            document.taken.release();
            waitUntil("the document stays", () -> document.calls.contains("delete"));
            transfer.wakeStopped("cancelled", request, Wake.BYTES, 0);
            TestAssert.assertEquals(
                    Arrays.asList("open", "write", "cancelled", "written", "delete"), document.calls);
        }
    }

    private static void pauseAfterTheLastByteComesTooLate() throws Exception {
        try (Transfer transfer = new Transfer()) {
            transfer.onWhole = () -> transfer.fetcher.pause(1L);
            transfer.downloadOnTheRecord();
            transfer.assertFile("paused", PAYLOAD);
            transfer.assertTold("paused", "ok");
        }
        // A long file is on its way into the system Downloads for seconds.
        for (boolean publishing : new boolean[] {true, false}) {
            String name = publishing ? "resumed while publishing" : "resumed at the end";
            try (Transfer transfer = new Transfer()) {
                MediaScannerConnection.onScan = publishing ? transfer::pauseAndResume : null;
                transfer.onFinish = publishing ? null : transfer::pauseAndResume;
                transfer.downloadOnTheRecord();
                transfer.assertFile(name, PAYLOAD);
                transfer.assertTold(name, "ok");
                TestAssert.assertTrue(name + ": a second request", transfer.requests.isEmpty());
            }
        }
    }

    private static void cancelAfterTheLastByteLeavesNothing() throws Exception {
        for (boolean publishing : new boolean[] {false, true}) {
            String name = publishing ? "cancelled while publishing" : "cancelled before publishing";
            try (Transfer transfer = new Transfer()) {
                Runnable cancel = () -> transfer.fetcher.cancel(1L);
                transfer.onWhole = publishing ? null : cancel;
                MediaScannerConnection.onScan = publishing ? cancel : null;
                transfer.downloadOnTheRecord();
                transfer.assertFile(name, null);
                transfer.assertTold(name);
            }
        }
    }

    private static void downloadWithoutAnAnswerLeavesTheFileThatWasThere() throws Exception {
        for (boolean cancelled : new boolean[] {true, false}) {
            try (Transfer transfer = new Transfer()) {
                Files.write(transfer.dest.toPath(), OTHER);
                transfer.start();
                Request request = transfer.request();
                if (cancelled) {
                    transfer.fetcher.cancel(1L);
                }
                transfer.wake(request, Wake.END);
                transfer.waitForWorkers(0);
                transfer.assertFile(cancelled ? "cancelled" : "failed", OTHER);
            }
        }
    }

    private static void resumeBeforeTheFirstByteStartsFromZero() throws Exception {
        try (Transfer transfer = new Transfer()) {
            Files.write(transfer.dest.toPath(), OTHER);
            transfer.start();
            transfer.request();
            transfer.pauseAndResume();
            Request second = transfer.request();
            TestAssert.assertNull(second.range);
            second.sendRest();
            transfer.waitForWorkers(1);
            transfer.assertFile("resumed", PAYLOAD);
        }
    }

    private static void failedResumeLeavesNoPartialFile() throws Exception {
        for (Wake wake : new Wake[] {Wake.SERVER_ERROR, Wake.END}) {
            try (Transfer transfer = new Transfer()) {
                transfer.start();
                transfer.receive(transfer.request(), FIRST_CHUNK);
                transfer.pauseAndResume();
                transfer.wake(transfer.request(), wake);
                transfer.waitForWorkers(1);
                transfer.assertFile(wake.toString(), null);
                TestAssert.assertEquals(1, transfer.finishes.size());
                TestAssert.assertFalse(wake + ": told ok", transfer.finishes.contains("ok"));
            }
        }
    }

    private static void resumeStartsOverWhenTheServerDoesNotGoOn() throws Exception {
        for (int code : new int[] {200, 416}) {
            try (Transfer transfer = new Transfer()) {
                transfer.start();
                transfer.receive(transfer.request(), FIRST_CHUNK);
                transfer.pauseAndResume();
                Request rest = transfer.request();
                TestAssert.assertEquals("bytes=" + FIRST_CHUNK + "-", rest.range);
                rest.refuse(code);
                Request whole = transfer.request();
                TestAssert.assertNull(whole.range);
                whole.sendRest();
                transfer.waitForWorkers(1);
                transfer.assertFile("HTTP " + code, PAYLOAD);
                transfer.assertTold("HTTP " + code, "ok");
            }
        }
    }

    /** A request for the file, answered part by part. */
    private static final class Request {
        final HttpExchange exchange;
        final String range;
        final byte[] body;
        int position;

        Request(HttpExchange exchange, byte[] body) {
            this.exchange = exchange;
            this.body = body;
            range = exchange.getRequestHeaders().getFirst("Range");
            position = range == null ? 0
                    : Integer.parseInt(range.substring("bytes=".length(), range.length() - 1));
        }

        void send(int count) throws IOException {
            if (exchange.getResponseCode() == -1) {
                exchange.sendResponseHeaders(range == null ? 200 : 206, body.length - position);
            }
            exchange.getResponseBody().write(body, position, count);
            exchange.getResponseBody().flush();
            position += count;
        }

        void sendRest() throws IOException {
            send(body.length - position);
            exchange.close();
        }

        void refuse(int code) throws IOException {
            exchange.sendResponseHeaders(code, -1);
            exchange.close();
        }
    }

    /** Download 1, and a server that answers when the test says so, or at once. */
    private static final class Transfer implements DownloadFetcher.Callbacks, AutoCloseable {
        final BlockingQueue<Request> requests = new LinkedBlockingQueue<>();
        final CountDownLatch answered = new CountDownLatch(1);
        final List<String> finishes = new CopyOnWriteArrayList<>();
        final DownloadFetcher fetcher;
        // On macOS another program's server on 127.0.0.1 can hide a port bound without an address.
        final HttpServer server = HttpServer.create(new InetSocketAddress("127.0.0.1", 0), 0);
        final String url = "http://127.0.0.1:" + server.getAddress().getPort() + "/file";
        final File dest = File.createTempFile("mwv-race-", ".bin");
        volatile long received = 0;
        /** Runs when the progress shows the whole file. */
        volatile Runnable onWhole = null;
        volatile Runnable onFinish = null;
        // The JVM repeats a request whose connection ends without an answer.
        volatile boolean refusesRequests = false;

        Transfer() throws IOException {
            this(PAYLOAD, false, null);
        }

        Transfer(byte[] body, boolean answersAtOnce, DownloadFetcher.Local local)
                throws IOException {
            fetcher = new DownloadFetcher(this, local);
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
            server.setExecutor(Executors.newCachedThreadPool());
            server.createContext("/file", exchange -> {
                Request request = new Request(exchange, body);
                if (refusesRequests) {
                    exchange.close();
                } else if (!answersAtOnce) {
                    requests.add(request);
                } else if (request.position == body.length) {
                    request.refuse(416);
                } else {
                    answered.countDown();
                    request.sendRest();
                }
            });
            server.start();
        }

        void start() {
            fetcher.start(1L, url, dest.getPath(), "UA-test", true, null);
        }

        void startInto(SlowDocument document) {
            fetcher.start(1L, url, "content://downloads/1", "UA-test", true, document.context());
        }

        /** A whole download that goes to the system Downloads as well. */
        void downloadOnTheRecord() throws Exception {
            fetcher.start(1L, url, dest.getPath(), "UA-test", false, new Context());
            Request request = request();
            receive(request, FIRST_CHUNK);
            request.sendRest();
            waitForWorkers(0);
        }

        void resume() {
            fetcher.resume(1L, "UA-test", true, null);
        }

        void pauseAndResume() {
            fetcher.pause(1L);
            resume();
        }

        Request request() throws InterruptedException {
            Request request = requests.poll(10, TimeUnit.SECONDS);
            TestAssert.assertTrue("no request came, told " + finishes, request != null);
            return request;
        }

        void receive(Request request, int count) throws Exception {
            if (count > 0) {
                received = 0;
                request.send(count);
                waitUntil("no progress", () -> received == request.position);
            }
        }

        void wake(Request request, Wake wake) throws IOException {
            switch (wake) {
                case BYTES:
                    request.sendRest();
                    break;
                case REDIRECT:
                    request.exchange.getResponseHeaders().set("Location", "/file");
                    request.refuse(302);
                    break;
                case SERVER_ERROR:
                    request.refuse(503);
                    break;
                default:
                    refusesRequests = true;
                    request.exchange.close();
                    break;
            }
        }

        /** Nobody may hear of the worker's end, which leaves that many others. */
        void wakeStopped(String name, Request request, Wake wake, int others) throws Exception {
            received = -1;
            wake(request, wake);
            waitForWorkers(others);
            TestAssert.assertTrue(name + ": progress of a stopped worker", received == -1);
        }

        /** Until so many workers are left. */
        void waitForWorkers(int count) throws InterruptedException {
            String fetch = DownloadFetcher.class.getName() + ".fetch";
            waitUntil("a worker does not end", () -> count
                    == Thread.getAllStackTraces().values().stream()
                    .filter(stack -> Arrays.stream(stack).anyMatch(
                            frame -> (frame.getClassName() + "." + frame.getMethodName()).equals(fetch)))
                    .count());
        }

        void assertFile(String name, byte[] expected) throws IOException {
            byte[] actual = dest.exists() ? Files.readAllBytes(dest.toPath()) : null;
            TestAssert.assertTrue(name + ": the file is "
                    + (actual == null ? "gone" : actual.length + " bytes long and wrong"),
                    Arrays.equals(expected, actual));
        }

        void assertTold(String name, String... expected) {
            TestAssert.assertTrue(name + ": told " + finishes,
                    finishes.equals(Arrays.asList(expected)));
        }

        @Override
        public void onProgress(long downloadId, long receivedBytes, long totalBytes) {
            received = receivedBytes;
            if (receivedBytes == totalBytes && onWhole != null) {
                onWhole.run();
            }
        }

        @Override
        public void onFinished(long downloadId, boolean ok, String error) {
            finishes.add(ok ? "ok" : error);
            Runnable once = onFinish;
            onFinish = null;
            if (once != null) {
                once.run();
            }
        }

        @Override
        public void close() {
            MediaScannerConnection.onScan = null;
            server.stop(0);
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    /** A content:// target whose provider takes bytes when the test says so. */
    private static final class SlowDocument extends ContentResolver {
        final List<String> calls = new CopyOnWriteArrayList<>();
        final Semaphore taken = new Semaphore(0);

        Context context() {
            return new Context() {
                @Override
                public ContentResolver getContentResolver() {
                    return SlowDocument.this;
                }
            };
        }

        @Override
        public OutputStream openOutputStream(Uri uri, String mode) {
            calls.add("open");
            return new ByteArrayOutputStream() {
                @Override
                public void write(byte[] buf, int from, int count) {
                    calls.add("write");
                    acquire(taken);
                    calls.add("written");
                }
            };
        }

        @Override
        public int delete(Uri uri, String where, String[] selectionArgs) {
            calls.add("delete");
            return 1;
        }
    }

    /** The previewed file, whose provider gives the second part when the test says so. */
    private static final class SlowFile implements DownloadFetcher.Local, LocalPreview.Documents {
        static final String URL = "content://media/external/video/media/12";
        final Semaphore rest = new Semaphore(0);

        @Override public LocalReadGrant readGrant() { return LocalReadGrant.forPreview(URL, ""); }
        @Override public LocalPreview.Documents localDocuments() { return this; }
        @Override public LocalPreview.PdfDocument openIfPdf(String url) { return null; }
        @Override public String displayName(String url) { return "name"; }
        @Override public String mimeType(String url) { return "video/mp4"; }
        @Override public long size(String url) { return PAYLOAD.length; }

        @Override public InputStream open(String url) {
            return new ByteArrayInputStream(PAYLOAD) {
                @Override
                public int read(byte[] buf, int from, int count) {
                    if (pos == FIRST_CHUNK) {
                        acquire(rest);
                    }
                    return super.read(buf, from, pos < FIRST_CHUNK ? FIRST_CHUNK : count);
                }
            };
        }
    }

    // Like a read from the network, an interrupt does not end it.
    private static void acquire(Semaphore semaphore) {
        while (true) {
            try {
                semaphore.tryAcquire(5, TimeUnit.SECONDS);
                return;
            } catch (InterruptedException ignored) {
            }
        }
    }

    private static void waitUntil(String failure, BooleanSupplier condition)
            throws InterruptedException {
        for (int i = 0; i < 2000 && !condition.getAsBoolean(); ++i) {
            Thread.sleep(5);
        }
        TestAssert.assertTrue(failure, condition.getAsBoolean());
    }
}
