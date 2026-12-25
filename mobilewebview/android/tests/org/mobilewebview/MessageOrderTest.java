package org.mobilewebview;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Queue;

public final class MessageOrderTest {
    private final Queue<Runnable> mTasks = new ArrayDeque<>();
    private final List<String> mTold = new ArrayList<>();
    private final MessageOrder mOrder = new MessageOrder(mTasks::add);

    public static void main(String[] args) {
        new MessageOrderTest().thePageOnShowIsHeardAtOnce();
        new MessageOrderTest().aMessageWaitsForTheStartOfItsPage();
        new MessageOrderTest().noMessageOvertakesAnother();
        System.out.println("MessageOrderTest passed");
    }

    private void thePageOnShowIsHeardAtOnce() {
        tell(true, "last words");
        mTold.add("next page");

        TestAssert.assertEquals(Arrays.asList("last words", "next page"), mTold);
        TestAssert.assertTrue(mTasks.isEmpty());
    }

    private void aMessageWaitsForTheStartOfItsPage() {
        mTasks.add(() -> mTold.add("page"));
        tell(false, "first words");
        runTasks();

        TestAssert.assertEquals(Arrays.asList("page", "first words"), mTold);
    }

    private void noMessageOvertakesAnother() {
        mTasks.add(() -> tell(true, "second"));
        tell(false, "first");
        runTasks();
        tell(true, "third");

        TestAssert.assertEquals(Arrays.asList("first", "second", "third"), mTold);
        TestAssert.assertTrue(mTasks.isEmpty());
    }

    private void tell(boolean ofPageOnShow, String message) {
        mOrder.tell(ofPageOnShow, () -> mTold.add(message));
    }

    private void runTasks() {
        while (!mTasks.isEmpty()) {
            mTasks.remove().run();
        }
    }
}
