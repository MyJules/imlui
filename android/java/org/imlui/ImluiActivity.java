package org.imlui;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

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
 */
public class ImluiActivity extends SDLActivity {
    /**
     * imlui's message for the system bars' icons, with 1 for a light background (dark icons) and 0 for a dark one:
     * the C++ side's {@code platform::Window::androidSystemBarsCommand} (src/wrap/window.cppm), which must be the
     * same number (the test android.constants checks). SDL leaves commands from 0x8000 up to the app.
     */
    public static final int COMMAND_SYSTEM_BARS = 0x8100;

    /** The app's background is light: the bars' icons are dark. */
    private boolean mLightBackground = false;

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

    /** SDL's surface, reporting the safe area without the system gestures' insets. */
    public static class Surface extends SDLSurface {
        public Surface(Context context) {
            super(context);
        }

        @Override
        public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
            if (Build.VERSION.SDK_INT >= 30 /* Android 11 (R) */) {
                WindowInsets content = new WindowInsets.Builder(insets)
                    .setInsets(WindowInsets.Type.systemGestures(), Insets.NONE)
                    .setInsets(WindowInsets.Type.mandatorySystemGestures(), Insets.NONE)
                    .build();
                super.onApplyWindowInsets(v, content);
                return insets;
            }
            return super.onApplyWindowInsets(v, insets);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        applyEdgeToEdge();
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
        return super.onUnhandledMessage(command, param);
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
}
