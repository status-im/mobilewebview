package org.mobilewebview;

import android.content.Context;
import android.webkit.WebSettings;

import com.sun.net.httpserver.HttpExchange;
import com.sun.net.httpserver.HttpServer;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/**
 * The User-Agent a self-fetch download actually sends, for start and resume.
 * Both run on the Qt thread, so they must not depend on the WebView.
 */
public final class SelfFetchDownloadsTest {
    private static final byte[] PAYLOAD = "0123456789".getBytes();
    private static final int FIRST_CHUNK = 4;

    public static void main(String[] args) throws Exception {
        startSendsPlatformDefaultWhenHostSetsNone();
        startSendsHostUserAgent();
        resumeSendsPlatformDefaultWhenHostSetsNone();
        copiesThePreviewedFile();
        copiesThePreviewedContentUri();
        refusesLocalContentWithoutAGrant();
        refusesLocalContentTheGrantDoesNotCover();
        System.out.println("SelfFetchDownloadsTest passed");
        // DownloadFetcher pool threads idle for 60s before the JVM may exit.
        System.exit(0);
    }

    private static class FakeHost implements SelfFetchDownloads.Host {
        final String userAgent;
        LocalReadGrant grant = LocalReadGrant.NONE;
        final LocalFiles local = new LocalFiles();

        FakeHost(String userAgent) {
            this.userAgent = userAgent;
        }

        @Override public String httpUserAgent() { return userAgent; }
        // Off the record: nothing is registered with the MediaStore.
        @Override public boolean offTheRecord() { return true; }
        @Override public Context context() { return new Context(); }
        @Override public LocalReadGrant readGrant() { return grant; }
        @Override public LocalPreview.Documents localDocuments() { return local; }
    }

    // Serves file:// from disk and content:// from a map; records every URL it opens.
    private static final class LocalFiles implements LocalPreview.Documents {
        final Map<String, byte[]> contents = new HashMap<>();
        final List<String> opened = new CopyOnWriteArrayList<>();

        @Override public LocalPreview.PdfDocument openIfPdf(String url) { return null; }
        @Override public String displayName(String url) { return "name"; }
        @Override public String mimeType(String url) { return "video/mp4"; }

        @Override public long size(String url) {
            String path = LocalReadGrant.filePath(url);
            return path != null ? new File(path).length() : contents.get(url).length;
        }

        @Override public InputStream open(String url) throws IOException {
            opened.add(url);
            String path = LocalReadGrant.filePath(url);
            if (path != null) {
                return new FileInputStream(path);
            }
            byte[] bytes = contents.get(url);
            if (bytes == null) {
                throw new IOException("gone");
            }
            return new ByteArrayInputStream(bytes);
        }
    }

