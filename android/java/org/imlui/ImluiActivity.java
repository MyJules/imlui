package org.imlui;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Resources;
import android.graphics.Color;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.DisplayCutout;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsAnimation;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.RelativeLayout;

import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.UUID;

import org.libsdl.app.ImluiTextEdit;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/**
 * The activity of an imlui app: SDL's {@link SDLActivity}, run from the app's {@code libmain.so}.
 *
 * <p>imlui_add_app (cmake/ImluiAndroid.cmake) names it in the manifest it generates, so an app needs no Java of its
 * own. An app that does (to handle an intent, ask for a permission) subclasses it and names its subclass with
 * imlui_add_app's {@code ACTIVITY}; each method below can be overridden.
 *
 * <p><b>The native library.</b> SDL is linked statically into {@code libmain.so} (imlui builds SDL3-static), so there
 * is no {@code libSDL3.so} to load first, and the C++ host keeps a plain {@code int main(int, char**)}, which SDL calls
 * instead of {@code SDL_main}.
 *
 * <p><b>Edge to edge.</b> The window draws behind the status bar, the navigation bar and a display cutout, with both
 * bars transparent (the theme, {@code ImluiTheme}, and {@link #applyEdgeToEdge()}). SDL reports the bars' insets as
 * the window's safe area, inside which imlui lays out the content, while the app's background (and a bottom
 * navigation bar's) shows under the bars. SDL resets the window's system UI flags whenever it changes the window's
 * style (fullscreen or not, at start-up too), so the edge-to-edge settings are applied again after each of those.
 * On Android 10 (API 29), where SDL reports no insets (its surface reads them with API 30's
 * {@code WindowInsets.Type}), the window is laid out behind the bars with the system UI flags
 * ({@code SYSTEM_UI_FLAG_LAYOUT_*}) and {@link Surface} reports the safe area itself, from the pre-30 insets
 * ({@link #reportLegacyInsets}).
 *
 * <p><b>The safe area.</b> SDL's surface reports the system bars', the cutout's and the system gestures' insets as
 * the safe area. The gesture insets aren't for content (Android keeps only draggable things out of them): with
 * gesture navigation they are bands on the left and right edges (the back gesture's) and a taller band at the bottom,
 * which would push the whole UI inwards. {@link Surface} drops them, so the safe area is the bars and the cutout.
 * On Android 10 it is the bars' stable insets and the cutout's safe insets (no gestures there).
 *
 * <p><b>System bar icons.</b> imlui sends {@link #COMMAND_SYSTEM_BARS} (SDL_SendAndroidMessage) when the app's
 * background turns light or dark: dark icons over a light background, light icons over a dark one.
 *
 * <p><b>Dynamic color.</b> imlui asks {@link #getSystemPalettes()} (through JNI) for the system's dynamic color
 * palettes (Material You, Android 12 and later), which a theme with {@code dynamicColor = true} is made from.
 *
 * <p><b>The on-screen keyboard.</b> The window neither pans nor (edge to edge) resizes for the keyboard
 * ({@code adjustResize}): {@link Surface} reports the keyboard's height over the window's bottom edge (the IME's window
 * inset, frame by frame while it slides) to the C++ side ({@link #nativeKeyboardInset}), which lays the content out
 * above it and scrolls the field being edited into view. On Android 10 the IME has no inset type and no animation of
 * its own: the keyboard is the bottom system window inset when it is more than the bars' (the stable one), reported
 * at once, and its going down is told to SDL ({@code onNativeScreenKeyboardHidden}), as SDL's surface does on 11 and
 * later. Before each text input starts, imlui sends {@link #COMMAND_IME_OPTIONS} with the IME options (the action
 * key: Done, Next, Search...), which SDL doesn't set; {@link #textEdit()} puts imlui's {@link ImluiTextEdit} in place
 * of SDL's editor view to apply them. A field asking for another keyboard while it is up sends
 * {@link #COMMAND_RESTART_INPUT} with its input type: the input restarts without the keyboard going down
 * (src/wrap/text_input.cppm).
 *
 * <p><b>Permissions.</b> The app declares its permissions with imlui_add_app's {@code PERMISSIONS} (the manifest's
 * {@code <uses-permission>} lines); imlui's C++ side asks for their states with {@link #permissionStates}, asks the
 * user with {@link #requestPermissions(String[])} (request code {@link #REQUEST_PERMISSIONS}, whose result calls
 * {@link #nativePermissionsResult}) and opens the app's page in the system settings with {@link #openAppSettings()},
 * each through JNI from SDL's thread. Android doesn't tell a permission never asked for from one the user said
 * "don't ask again" to: both are not granted, without a rationale to show. A permission whose rationale was shown once
 * (Android shows it after the first denial) is remembered in the shared preferences {@code imlui.permissions}; not
 * granted, without a rationale now but with one before, it is blocked (only the settings can grant it). A permission
 * seen granted is forgotten there: a grant "only this time" that expired, or one the system took back, asks again. A
 * dialog dismissed on the first request, which leaves no rationale, keeps the permission at "prompt". Other request
 * codes (SDL's own, {@code SDL_RequestAndroidPermission}) go to {@link SDLActivity}. A request whose result never
 * comes (a subclass's {@code onRequestPermissionsResult} that doesn't call this one's) ends when the activity is
 * resumed after its dialog: the result always comes before {@code onResume}. {@link #permissionRequestInFlight()}
 * tells the C++ side whether one is in flight, so it doesn't wait for a result no activity will deliver.
 *
 * <p><b>Notifications.</b> imlui's C++ side (src/wrap/notifications_android.cpp) makes the app's channel with
 * {@link #initializeNotifications(String)}, posts and removes a notification by its tag with
 * {@link #showNotification(String, String, String)} and {@link #cancelNotification(String)}, and asks
 * {@link #notificationsEnabled()}, each through JNI from SDL's thread. The small icon is the drawable
 * {@code imlui_notification} (imlui's, or imlui_add_app's {@code NOTIFICATION_ICON}). A tap opens this activity
 * (singleInstance: the running one gets {@link #onNewIntent}) with the tag and the process's {@link #RUN_TOKEN} in the
 * intent's extras; {@link #handleNotificationIntent} calls {@link #nativeNotificationTapped} when the token is this
 * process's, and drops the extras so the tap isn't reported twice. A notification from an earlier run just opens the
 * app.
 */
