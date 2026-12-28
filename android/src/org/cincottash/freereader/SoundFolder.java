// A folder of audiobooks chosen in Android's folder picker: its sound files listed without copying or opening them, through
// the address ("tree") Android gave for it. The app may read that folder, and only it, until it is given up again.
package org.cincottash.freereader;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.util.regex.Pattern;

public class SoundFolder {
    private static final Pattern SOUND = Pattern.compile("\\.(mp3|m4b|m4a|aac|ogg|oga|opus|flac|wav)$", Pattern.CASE_INSENSITIVE);
    private static final String[] COLUMNS = {
        Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED};

    // Still allowed after the app or the phone starts again.
    public static void keep(Context context, String tree) {
        try {
            context.getContentResolver().takePersistableUriPermission(Uri.parse(tree), Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // a provider that doesn't offer it: good until the app ends
        }
    }

    public static void release(Context context, String tree) {
        try {
            context.getContentResolver().releasePersistableUriPermission(Uri.parse(tree), Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // wasn't kept
        }
    }

    // The sound files below `below` ("" for the whole folder, "Emma (158)/mp3" for a part of it): one line each, "name in that
    // folder \u0001 size \u0001 seconds since 1970 \u0001 address". Null when the folder isn't there or may not be read any more.
    public static String list(Context context, String tree, String below) {
        try {
            Uri root = Uri.parse(tree);
            ContentResolver resolver = context.getContentResolver();
            String at = DocumentsContract.getTreeDocumentId(root);
            for (String name : below.split("/")) {
                if (name.isEmpty()) continue;
                at = child(resolver, root, at, name);
                if (at == null) return null;
            }
            StringBuilder out = new StringBuilder();
            // A file itself (an .m4b that is a whole audiobook) is its own list.
            Uri self = DocumentsContract.buildDocumentUriUsingTree(root, at);
            try (Cursor c = resolver.query(self, COLUMNS, null, null, null)) {
                if (c == null || !c.moveToFirst()) return null;
                if (!Document.MIME_TYPE_DIR.equals(c.getString(2))) {
                    add(out, c.getString(1), c, self);
                    return out.toString();
                }
            }
            walk(resolver, root, at, "", out, 0);
            return out.toString();
        } catch (Exception e) {
            return null;   // the card taken out, the permission taken back, the folder deleted
        }
    }

    private static String child(ContentResolver resolver, Uri root, String folder, String name) {
        try (Cursor c = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(root, folder), COLUMNS, null, null, null)) {
            while (c != null && c.moveToNext())
                if (name.equals(c.getString(1))) return c.getString(0);
        }
        return null;
    }

    private static void walk(ContentResolver resolver, Uri root, String folder, String before, StringBuilder out, int depth) {
        if (depth > 12) return;
        try (Cursor c = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(root, folder), COLUMNS, null, null, null)) {
            while (c != null && c.moveToNext()) {
                String name = c.getString(1);
                if (name == null || name.startsWith(".")) continue;
                if (Document.MIME_TYPE_DIR.equals(c.getString(2))) walk(resolver, root, c.getString(0), before + name + "/", out, depth + 1);
                else if (SOUND.matcher(name).find()) add(out, before + name, c, DocumentsContract.buildDocumentUriUsingTree(root, c.getString(0)));
            }
        }
    }

    private static void add(StringBuilder out, String name, Cursor c, Uri address) {
        out.append(name).append('\u0001').append(c.getLong(3)).append('\u0001').append(c.getLong(4) / 1000).append('\u0001').append(address).append('\n');
    }
}
