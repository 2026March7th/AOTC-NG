// Offline fixture. No permissions, dynamic paths, account data or writable handles.
package org.aotc.document;

import android.app.Activity;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

public final class Source extends ContentProvider {
    static final String NAME = "aotc-pages.pdf";
    static final Uri PDF = Uri.parse("content://org.aotc.document/" + NAME);
    private File file;

    public static final class Open extends Activity {
        @Override protected void onCreate(Bundle state) {
            super.onCreate(state);
            startActivity(new Intent(Intent.ACTION_VIEW)
                .setDataAndType(PDF, "application/pdf")
                .setPackage("com.jujie.xbreader")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
            finish();
        }
    }

    @Override public boolean onCreate() {
        file = new File(getContext().getFilesDir(), NAME);
        try (InputStream in = getContext().getAssets().open(NAME);
             FileOutputStream out = new FileOutputStream(file)) {
            byte[] buf = new byte[4096];
            for (int n; (n = in.read(buf)) != -1;) out.write(buf, 0, n);
        } catch (IOException e) {
            throw new IllegalStateException(e);
        }
        return true;
    }

    @Override public String getType(Uri uri) {
        return PDF.equals(uri) ? "application/pdf" : null;
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!PDF.equals(uri) || !"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public Cursor query(Uri uri, String[] columns, String where, String[] args, String order) {
        if (!PDF.equals(uri)) return null;
        if (columns == null) columns = new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor cursor = new MatrixCursor(columns);
        MatrixCursor.RowBuilder row = cursor.newRow();
        for (String column : columns) {
            if (OpenableColumns.DISPLAY_NAME.equals(column)) row.add(NAME);
            else if (OpenableColumns.SIZE.equals(column)) row.add(file.length());
            else row.add(null);
        }
        return cursor;
    }

    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues v, String w, String[] a) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String w, String[] a) { throw new UnsupportedOperationException(); }
}