public class ImluiActivity extends SDLActivity {
    /**
     * imlui's message for the system bars' icons, with 1 for a light background (dark icons) and 0 for a dark one:
     * the C++ side's {@code platform::Window::androidSystemBarsCommand} (src/wrap/window.cppm), which must be the
     * same number (the test android.constants checks). SDL leaves commands from 0x8000 up to the app.
     */
    public static final int COMMAND_SYSTEM_BARS = 0x8100;

    /**
     * imlui's message with the IME options ({@code EditorInfo.imeOptions}: the action, flags) of the next text input:
     * the C++ side's {@code platform::androidImeOptionsCommand} (src/wrap/text_input.cppm), the same number (the test
     * android.constants checks).
     */
    public static final int COMMAND_IME_OPTIONS = 0x8101;

    /**
     * imlui's message that restarts the text input with an input type ({@code EditorInfo.inputType}), after
     * {@link #COMMAND_IME_OPTIONS}: the C++ side's {@code platform::androidRestartInputCommand}.
     */
    public static final int COMMAND_RESTART_INPUT = 0x8102;

    /**
     * The request code of imlui's permission requests ({@link #requestPermissions(String[])}): the C++ side's, the
     * same number (the test android.constants checks). SDL numbers its own requests from 0 up.
     */
    public static final int REQUEST_PERMISSIONS = 0x494D;

    /** {@link #permissionStates}: granted. */
    public static final int PERMISSION_GRANTED = 0;
    /** {@link #permissionStates}: not granted, and a request would show the system's dialog. */
    public static final int PERMISSION_PROMPT = 1;
    /** {@link #permissionStates}: denied once; a request shows the dialog again. */
    public static final int PERMISSION_DENIED = 2;
    /** {@link #permissionStates}: denied for good ("don't ask again", or twice): only the settings can grant it. */
    public static final int PERMISSION_BLOCKED = 3;
    /** {@link #permissionStates}: not in the app's manifest: a request can't grant it. */
    public static final int PERMISSION_UNDECLARED = 4;

    /** The shared preferences with each permission whose rationale Android asked to show (true). */
    private static final String PERMISSION_PREFERENCES = "imlui.permissions";

    /** The app's background is light: the bars' icons are dark. */
    private boolean mLightBackground = false;

    /** The keyboard's height last reported to the C++ side, -1 before the first. */
    private static int sKeyboardInset = -1;

    /** The keyboard's height over the window's bottom edge, in pixels (src/wrap/text_input.cppm). */
    private static native void nativeKeyboardInset(int inset);

    /** Guards the request's state below and its end ({@link #finishPermissionsRequest()}). */
    private final Object mPermissionsLock = new Object();

    /** One of imlui's permission requests is in flight (from the request until its result). */
    private boolean mPermissionsRequesting = false;

    /** The request in flight has asked Android for its dialog (on the UI thread). */
    private boolean mPermissionsDialogAsked = false;

