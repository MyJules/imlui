package org.imlui;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Color;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsAnimation;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.view.inputmethod.InputMethodManager;
import android.widget.RelativeLayout;

import java.util.List;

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
 * Android 11 (API 30) and later only: before that SDL reports no insets, and the window stays inside the bars.
 *
 * <p><b>The safe area.</b> SDL's surface reports the system bars', the cutout's and the system gestures' insets as
 * the safe area. The gesture insets aren't for content (Android keeps only draggable things out of them): with
 * gesture navigation they are bands on the left and right edges (the back gesture's) and a taller band at the bottom,
 * which would push the whole UI inwards. {@link Surface} drops them, so the safe area is the bars and the cutout.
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
 * above it and scrolls the field being edited into view. Before each text input starts, imlui sends
 * {@link #COMMAND_IME_OPTIONS} with the IME options (the action key: Done, Next, Search...), which SDL doesn't set;
 * {@link #textEdit()} puts imlui's {@link ImluiTextEdit} in place of SDL's editor view to apply them. A field asking
 * for another keyboard while it is up sends {@link #COMMAND_RESTART_INPUT} with its input type: the input restarts
 * without the keyboard going down (src/wrap/text_input.cppm).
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

    /** The app's background is light: the bars' icons are dark. */
    private boolean mLightBackground = false;

    /** The keyboard's height last reported to the C++ side, -1 before the first. */
    private static int sKeyboardInset = -1;

    /** The keyboard's height over the window's bottom edge, in pixels (src/wrap/text_input.cppm). */
    private static native void nativeKeyboardInset(int inset);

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
            return super.onApplyWindowInsets(v, insets);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        applyEdgeToEdge();
        applySoftInputMode();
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

    /** Tells the C++ side the keyboard's height over the window's bottom edge, when it changed. */
    protected static void reportKeyboardInset(WindowInsets insets) {
        if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
            return;
        }
        int inset = Math.max(0, insets.getInsets(WindowInsets.Type.ime()).bottom);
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

    /** Lays the window out behind the system bars and the cutout, with transparent bars (Android 11 and later). */
    protected void applyEdgeToEdge() {
        if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
            return;
        }
        Window window = getWindow();
        if (window == null) {
            return;
        }
        window.setDecorFitsSystemWindows(false);
        window.setStatusBarColor(Color.TRANSPARENT);
        window.setNavigationBarColor(Color.TRANSPARENT);
        window.setStatusBarContrastEnforced(false);
        window.setNavigationBarContrastEnforced(false);
        WindowManager.LayoutParams attributes = window.getAttributes();
        attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        window.setAttributes(attributes);
        applySystemBarsAppearance();
    }

    /** Dark bar icons over a light background, light ones over a dark one (Android 11 and later). */
    protected void applySystemBarsAppearance() {
        if (Build.VERSION.SDK_INT < 30 /* Android 11 (R) */) {
            return;
        }
        Window window = getWindow();
        View decor = window != null ? window.peekDecorView() : null;
        WindowInsetsController controller = decor != null ? decor.getWindowInsetsController() : null;
        if (controller == null) {
            return;
        }
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                  | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        controller.setSystemBarsAppearance(mLightBackground ? light : 0, light);
    }

    /** Whether imlui last asked for dark bar icons (a light background). */
    protected boolean isLightBackground() {
        return mLightBackground;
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
