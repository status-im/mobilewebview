package org.mobilewebview;

import java.util.concurrent.Executor;

/**
 * Hands over the messages of the pages in the order they came. One of the page on show goes at
 * once, or the start of the next page would overtake it. Some WebViews bring a message before the
 * onPageStarted() of its page: that one goes a task later.
 */
final class MessageOrder {
    private final Executor mLater;
    private int mWaiting = 0;

    MessageOrder(Executor later) {
        mLater = later;
    }

    void tell(boolean ofPageOnShow, Runnable message) {
        if (ofPageOnShow && mWaiting == 0) {
            message.run();
            return;
        }
        ++mWaiting;
        mLater.execute(() -> {
            --mWaiting;
            message.run();
        });
    }
}