    private static void copiesThePreviewedFile() throws Exception {
        File source = File.createTempFile("mwv-clip-", ".mp4");
        Files.write(source.toPath(), PAYLOAD);
        String url = source.toURI().toString();
        FakeHost host = new FakeHost("");
        host.grant = LocalReadGrant.forPreview(url, "");
        File dest = tempDestination();
        Finishes finishes = new Finishes();
        try {
            new SelfFetchDownloads(host, finishes).start(3L, url, dest.getPath());
            check(finishes.finished.await(10, TimeUnit.SECONDS), "copy did not finish");
            check(finishes.ok, "copy failed");
            assertEquals(new String(PAYLOAD), new String(Files.readAllBytes(dest.toPath())));
            assertEquals((long) PAYLOAD.length, finishes.lastTotal);
        } finally {
            //noinspection ResultOfMethodCallIgnored
            source.delete();
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    private static void copiesThePreviewedContentUri() throws Exception {
        String url = "content://media/external/video/media/12";
        FakeHost host = new FakeHost("");
        host.local.contents.put(url, PAYLOAD);
        host.grant = LocalReadGrant.forPreview(url, "");
        File dest = tempDestination();
        Finishes finishes = new Finishes();
        try {
            new SelfFetchDownloads(host, finishes).start(4L, url, dest.getPath());
            check(finishes.finished.await(10, TimeUnit.SECONDS), "copy did not finish");
            check(finishes.ok, "copy failed");
            assertEquals(new String(PAYLOAD), new String(Files.readAllBytes(dest.toPath())));
        } finally {
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    private static void refusesLocalContentWithoutAGrant() throws Exception {
        String url = "content://app.example.fileprovider/files/keys.json";
        FakeHost host = new FakeHost("");
        host.local.contents.put(url, PAYLOAD);
        assertRefused(host, url);
    }

    private static void refusesLocalContentTheGrantDoesNotCover() throws Exception {
        String shown = "content://media/external/video/media/12";
        String other = "content://media/external/video/media/13";
        FakeHost host = new FakeHost("");
        host.local.contents.put(shown, PAYLOAD);
        host.local.contents.put(other, PAYLOAD);
        host.grant = LocalReadGrant.forPreview(shown, "");
        assertRefused(host, other);

        File sibling = File.createTempFile("mwv-sibling-", ".bin");
        File clip = new File(sibling.getParentFile(), "mwv-clip.mp4");
        Files.write(sibling.toPath(), PAYLOAD);
        try {
            host.grant = LocalReadGrant.forPreview(clip.toURI().toString(),
                    sibling.getParentFile().toURI().toString());
            assertRefused(host, sibling.toURI().toString());
        } finally {
            //noinspection ResultOfMethodCallIgnored
            sibling.delete();
        }
    }

    private static void assertRefused(FakeHost host, String url) throws Exception {
        File dest = tempDestination();
        Finishes finishes = new Finishes();
        try {
            new SelfFetchDownloads(host, finishes).start(5L, url, dest.getPath());
            check(finishes.finished.await(10, TimeUnit.SECONDS), "refusal did not finish");
            check(!finishes.ok, "copied a file outside the grant");
            check(!dest.exists() || dest.length() == 0, "bytes were written");
            check(host.local.opened.isEmpty(), "opened a file outside the grant");
        } finally {
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    private static final class Finishes implements DownloadFetcher.Callbacks {
        final CountDownLatch firstProgress = new CountDownLatch(1);
        final CountDownLatch finished = new CountDownLatch(1);
        volatile boolean ok;
        volatile long lastTotal = -1;

        @Override public void onProgress(long downloadId, long receivedBytes, long totalBytes) {
            lastTotal = totalBytes;
            firstProgress.countDown();
        }

        @Override public void onFinished(long downloadId, boolean ok, String error) {
            this.ok = ok;
            finished.countDown();
        }
    }

    private static void startSendsPlatformDefaultWhenHostSetsNone() throws Exception {
        assertEquals("fake-default-agent", userAgentSentByStart(""));
    }

    private static void startSendsHostUserAgent() throws Exception {
        assertEquals("host-agent", userAgentSentByStart("host-agent"));
    }

    private static String userAgentSentByStart(String hostUserAgent) throws Exception {
        WebSettings.resetDefaultUserAgent();
        List<String> agents = new CopyOnWriteArrayList<>();
        HttpServer server = HttpServer.create(new InetSocketAddress(0), 0);
        server.createContext("/file", exchange -> {
            agents.add(exchange.getRequestHeaders().getFirst("User-Agent"));
            exchange.sendResponseHeaders(200, PAYLOAD.length);
            try (OutputStream out = exchange.getResponseBody()) {
                out.write(PAYLOAD);
            }
        });
        server.start();
        File dest = tempDestination();
        Finishes finishes = new Finishes();
        try {
            SelfFetchDownloads downloads =
                    new SelfFetchDownloads(new FakeHost(hostUserAgent), finishes);
            downloads.start(1L, url(server), dest.getPath());

            check(finishes.finished.await(10, TimeUnit.SECONDS), "download did not finish");
            check(finishes.ok, "download failed");
            assertEquals(1, agents.size());
            return agents.get(0);
        } finally {
            server.stop(0);
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    // Pause mid-transfer, then resume: the Range request carries the resolved agent too.
    private static void resumeSendsPlatformDefaultWhenHostSetsNone() throws Exception {
        WebSettings.resetDefaultUserAgent();
        List<String> resumeAgents = new CopyOnWriteArrayList<>();
        ConcurrentLinkedQueue<HttpExchange> parked = new ConcurrentLinkedQueue<>();
        HttpServer server = HttpServer.create(new InetSocketAddress(0), 0);
        server.createContext("/file", exchange -> {
            String range = exchange.getRequestHeaders().getFirst("Range");
            if (range == null) {
                exchange.sendResponseHeaders(200, PAYLOAD.length);
                OutputStream out = exchange.getResponseBody();
                out.write(PAYLOAD, 0, FIRST_CHUNK);
                out.flush();
                parked.add(exchange); // held open until the test pauses
                return;
            }
            resumeAgents.add(exchange.getRequestHeaders().getFirst("User-Agent"));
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
        File dest = tempDestination();
        Finishes finishes = new Finishes();
        try {
            SelfFetchDownloads downloads = new SelfFetchDownloads(new FakeHost(""), finishes);
            downloads.start(2L, url(server), dest.getPath());
            check(finishes.firstProgress.await(10, TimeUnit.SECONDS), "no first chunk");

            downloads.pause(2L);
            downloads.resume(2L);

            check(finishes.finished.await(10, TimeUnit.SECONDS), "resumed download did not finish");
            check(finishes.ok, "resumed download failed");
            assertEquals(1, resumeAgents.size());
            assertEquals("fake-default-agent", resumeAgents.get(0));
        } finally {
            for (HttpExchange exchange : parked) {
                exchange.close();
            }
            server.stop(0);
            //noinspection ResultOfMethodCallIgnored
            dest.delete();
        }
    }

    private static String url(HttpServer server) {
        return "http://127.0.0.1:" + server.getAddress().getPort() + "/file";
    }

    private static File tempDestination() throws Exception {
        File dest = File.createTempFile("mwv-self-fetch-", ".bin");
        //noinspection ResultOfMethodCallIgnored
        dest.delete();
        return dest;
    }

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    private static void assertEquals(Object expected, Object actual) {
        if (expected == null ? actual != null : !expected.equals(actual)) {
            throw new AssertionError("Expected " + expected + " but got " + actual);
        }
    }
}