    /** The activity was paused since the dialog was asked for: its next onResume comes after the dialog closed. */
    private boolean mPermissionsDialogPaused = false;

    /** The permissions of the app's manifest, read once. */
    private Set<String> mDeclaredPermissions = null;

    /** imlui's permission request has its result: the C++ side asks for the states again. */
    private static native void nativePermissionsResult();

    /** The one notification channel of imlui's notifications, named after the app. */
    public static final String NOTIFICATION_CHANNEL = "imlui";

    /** The drawable that is the notifications' small icon: imlui's, or imlui_add_app's NOTIFICATION_ICON. */
    public static final String NOTIFICATION_ICON = "imlui_notification";

    /** The notifications' id: each is told apart by its tag, so one with the same tag replaces it. */
    private static final int NOTIFICATION_ID = 0;

    /** A notification's intent extras: its tag, and the run token of the process that showed it. */
    public static final String EXTRA_NOTIFICATION_TAG = "org.imlui.notification.tag";
    public static final String EXTRA_NOTIFICATION_RUN = "org.imlui.notification.run";

    /** This process's token: a tap on a notification with another (an earlier run's) isn't reported. */
    private static final String RUN_TOKEN = UUID.randomUUID().toString();

    /** The user tapped the notification with this tag, which this process showed. */
    private static native void nativeNotificationTapped(String tag);

    /** {@code libmain.so}, with SDL linked in. */
    @Override
    protected String[] getLibraries() {
        return new String[] {"main"};
    }

    /** The host's plain {@code main}, exported by imlui_add_app's version script. */
    @Override
    protected String getMainFunction() {
        return "main";
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new Surface(context);
    }

    /**
     * SDL's surface, reporting the safe area without the system gestures' insets, and the keyboard's height
     * ({@link #reportKeyboardInset}).
     */
    public static class Surface extends SDLSurface {
        /** An animation of the keyboard is running: its frames report the height, not the insets' end state. */
        private boolean mKeyboardAnimating = false;

        public Surface(Context context) {
            super(context);
            followKeyboard();
        }

        /**
         * Reports the keyboard's height as it slides in and out (Android 11 and later): the content above it follows
         * it. The end state Android dispatches to {@link #onApplyWindowInsets} as the animation starts is left out
         * meanwhile, and the height it ends at is reported when it ends.
         */
        protected void followKeyboard() {
            if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
                return;
            }
            setWindowInsetsAnimationCallback(
                new WindowInsetsAnimation.Callback(WindowInsetsAnimation.Callback.DISPATCH_MODE_CONTINUE_ON_SUBTREE) {
                    @Override
                    public void onPrepare(WindowInsetsAnimation animation) {
                        if ((animation.getTypeMask() & WindowInsets.Type.ime()) != 0) {
                            mKeyboardAnimating = true;
                        }
                    }

                    @Override
                    public WindowInsets onProgress(WindowInsets insets, List<WindowInsetsAnimation> running) {
                        reportKeyboardInset(insets);
                        return insets;
                    }

                    @Override
                    public void onEnd(WindowInsetsAnimation animation) {
                        if ((animation.getTypeMask() & WindowInsets.Type.ime()) == 0) {
                            return;
                        }
                        mKeyboardAnimating = false;
                        WindowInsets insets = getRootWindowInsets();
                        if (insets != null) {
                            reportKeyboardInset(insets);
                        }
                    }
                });
        }

