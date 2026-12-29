package org.imlui.gallery;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;
import android.webkit.MimeTypeMap;

import java.io.IOException;
import java.util.Locale;

import org.imlui.ImluiActivity;

/**
 * The gallery feature's Java side (imlui_feature_android, src/imlui/features/gallery/CMakeLists.txt): compiled into an
 * app's APK only when it links the feature, and made by its activity ({@link ImluiActivity.Feature}).
 *
 * <p>The C++ side (src/imlui/features/gallery/platform/android.cpp) gets this object with
 * {@code ImluiActivity.feature("gallery")} and, through JNI from its worker threads, makes an item of the phone's shared
 * pictures or videos with {@link #insert}, writes to the file {@link #open} gives, and shows it to the others with
 * {@link #publish} or takes it back with {@link #discard}. Until then only this app sees it (IS_PENDING); Android removes
 * one that stays so, after a crash, by itself. From API 29 on, imlui's least, that takes no permission. What goes
 * wrong is thrown: its message is what the app is told.
 */
public final class ImluiGallery implements ImluiActivity.Feature {
    @Override
    public String name() {
        return "gallery";
    }

    /**
     * An item with nothing in it yet, in {@code Movies/<album>} or {@code Pictures/<album>}: its content:// address.
     * {@code made}: when the picture or video was made, in milliseconds since 1970.
     */
    public String insert(Activity activity, boolean video, String name, String album, long made) throws IOException {
        Uri collection = video
            ? MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
            : MediaStore.Images.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
        String folder = video ? Environment.DIRECTORY_MOVIES : Environment.DIRECTORY_PICTURES;
        String ending = name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
        values.put(MediaStore.MediaColumns.RELATIVE_PATH, album.isEmpty() ? folder : folder + "/" + album);
        values.put(MediaStore.MediaColumns.DATE_TAKEN, made);
        values.put(MediaStore.MediaColumns.IS_PENDING, 1);
        String type = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ending);
        if (type != null) {
            values.put(MediaStore.MediaColumns.MIME_TYPE, type);
        }
        Uri item = activity.getContentResolver().insert(collection, values);
        if (item == null) {
            throw new IOException("Android's gallery takes no new item");
        }
        return item.toString();
    }

    /** The item's file, to be written and closed by who asks. */
    public int open(Activity activity, String item) throws IOException {
        ParcelFileDescriptor file = activity.getContentResolver().openFileDescriptor(Uri.parse(item), "w");
        if (file == null) {
            throw new IOException("Android's gallery gives no file");
        }
        return file.detachFd();
    }

    /** Shows the written item to every app, and gives the name it has: Android numbers one that is taken. */
    public String publish(Activity activity, String item) throws IOException {
        ContentResolver resolver = activity.getContentResolver();
        Uri uri = Uri.parse(item);
        ContentValues values = new ContentValues();
        values.put(MediaStore.MediaColumns.IS_PENDING, 0);
        if (resolver.update(uri, values, null, null) == 0) {
            throw new IOException("the item is gone from Android's gallery");
        }
        String[] columns = {MediaStore.MediaColumns.DISPLAY_NAME};
        try (Cursor found = resolver.query(uri, columns, null, null, null)) {
            return found != null && found.moveToFirst() ? found.getString(0) : null;
        }
    }

    /** Removes an item that wasn't published. */
    public void discard(Activity activity, String item) {
        activity.getContentResolver().delete(Uri.parse(item), null, null);
    }
}
