package org.mobilewebview;

import java.net.URI;

final class OriginUtils {
    private static final String BLOB = "blob:";

    private OriginUtils() {
    }

    static String extractOrigin(String url) {
        if (url == null || url.isEmpty()) {
            return "";
        }
        if (url.startsWith(BLOB)) {
            // A page at "blob:https://example.com/<id>" has the origin of the page that made it.
            return extractOrigin(url.substring(BLOB.length()));
        }

        try {
            URI uri = URI.create(url);
            String scheme = uri.getScheme();
            String host = uri.getHost();
            int port = uri.getPort();

            if (scheme == null || host == null) {
                return "";
            }

            StringBuilder origin = new StringBuilder();
            origin.append(scheme).append("://").append(host);

            if (port != -1 && port != defaultPort(scheme)) {
                origin.append(":").append(port);
            }

            return origin.toString();
        } catch (RuntimeException e) {
            return "";
        }
    }

    private static int defaultPort(String scheme) {
        return "https".equals(scheme) ? 443 : "http".equals(scheme) ? 80 : -1;
    }

    /**
     * The origin of whoever sent a message, from what the browser calls it. Outside the web the
     * browser leaves out the host, "myapp://", and the page on show completes it.
     */
    static String ofSender(String named, String pageOrigin) {
        return named.endsWith("://") && pageOrigin.startsWith(named) ? pageOrigin : named;
    }
}