        @Override
        public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
            if (Build.VERSION.SDK_INT >= 30 /* Android 11 (R) */) {
                WindowInsets content = new WindowInsets.Builder(insets)
                    .setInsets(WindowInsets.Type.systemGestures(), Insets.NONE)
                    .setInsets(WindowInsets.Type.mandatorySystemGestures(), Insets.NONE)
                    .build();
                super.onApplyWindowInsets(v, content);
                if (!mKeyboardAnimating) {
                    reportKeyboardInset(insets);
                }
                return insets;
            }
            reportLegacyInsets(insets);
            return super.onApplyWindowInsets(v, insets);
        }

        /**
         * Android 10 (API 29), where SDL's surface reports nothing: the safe area (to SDL, as its surface does on 11
         * and later) and the keyboard's height, from the pre-30 insets. The window is laid out behind the bars with
         * {@code SYSTEM_UI_FLAG_LAYOUT_STABLE} ({@link ImluiActivity#applySystemUiFlags}), so the system window
         * insets are the bars' as if shown, or the keyboard's at the bottom while it is up (the soft input mode
         * {@code adjustResize} puts it there instead of resizing the window); the stable insets are the bars' alone.
         * In SDL's fullscreen mode the bars are hidden: only the cutout is left.
         */
        @SuppressWarnings("deprecation")
        protected void reportLegacyInsets(WindowInsets insets) {
            // The decor view consumes the stable insets before its children see them: the root's are whole.
            WindowInsets root = getRootWindowInsets();
            WindowInsets stable = root != null ? root : insets;
            int left = 0;
            int right = 0;
            int top = 0;
            int bottom = 0;
            if (!mFullscreenModeActive) {
                left = stable.getStableInsetLeft();
                right = stable.getStableInsetRight();
                top = stable.getStableInsetTop();
                bottom = stable.getStableInsetBottom();
            }
            DisplayCutout cutout = insets.getDisplayCutout();
            if (cutout != null) {
                left = Math.max(left, cutout.getSafeInsetLeft());
                right = Math.max(right, cutout.getSafeInsetRight());
                top = Math.max(top, cutout.getSafeInsetTop());
                bottom = Math.max(bottom, cutout.getSafeInsetBottom());
            }
            onNativeInsetsChanged(left, right, top, bottom);

            // Over the window's bottom edge, as the IME's inset on 11 and later: the navigation bar (which the keyboard
            // covers) included. Up when the bottom inset is more than the bars'.
            int system = insets.getSystemWindowInsetBottom();
            int keyboard = system > stable.getStableInsetBottom() ? system : 0;
            int previous = sKeyboardInset;
            reportKeyboardHeight(keyboard);
            // SDL says the keyboard is shown when it asks for it, and hidden only when it hides it itself: the
            // keyboard's own hide key would leave the field edited. SDL's surface tells it both on 11 and later.
            if (keyboard > 0 && previous <= 0) {
                onNativeScreenKeyboardShown();
            } else if (keyboard == 0 && previous > 0) {
                onNativeScreenKeyboardHidden();
            }
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        applyEdgeToEdge();
        applySoftInputMode();
        // A recreated activity (savedInstanceState) gets its first intent again: its tap was reported then.
        if (savedInstanceState == null) {
            handleNotificationIntent(getIntent());
        }
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        handleNotificationIntent(intent);
    }

    @Override
    protected boolean sendCommand(int command, Object data) {
        boolean sent = super.sendCommand(command, data);
        // SDL's handler sets the window's style from the UI thread's queue; this runs after it, from the same queue.
        if (command == COMMAND_CHANGE_WINDOW_STYLE) {
            new Handler(Looper.getMainLooper()).post(this::applyEdgeToEdge);
        }
        return sent;
    }

    @Override
    protected boolean onUnhandledMessage(int command, Object param) {
        if (command == COMMAND_SYSTEM_BARS && param instanceof Integer) {
            mLightBackground = (Integer) param != 0;
            applySystemBarsAppearance();
            return true;
        }
        if (handleTextInputMessage(command, param)) {
            return true;
        }
        return super.onUnhandledMessage(command, param);
    }

    // ---------------------------------------------------------------- the on-screen keyboard

    /**
     * The window neither pans nor (edge to edge) resizes for the keyboard: imlui lays the content out above it. The
     * manifest imlui_add_app generates says the same; this is for an app's own manifest.
     */
    protected void applySoftInputMode() {
        Window window = getWindow();
        if (window != null) {
            window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        }
    }

    /** imlui's text input messages ({@link #COMMAND_IME_OPTIONS}, {@link #COMMAND_RESTART_INPUT}), on the UI thread. */
    protected boolean handleTextInputMessage(int command, Object param) {
        if (command != COMMAND_IME_OPTIONS && command != COMMAND_RESTART_INPUT) {
            return false;
        }
        ImluiTextEdit edit = textEdit();
        if (edit == null || !(param instanceof Integer)) {
            return true;
        }
        int value = (Integer) param;
        if (command == COMMAND_IME_OPTIONS) {
            edit.imeOptions = value;
        } else {
            edit.setTextInputType(value);
            InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
            if (imm != null) {
                imm.restartInput(edit);
            }
        }
        return true;
    }

    /**
     * SDL's text editor view as imlui's {@link ImluiTextEdit}: made (in place of one SDL made) before SDL shows the
     * keyboard, which only makes its own when there is none. Null before SDL's layout exists.
     */
    protected ImluiTextEdit textEdit() {
        if (mTextEdit instanceof ImluiTextEdit) {
            return (ImluiTextEdit) mTextEdit;
        }
        if (mLayout == null) {
            return null;
        }
        if (mTextEdit != null) {
            mLayout.removeView(mTextEdit);
        }
        ImluiTextEdit edit = new ImluiTextEdit(this);
        // No size until SDL shows the keyboard and places it at the text input area (as SDL hides it).
        mLayout.addView(edit, new RelativeLayout.LayoutParams(0, 0));
        mTextEdit = edit;
        return edit;
    }

    /** Tells the C++ side the IME's inset over the window's bottom edge, when it changed (Android 11 and later). */
    protected static void reportKeyboardInset(WindowInsets insets) {
        if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
            return;
        }
        reportKeyboardHeight(insets.getInsets(WindowInsets.Type.ime()).bottom);
    }

    /** Tells the C++ side the keyboard's height over the window's bottom edge, in pixels, when it changed. */
    protected static void reportKeyboardHeight(int height) {
        int inset = Math.max(0, height);
        if (inset == sKeyboardInset) {
            return;
        }
        sKeyboardInset = inset;
        try {
            nativeKeyboardInset(inset);
        } catch (UnsatisfiedLinkError e) {
            // A libmain.so without imlui's text input: nothing to tell.
        }
    }

    /**
     * Lays the window out behind the system bars and the cutout, with transparent bars. Android 10 has no
     * {@code setDecorFitsSystemWindows} and no {@code LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS}: the system UI flags
     * ({@link #applySystemUiFlags}) and {@code SHORT_EDGES} (a phone's cutouts are on a short edge) instead.
     */
    protected void applyEdgeToEdge() {
        Window window = getWindow();
        if (window == null) {
            return;
        }
        if (Build.VERSION.SDK_INT >= 30 /* Android 11 (R) */) {
            window.setDecorFitsSystemWindows(false);
        }
        window.setStatusBarColor(Color.TRANSPARENT);
        window.setNavigationBarColor(Color.TRANSPARENT);
        window.setStatusBarContrastEnforced(false);
        window.setNavigationBarContrastEnforced(false);
        WindowManager.LayoutParams attributes = window.getAttributes();
        attributes.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30 /* Android 11 (R) */
            ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        window.setAttributes(attributes);
        applySystemBarsAppearance();
    }

    /** Dark bar icons over a light background, light ones over a dark one. */
    protected void applySystemBarsAppearance() {
        Window window = getWindow();
        View decor = window != null ? window.peekDecorView() : null;
        if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
            applySystemUiFlags(mSurface);
            return;
        }
        WindowInsetsController controller = decor != null ? decor.getWindowInsetsController() : null;
        if (controller == null) {
            return;
        }
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                  | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        controller.setSystemBarsAppearance(mLightBackground ? light : 0, light);
    }

    /**
     * Android 10: the window laid out behind the bars ({@code SYSTEM_UI_FLAG_LAYOUT_*}: stable, so the insets keep
     * the bars' sizes) and the bars' icons ({@code SYSTEM_UI_FLAG_LIGHT_STATUS_BAR}, {@code LIGHT_NAVIGATION_BAR}).
     *
     * <p>Set on SDL's surface view, not on the decor view: the window's flags are those of all its views together,
     * and SDL sets the decor view's at each change of the window's style (dropping the layout flags), then waits for
     * the window to be resized before {@link #sendCommand} returns. Flags set again after that make the window shrink
     * inside the bars and grow back at once, and the frames stayed drawn at the shrunk size, stretched. SDL never sets
     * its surface's, so these hold through its changes; in its fullscreen mode, its flags hide the bars.
     */
    @SuppressWarnings("deprecation")
    protected void applySystemUiFlags(View view) {
        if (view == null) {
            return;
        }
        int flags = View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                  | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                  | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN;
        if (mLightBackground) {
            flags |= View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
        }
        view.setSystemUiVisibility(flags);
    }

    /** Whether imlui last asked for dark bar icons (a light background). */
    protected boolean isLightBackground() {
        return mLightBackground;
    }

    // ---------------------------------------------------------------- permissions

    /**
     * The state of each permission (full names, android.permission.CAMERA): {@link #PERMISSION_GRANTED},
     * {@link #PERMISSION_PROMPT}, {@link #PERMISSION_DENIED}, {@link #PERMISSION_BLOCKED} or
     * {@link #PERMISSION_UNDECLARED}. Called through JNI from SDL's thread.
     */
    public int[] permissionStates(String[] permissions) {
        Set<String> declared = declaredPermissions();
        int[] states = new int[permissions.length];
        for (int i = 0; i < permissions.length; ++i) {
            String permission = permissions[i];
            if (!declared.contains(permission)) {
                states[i] = PERMISSION_UNDECLARED;
            } else if (checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED) {
                forgetRationale(permission);
                states[i] = PERMISSION_GRANTED;
            } else if (shouldShowRequestPermissionRationale(permission)) {
                rememberRationale(permission);
                states[i] = PERMISSION_DENIED;
            } else if (permissionPreferences().getBoolean(permission, false)) {
                states[i] = PERMISSION_BLOCKED;
            } else {
                states[i] = PERMISSION_PROMPT;
            }
        }
        return states;
    }

    /**
     * Asks the user for the permissions (the system's dialog, on the UI thread), with {@link #REQUEST_PERMISSIONS};
     * the result calls {@link #nativePermissionsResult}. False when one of imlui's requests is still in flight.
     * Called through JNI from SDL's thread.
     */
    public boolean requestPermissions(String[] permissions) {
        synchronized (mPermissionsLock) {
            if (mPermissionsRequesting) {
                return false;
            }
            mPermissionsRequesting = true;
            mPermissionsDialogAsked = false;
            mPermissionsDialogPaused = false;
        }
        String[] copy = permissions.clone();
        runOnUiThread(() -> {
            if (copy.length == 0) {
                // Android rejects an empty request: the result at once.
                finishPermissionsRequest();
                return;
            }
            try {
                requestPermissions(copy, REQUEST_PERMISSIONS);
            } catch (RuntimeException e) {
                // No dialog, so no result: end the request now.
                finishPermissionsRequest();
                return;
            }
            synchronized (mPermissionsLock) {
                mPermissionsDialogAsked = mPermissionsRequesting;
            }
        });
        return true;
    }

    /**
     * Whether one of imlui's permission requests is in flight: its dialog up, or its result still to come. False only
     * once {@link #nativePermissionsResult} was called for it. Called through JNI from SDL's thread.
     */
    public boolean permissionRequestInFlight() {
        synchronized (mPermissionsLock) {
            return mPermissionsRequesting;
        }
    }

    @Override
    protected void onPause() {
        synchronized (mPermissionsLock) {
            if (mPermissionsDialogAsked) {
                mPermissionsDialogPaused = true;
            }
        }
        super.onPause();
    }

    @Override
    protected void onResume() {
        boolean lost;
        synchronized (mPermissionsLock) {
            // The dialog's result comes before onResume: a request still in flight here lost it.
            lost = mPermissionsRequesting && mPermissionsDialogPaused;
        }
        if (lost) {
            finishPermissionsRequest();
        }
        super.onResume();
    }

    /** Opens the app's page in the system settings, where the user grants a blocked permission. */
    public void openAppSettings() {
        runOnUiThread(() -> {
            Intent intent = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                                       Uri.fromParts("package", getPackageName(), null));
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            try {
                startActivity(intent);
            } catch (ActivityNotFoundException e) {
                // A system without the settings page: nothing to open.
            }
        });
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        if (requestCode != REQUEST_PERMISSIONS) {
            super.onRequestPermissionsResult(requestCode, permissions, grantResults);
            return;
        }
        for (int i = 0; i < permissions.length; ++i) {
            String permission = permissions[i];
            if (i < grantResults.length && grantResults[i] == PackageManager.PERMISSION_GRANTED) {
                forgetRationale(permission);
            } else if (shouldShowRequestPermissionRationale(permission)) {
                rememberRationale(permission);
            }
        }
        finishPermissionsRequest();
    }

    /**
     * Ends imlui's request in flight and tells the C++ side: told first, then ended, under one lock, so that the C++
     * side has the result once {@link #permissionRequestInFlight()} says false, and a next request waits for the end.
     */
    protected void finishPermissionsRequest() {
        synchronized (mPermissionsLock) {
            try {
                nativePermissionsResult();
            } catch (UnsatisfiedLinkError e) {
                // A libmain.so without imlui's permissions: nothing to tell.
            } finally {
                mPermissionsRequesting = false;
                mPermissionsDialogAsked = false;
                mPermissionsDialogPaused = false;
            }
        }
    }

    /** The permissions the app's manifest asks for ({@code PackageInfo.requestedPermissions}). */
    protected synchronized Set<String> declaredPermissions() {
        if (mDeclaredPermissions == null) {
            Set<String> declared = new HashSet<>();
            try {
                PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), PackageManager.GET_PERMISSIONS);
                if (info.requestedPermissions != null) {
                    declared.addAll(Arrays.asList(info.requestedPermissions));
                }
            } catch (PackageManager.NameNotFoundException e) {
                // The app's own package is always there.
            }
            mDeclaredPermissions = declared;
        }
        return mDeclaredPermissions;
    }

    private SharedPreferences permissionPreferences() {
        return getSharedPreferences(PERMISSION_PREFERENCES, Context.MODE_PRIVATE);
    }

    /** The permission is granted: a rationale shown before no longer means blocked once it is taken back. */
    private void forgetRationale(String permission) {
        SharedPreferences preferences = permissionPreferences();
        if (preferences.contains(permission)) {
            preferences.edit().remove(permission).apply();
        }
    }

    /** Android asked to show the permission's rationale: denied once, so without one later it is blocked. */
    private void rememberRationale(String permission) {
        SharedPreferences preferences = permissionPreferences();
        if (!preferences.getBoolean(permission, false)) {
            preferences.edit().putBoolean(permission, true).apply();
        }
    }

    // ---------------------------------------------------------------- notifications

    /**
     * Makes (or renames) the app's notification channel, {@link #NOTIFICATION_CHANNEL}, named {@code name} (the app's
     * label when empty). Called through JNI from SDL's thread.
     */
    public boolean initializeNotifications(String name) {
        NotificationManager manager = getSystemService(NotificationManager.class);
        if (manager == null) {
            return false;
        }
        CharSequence label = name;
        if (name == null || name.isEmpty()) {
            label = getApplicationInfo().loadLabel(getPackageManager());
        }
        manager.createNotificationChannel(
            new NotificationChannel(NOTIFICATION_CHANNEL, label, NotificationManager.IMPORTANCE_DEFAULT));
        return true;
    }

    /**
     * Whether a notification would show: the app's notifications on (on Android 13 and later that is the permission
     * POST_NOTIFICATIONS granted too) and its channel not switched off. Called through JNI from SDL's thread.
     */
    public boolean notificationsEnabled() {
        if (Build.VERSION.SDK_INT >= 33 /* Android 13 (T) */
            && checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED) {
            return false;
        }
        NotificationManager manager = getSystemService(NotificationManager.class);
        if (manager == null || !manager.areNotificationsEnabled()) {
            return false;
        }
        NotificationChannel channel = manager.getNotificationChannel(NOTIFICATION_CHANNEL);
        return channel == null || channel.getImportance() != NotificationManager.IMPORTANCE_NONE;
    }

    /**
     * Posts a notification (replacing the one with the same tag): its title, its text (none when empty), the small
     * icon {@link #notificationIcon()}, gone once tapped, and a tap opening this activity with the tag and
     * {@link #RUN_TOKEN}. False when notifications are off ({@link #notificationsEnabled()}) or Android refused. Called
     * through JNI from SDL's thread, after {@link #initializeNotifications(String)}.
     */
    public boolean showNotification(String tag, String title, String text) {
        if (!notificationsEnabled()) {
            return false;
        }
        NotificationManager manager = getSystemService(NotificationManager.class);
        Intent intent = new Intent(this, getClass());
        // An identifier of its own: a PendingIntent per tag, which another tag's can't update.
        intent.setIdentifier("org.imlui.notification:" + tag);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        intent.putExtra(EXTRA_NOTIFICATION_TAG, tag);
        intent.putExtra(EXTRA_NOTIFICATION_RUN, RUN_TOKEN);
        PendingIntent tap = PendingIntent.getActivity(this, tag.hashCode(), intent,
            PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Notification.Builder builder = new Notification.Builder(this, NOTIFICATION_CHANNEL)
            .setSmallIcon(notificationIcon())
            .setContentTitle(title)
            .setAutoCancel(true)
            .setContentIntent(tap);
        if (text != null && !text.isEmpty()) {
            builder.setContentText(text).setStyle(new Notification.BigTextStyle().bigText(text));
        }
        try {
            manager.notify(tag, NOTIFICATION_ID, builder.build());
        } catch (RuntimeException e) {
            // A SecurityException (the permission taken back meanwhile), a bad icon: not shown.
            return false;
        }
        return true;
    }

    /** Removes the notification with the tag, if it is still shown. Called through JNI from SDL's thread. */
    public void cancelNotification(String tag) {
        NotificationManager manager = getSystemService(NotificationManager.class);
        if (manager != null) {
            manager.cancel(tag, NOTIFICATION_ID);
        }
    }

    /** The small icon: the drawable {@link #NOTIFICATION_ICON}, else the app's icon. */
    protected int notificationIcon() {
        int icon = getResources().getIdentifier(NOTIFICATION_ICON, "drawable", getPackageName());
        return icon != 0 ? icon : getApplicationInfo().icon;
    }

    /**
     * An intent that opened (or came to) the activity: when it is a tap on a notification this process showed, tells
     * the C++ side its tag. Its extras are dropped, so it is told once; an intent from the recent apps (an old one
     * again) isn't one.
     */
    protected void handleNotificationIntent(Intent intent) {
        if (intent == null || !intent.hasExtra(EXTRA_NOTIFICATION_TAG)) {
            return;
        }
        String tag = intent.getStringExtra(EXTRA_NOTIFICATION_TAG);
        String run = intent.getStringExtra(EXTRA_NOTIFICATION_RUN);
        intent.removeExtra(EXTRA_NOTIFICATION_TAG);
        intent.removeExtra(EXTRA_NOTIFICATION_RUN);
        if (tag == null || !RUN_TOKEN.equals(run)
            || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) {
            return;
        }
        try {
            nativeNotificationTapped(tag);
        } catch (UnsatisfiedLinkError e) {
            // A libmain.so without imlui's notifications, or not loaded: nothing to tell.
        }
    }

    // ---- Dynamic color (Material You) ----

    /**
     * The system's dynamic color palettes, Android 12 (API 31) and later: accent1, accent2, accent3, neutral1 and
     * neutral2, each with its 13 stops 0, 10, 50, 100, 200, ..., 900, 1000 (tone 100 to tone 0), as ARGB; null before
     * Android 12. The system derives them from the wallpaper (or the colors picked in its settings).
     *
     * <p>imlui's C++ side ({@code platform::readSystemAppearance}, src/wrap/system_appearance.cppm) calls it through
     * JNI, from SDL's thread, when the app starts, when the system's dark mode changes and when the app is back in the
     * foreground: Android recreates the activity when the palettes change, and SDL then starts the app's
     * {@code main} again. Its name and the number of colors are the C++ side's {@code androidSystemPalettesMethod}
     * and {@code androidSystemPalettesCount} (the test android.constants checks them and the order below).
     */
    public int[] getSystemPalettes() {
        if (Build.VERSION.SDK_INT < 31 /* Android 12 (S) */) {
            return null;
        }
        Resources resources = getResources();
        int[] colors = new int[SYSTEM_PALETTES.length];
        for (int i = 0; i < SYSTEM_PALETTES.length; ++i) {
            colors[i] = resources.getColor(SYSTEM_PALETTES[i], null);
        }
        return colors;
    }

    /** getSystemPalettes()'s colors, in its order (compile-time constants: nothing is looked up before Android 12). */
    private static final int[] SYSTEM_PALETTES = {
        android.R.color.system_accent1_0, android.R.color.system_accent1_10, android.R.color.system_accent1_50,
        android.R.color.system_accent1_100, android.R.color.system_accent1_200, android.R.color.system_accent1_300,
        android.R.color.system_accent1_400, android.R.color.system_accent1_500, android.R.color.system_accent1_600,
        android.R.color.system_accent1_700, android.R.color.system_accent1_800, android.R.color.system_accent1_900,
        android.R.color.system_accent1_1000,
        android.R.color.system_accent2_0, android.R.color.system_accent2_10, android.R.color.system_accent2_50,
        android.R.color.system_accent2_100, android.R.color.system_accent2_200, android.R.color.system_accent2_300,
        android.R.color.system_accent2_400, android.R.color.system_accent2_500, android.R.color.system_accent2_600,
        android.R.color.system_accent2_700, android.R.color.system_accent2_800, android.R.color.system_accent2_900,
        android.R.color.system_accent2_1000,
        android.R.color.system_accent3_0, android.R.color.system_accent3_10, android.R.color.system_accent3_50,
        android.R.color.system_accent3_100, android.R.color.system_accent3_200, android.R.color.system_accent3_300,
        android.R.color.system_accent3_400, android.R.color.system_accent3_500, android.R.color.system_accent3_600,
        android.R.color.system_accent3_700, android.R.color.system_accent3_800, android.R.color.system_accent3_900,
        android.R.color.system_accent3_1000,
        android.R.color.system_neutral1_0, android.R.color.system_neutral1_10, android.R.color.system_neutral1_50,
        android.R.color.system_neutral1_100, android.R.color.system_neutral1_200, android.R.color.system_neutral1_300,
        android.R.color.system_neutral1_400, android.R.color.system_neutral1_500, android.R.color.system_neutral1_600,
        android.R.color.system_neutral1_700, android.R.color.system_neutral1_800, android.R.color.system_neutral1_900,
        android.R.color.system_neutral1_1000,
        android.R.color.system_neutral2_0, android.R.color.system_neutral2_10, android.R.color.system_neutral2_50,
        android.R.color.system_neutral2_100, android.R.color.system_neutral2_200, android.R.color.system_neutral2_300,
        android.R.color.system_neutral2_400, android.R.color.system_neutral2_500, android.R.color.system_neutral2_600,
        android.R.color.system_neutral2_700, android.R.color.system_neutral2_800, android.R.color.system_neutral2_900,
        android.R.color.system_neutral2_1000,
    };
}
