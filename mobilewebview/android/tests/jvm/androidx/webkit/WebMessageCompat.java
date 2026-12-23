package androidx.webkit;

/** Minimal JVM-test stub; not used on device. */
public class WebMessageCompat {
    public static final int TYPE_STRING = 0;
    public static final int TYPE_ARRAY_BUFFER = 1;

    private final int mType;
    private final String mData;

    public WebMessageCompat(String data) {
        mType = TYPE_STRING;
        mData = data;
    }

    public WebMessageCompat(byte[] arrayBuffer) {
        mType = TYPE_ARRAY_BUFFER;
        mData = null;
    }

    public int getType() {
        return mType;
    }

    public String getData() {
        if (mType != TYPE_STRING) {
            throw new IllegalStateException("Wrong data accessor type detected.");
        }
        return mData;
    }
}
