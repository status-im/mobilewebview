package org.mobilewebview;

import java.net.URI;

final class OriginUtils {
    private OriginUtils() {
    }

    static String extractOrigin(String url) {
        if (url == null || url.isEmpty()) {
            return "";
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

            // Only include port if non-standard.
            if (port != -1 && port != 80 && port != 443) {
                origin.append(":").append(port);
            }

            return origin.toString();
        } catch (RuntimeException e) {
            return "";
        }
    }

    /**
     * The origin of whoever sent a message, from what the browser calls it. Outside the web the
     * browser leaves out the host, "myapp://", and the page on show completes it.
     */
    static String ofSender(String named, String pageOrigin) {
        return named.endsWith("://") && pageOrigin.startsWith(named) ? pageOrigin : named;
    }
}
