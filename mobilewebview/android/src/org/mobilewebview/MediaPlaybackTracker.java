package org.mobilewebview;

import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.Set;

/**
 * Whether any document of the page plays audible media. Each document (frame)
 * reports its own start and stop under its own id; a navigation forgets every
 * document of the old page.
 */
final class MediaPlaybackTracker {
    /** A page can mint ids at will: the oldest go beyond this. */
    static final int MAX_DOCUMENTS = 64;

    /** What media_playback_watcher.js sends, with the id of the document at the end. */
    private static final String PLAYS = "mwvMedia:1:";
    private static final String STOPPED = "mwvMedia:0:";

    private final Set<String> mPlaying = new LinkedHashSet<>();

    /**
     * Hands a report of a document on to the host. It carries no page data, so any frame may send
     * one; the worst it can do is keep its own view alive. Returns false for any other message.
     */
    static boolean forwardReport(String message, NativeBridgeHost host) {
        final boolean plays = message.startsWith(PLAYS);
        if (!plays && !message.startsWith(STOPPED)) {
            return false;
        }
        final String documentId = message.substring(PLAYS.length());
        if (!documentId.isEmpty()) {
            host.onMediaPlaybackChanged(documentId, plays);
        }
        return true;
    }

    /** Returns true when the page-wide state changed. */
    boolean report(String documentId, boolean playing) {
        final boolean before = isPlaying();
        if (playing) {
            mPlaying.add(documentId);
            if (mPlaying.size() > MAX_DOCUMENTS) {
                final Iterator<String> oldest = mPlaying.iterator();
                oldest.next();
                oldest.remove();
            }
        } else {
            mPlaying.remove(documentId);
        }
        return before != isPlaying();
    }

    /** Returns true when the page was playing. */
    boolean reset() {
        final boolean before = isPlaying();
        mPlaying.clear();
        return before;
    }

    int playingCount() {
        return mPlaying.size();
    }

    boolean isPlaying() {
        return !mPlaying.isEmpty();
    }
}
