package io.github.damiankantorski.kmessaging;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;
import java.io.File;
import java.io.FileNotFoundException;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ConcurrentHashMap;

/** One file at a time to another app: only those given out, under an address that can't be guessed, to read. */
public final class Files extends ContentProvider {
    private static final Map<String, File> given = new ConcurrentHashMap<>();
    private static final Set<String> writable = ConcurrentHashMap.newKeySet();
    private static String authority;

    static Uri uriOf(File f) {
        final String id = UUID.randomUUID().toString();
        given.put(id, f);
        return new Uri.Builder().scheme("content").authority(authority).appendPath(id).appendPath(f.getName()).build();
    }

    /** One for another app to write, the camera. */
    static Uri uriToWrite(File f) {
        final Uri u = uriOf(f);
        writable.add(u.getPathSegments().get(0));
        return u;
    }

    private static File of(Uri u) {
        return u.getPathSegments().isEmpty() ? null : given.get(u.getPathSegments().get(0));
    }

    @Override
    public boolean onCreate() {
        authority = getContext().getPackageName() + ".files";
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri u, String mode) throws FileNotFoundException {
        final File f = of(u);
        if (f == null || !mode.equals("r") && !writable.contains(u.getPathSegments().get(0))) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.parseMode(mode));
    }

    @Override
    public Cursor query(Uri u, String[] columns, String where, String[] args, String order) {
        final File f = of(u);
        final MatrixCursor c = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
        if (f != null) c.addRow(new Object[] {f.getName(), f.length()});
        return c;
    }

    @Override
    public String getType(Uri u) {
        final File f = of(u);
        final String t = f == null ? null : MimeTypeMap.getSingleton().getMimeTypeFromExtension(
                MimeTypeMap.getFileExtensionFromUrl(Uri.fromFile(f).toString()));
        return t == null ? "application/octet-stream" : t;
    }

    @Override
    public Uri insert(Uri u, ContentValues v) {
        return null;
    }

    @Override
    public int delete(Uri u, String where, String[] args) {
        return 0;
    }

    @Override
    public int update(Uri u, ContentValues v, String where, String[] args) {
        return 0;
    }
}
