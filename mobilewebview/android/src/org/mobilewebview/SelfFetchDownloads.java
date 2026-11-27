package org.mobilewebview;

import android.content.Context;

import java.io.IOException;
import java.io.InputStream;

/**
 * Self-fetch downloads of one view (ADR 0005): probe, start, pause, resume, cancel.
 * Called on the Qt thread, so it holds no WebView; the User-Agent comes from
 * RequestUserAgent instead. A file:// or content:// download copies the file
 * the view previews, and only while its Read Grant lets it copy that file out.
 */
final class SelfFetchDownloads {
    interface Host {
        String httpUserAgent();
        boolean offTheRecord();
        Context context();

        /** The view's grant now, checked when a local copy opens its file. */
        LocalReadGrant readGrant();

        LocalPreview.Documents localDocuments();
    }

    private final Host mHost;
    private final DownloadFetcher mFetcher;

    SelfFetchDownloads(Host host, DownloadFetcher.Callbacks callbacks) {
        mHost = host;
        mFetcher = new DownloadFetcher(callbacks, new DownloadFetcher.LocalSource() {
            @Override
            public InputStream open(String url) throws IOException {
                if (!host.readGrant().permitsCopyOut(url)) {
                    throw new IOException("The Read Grant does not cover the file");
                }
                return host.localDocuments().open(url);
            }

            @Override
            public long size(String url) {
                return host.localDocuments().size(url);
            }

            @Override
            public String mimeType(String url) {
                return host.localDocuments().mimeType(url);
            }
        });
    }

    ProbeRequest probeRequest(String url) {
        return ProbeRequest.resolve(mHost.httpUserAgent(), mHost.context(),
                mHost.offTheRecord(), url);
    }

    void start(long downloadId, String url, String destination) {
        mFetcher.start(downloadId, url, destination, userAgent(), mHost.offTheRecord(),
                mHost.context());
    }

    void pause(long downloadId) {
        mFetcher.pause(downloadId);
    }

    void resume(long downloadId) {
        mFetcher.resume(downloadId, userAgent(), mHost.offTheRecord(), mHost.context());
    }

    void cancel(long downloadId) {
        mFetcher.cancel(downloadId);
    }

    void cancelAll() {
        mFetcher.cancelAll();
    }

    private String userAgent() {
        return RequestUserAgent.resolve(mHost.httpUserAgent(), mHost.context());
    }
}
