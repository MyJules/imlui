package org.imlui.notifications;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;

import java.util.UUID;

import org.imlui.ImluiActivity;

/**
 * The notifications feature's Java side (imlui_feature_android, src/imlui/features/notifications/CMakeLists.txt):
 * compiled into an app's APK only when it links the feature, and made by its activity ({@link ImluiActivity.Feature}).
 *
 * <p>The C++ side (src/imlui/features/notifications/platform/android.cpp) gets this object with
 * {@code ImluiActivity.feature("notifications")} and, through JNI from SDL's thread, makes the app's channel with
 * {@link #initialize(Activity, String)}, posts and removes a notification by its tag with
 * {@link #show(Activity, String, String, String)} and {@link #cancel(Activity, String)}, and asks
 * {@link #enabled(Activity)}. Each takes the activity, so a call that comes before {@link #onCreate} works. The small
 * icon is the drawable {@code imlui_notification} (imlui's, or imlui_add_app's {@code NOTIFICATION_ICON}). A tap opens
 * the activity (singleInstance: the running one gets onNewIntent) with the tag and the process's {@link #RUN_TOKEN} in
 * the intent's extras; {@link #handleIntent} calls {@link #nativeNotificationTapped} when the token is this
 * process's, and drops the extras so the tap isn't reported twice. A notification from an earlier run just opens the
 * app; one from a build that had the feature, in a build that doesn't, too (this class isn't there to read it).
 */
public final class ImluiNotifications implements ImluiActivity.Feature {
    /** The one notification channel, named after the app. */
    public static final String CHANNEL = "imlui";

    /** The drawable that is the notifications' small icon: imlui's, or imlui_add_app's NOTIFICATION_ICON. */
    public static final String ICON = "imlui_notification";

    /** The notifications' id: each is told apart by its tag, so one with the same tag replaces it. */
    private static final int ID = 0;

    /** A notification's intent extras: its tag, and the run token of the process that showed it. */
    public static final String EXTRA_TAG = "org.imlui.notification.tag";
    public static final String EXTRA_RUN = "org.imlui.notification.run";

    /** This process's token: a tap on a notification with another (an earlier run's) isn't reported. */
    private static final String RUN_TOKEN = UUID.randomUUID().toString();

    /** The user tapped the notification with this tag, which this process showed. */
    private static native void nativeNotificationTapped(String tag);

    @Override
    public String name() {
        return "notifications";
    }

    @Override
    public void onCreate(ImluiActivity activity, Bundle savedInstanceState) {
        // A recreated activity (savedInstanceState) gets its first intent again: its tap was reported then.
        if (savedInstanceState == null) {
            handleIntent(activity.getIntent());
        }
    }

    @Override
    public void onNewIntent(ImluiActivity activity, Intent intent) {
        handleIntent(intent);
    }

    /**
     * Makes (or renames) the app's notification channel, {@link #CHANNEL}, named {@code name} (the app's label when
     * empty). Called through JNI from SDL's thread.
     */
    public boolean initialize(Activity activity, String name) {
        NotificationManager manager = activity.getSystemService(NotificationManager.class);
        if (manager == null) {
            return false;
        }
        CharSequence label = name;
        if (name == null || name.isEmpty()) {
            label = activity.getApplicationInfo().loadLabel(activity.getPackageManager());
        }
        manager.createNotificationChannel(
            new NotificationChannel(CHANNEL, label, NotificationManager.IMPORTANCE_DEFAULT));
        return true;
    }

    /**
     * Whether a notification would show: the app's notifications on (on Android 13 and later that is the permission
     * POST_NOTIFICATIONS granted too) and its channel not switched off. Called through JNI from SDL's thread.
     */
    public boolean enabled(Activity activity) {
        if (Build.VERSION.SDK_INT >= 33 /* Android 13 (T) */
            && activity.checkSelfPermission("android.permission.POST_NOTIFICATIONS")
                != PackageManager.PERMISSION_GRANTED) {
            return false;
        }
        NotificationManager manager = activity.getSystemService(NotificationManager.class);
        if (manager == null || !manager.areNotificationsEnabled()) {
            return false;
        }
        NotificationChannel channel = manager.getNotificationChannel(CHANNEL);
        return channel == null || channel.getImportance() != NotificationManager.IMPORTANCE_NONE;
    }

    /**
     * Posts a notification (replacing the one with the same tag): its title, its text (none when empty), the small
     * icon {@link #icon(Activity)}, gone once tapped, and a tap opening the activity with the tag and
     * {@link #RUN_TOKEN}. False when notifications are off ({@link #enabled(Activity)}) or Android refused. Called
     * through JNI from SDL's thread, after {@link #initialize(Activity, String)}.
     */
    public boolean show(Activity activity, String tag, String title, String text) {
        if (!enabled(activity)) {
            return false;
        }
        NotificationManager manager = activity.getSystemService(NotificationManager.class);
        Intent intent = new Intent(activity, activity.getClass());
        // An identifier of its own: a PendingIntent per tag, which another tag's can't update.
        intent.setIdentifier("org.imlui.notification:" + tag);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        intent.putExtra(EXTRA_TAG, tag);
        intent.putExtra(EXTRA_RUN, RUN_TOKEN);
        PendingIntent tap = PendingIntent.getActivity(activity, tag.hashCode(), intent,
            PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Notification.Builder builder = new Notification.Builder(activity, CHANNEL)
            .setSmallIcon(icon(activity))
            .setContentTitle(title)
            .setAutoCancel(true)
            .setContentIntent(tap);
        if (text != null && !text.isEmpty()) {
            builder.setContentText(text).setStyle(new Notification.BigTextStyle().bigText(text));
        }
        try {
            manager.notify(tag, ID, builder.build());
        } catch (RuntimeException e) {
            // A SecurityException (the permission taken back meanwhile), a bad icon: not shown.
            return false;
        }
        return true;
    }

    /** Removes the notification with the tag, if it is still shown. Called through JNI from SDL's thread. */
    public void cancel(Activity activity, String tag) {
        NotificationManager manager = activity.getSystemService(NotificationManager.class);
        if (manager != null) {
            manager.cancel(tag, ID);
        }
    }

    /** The small icon: the drawable {@link #ICON}, else the app's icon. */
    private static int icon(Activity activity) {
        int icon = activity.getResources().getIdentifier(ICON, "drawable", activity.getPackageName());
        return icon != 0 ? icon : activity.getApplicationInfo().icon;
    }

    /**
     * An intent that opened (or came to) the activity: when it is a tap on a notification this process showed, tells
     * the C++ side its tag. Its extras are dropped, so it is told once; an intent from the recent apps (an old one
     * again) isn't one.
     */
    private static void handleIntent(Intent intent) {
        if (intent == null || !intent.hasExtra(EXTRA_TAG)) {
            return;
        }
        String tag = intent.getStringExtra(EXTRA_TAG);
        String run = intent.getStringExtra(EXTRA_RUN);
        intent.removeExtra(EXTRA_TAG);
        intent.removeExtra(EXTRA_RUN);
        if (tag == null || !RUN_TOKEN.equals(run)
            || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) {
            return;
        }
        try {
            nativeNotificationTapped(tag);
        } catch (UnsatisfiedLinkError e) {
            // libmain.so not loaded yet: nothing to tell.
        }
    }
}
