package org.mobilewebview;

import android.content.Context;
import android.database.Cursor;
import android.provider.OpenableColumns;
import android.net.Uri;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;

/** What a LocalPreview reads on Android: PDFs through PdfRenderer, everything through its provider or file. */
final class PreviewDocuments implements LocalPreview.Documents {
    private final Context mContext;

    PreviewDocuments(Context context) {
        mContext = context;
    }

    @Override
    public LocalPreview.PdfDocument openIfPdf(String url) throws IOException {
        return PdfDocumentSession.openIfPdf(mContext, url);
    }

    @Override
    public String displayName(String url) {
        return displayName(mContext, url);
    }

    /** The provider's name for the file, else its URL's last segment. */
    static String displayName(Context context, String url) {
        String path = LocalReadGrant.filePath(url);
        if (path != null) {
            return new File(path).getName();
        }
        String name = openable(context, url, OpenableColumns.DISPLAY_NAME, c -> c.getString(0));
        if (name != null) {
            return name;
        }
        String last = Uri.parse(url).getLastPathSegment();
        return last != null ? last : "file";
    }

    @Override
    public String mimeType(String url) {
        String path = LocalReadGrant.filePath(url);
        if (path != null) {
            String name = new File(path).getName();
            int dot = name.lastIndexOf('.');
            String type = dot < 0 ? null : MimeTypeMap.getSingleton()
                    .getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(Locale.ROOT));
            return type == null ? "" : type;
        }
        try {
            String type = mContext.getContentResolver().getType(Uri.parse(url));
            return type == null ? "" : type;
        } catch (RuntimeException e) {
            return "";
        }
    }

    @Override
    public long size(String url) {
        String path = LocalReadGrant.filePath(url);
        if (path != null) {
            File file = new File(path);
            return file.isFile() ? file.length() : -1;
        }
        Long size = openable(mContext, url, OpenableColumns.SIZE, c -> c.getLong(0));
        return size != null ? size : -1;
    }

    private interface Column<T> {
        T read(Cursor c);
    }

    /** The provider's value of one OpenableColumns column, or null when it has none. */
    private static <T> T openable(Context context, String url, String column, Column<T> read) {
        try (Cursor c = context.getContentResolver().query(
                Uri.parse(url), new String[] {column}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) {
                return read.read(c);
            }
        } catch (RuntimeException ignored) {
            // Unknown: the caller falls back.
        }
        return null;
    }

    @Override
    public InputStream open(String url) throws IOException {
        String path = LocalReadGrant.filePath(url);
        InputStream in = path != null ? new FileInputStream(path)
                : mContext.getContentResolver().openInputStream(Uri.parse(url));
        if (in == null) {
            throw new IOException("no stream for the preview");
        }
        return in;
    }

}
