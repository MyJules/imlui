package org.libsdl.app;

import android.content.Context;
import android.graphics.Rect;
import android.os.Build;
import android.view.KeyEvent;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import java.util.HashSet;
import java.util.Set;

/**
 * SDL's invisible text editor view (the one the on-screen keyboard connects to), with the IME options imlui asks for:
 * the action key (Done, Next, Search...), which SDL doesn't set.
 *
 * <p>imlui's, in SDL's package because {@link SDLDummyEdit}'s constructor and {@code setInputType} are package
 * private; SDL's sources stay as they are. {@code org.imlui.ImluiActivity} puts it in place of SDL's
 * ({@code SDLActivity.mTextEdit}, which SDL only makes when there is none) and sets {@link #imeOptions} from the C++
 * side's message before each text input starts (src/imlui/features/gui/text_input.cppm).
 *
 * <p>A new input type (SDL's, as it shows the keyboard; or imlui's, for a field asking for another keyboard) restarts
 * the input when this view already has the focus and its connection was made with other attributes: the keyboard
 * reads them only when it connects. SDL moves the focus away only when it hides the keyboard itself; after the
 * keyboard's own hide key this view keeps it, and the next field's keyboard came back with the previous field's type.
 *
 * <p>A key held since before this view had the focus doesn't repeat into it. A hardware keyboard's Enter that ends a
 * field (Done) gives SDL's surface the focus; held on (or its release lost), the system's repeats followed the focus
 * into the next field, where the keyboard app typed each one as a line break. An EditText doesn't go on either: it
 * runs its action on Enter's release.
 */
public class ImluiTextEdit extends SDLDummyEdit {
    /** Added to SDL's IME options (no extract UI, no fullscreen) when the keyboard connects. */
    public int imeOptions;

    /** The input type and imlui's IME options the keyboard's connection was made with; false before one is made. */
    private boolean mConnected = false;
    private int mConnectedInputType;
    private int mConnectedImeOptions;
    /** The keys pressed while this view had the focus, until their release. */
    private final Set<Integer> mPressed = new HashSet<>();

    public ImluiTextEdit(Context context) {
        super(context);
        if (Build.VERSION.SDK_INT >= 26 /* Android 8.0 (O) */) {
            setDefaultFocusHighlightEnabled(false); // as org.imlui.ImluiActivity.noFocusHighlight
        }
    }

    /** Before the keyboard app sees a key: a repeat of one pressed before this view had the focus goes nowhere. */
    @Override
    public boolean dispatchKeyEventPreIme(KeyEvent event) {
        int key = event.getKeyCode();
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            if (event.getRepeatCount() == 0) {
                mPressed.add(key);
            } else if (!mPressed.contains(key)) {
                return true;
            }
        } else if (event.getAction() == KeyEvent.ACTION_UP) {
            mPressed.remove(key); // and on to SDL: its press may have been the surface's
        }
        return super.dispatchKeyEventPreIme(event);
    }

    @Override
    protected void onFocusChanged(boolean gainFocus, int direction, Rect previouslyFocusedRect) {
        super.onFocusChanged(gainFocus, direction, previouslyFocusedRect);
        mPressed.clear();
    }

    /** SDL's input type (the class, variation and flags of {@code android.text.InputType}) for the next connection. */
    public void setTextInputType(int inputType) {
        setInputType(inputType);
    }

    /** SDL's call (as it shows the keyboard) and imlui's: the input restarts if the keyboard is connected otherwise. */
    @Override
    void setInputType(int inputType) {
        super.setInputType(inputType);
        if (!hasFocus() || !mConnected) {
            return; // the keyboard connects with it when this view takes the focus
        }
        if (mConnectedInputType == inputType && mConnectedImeOptions == imeOptions) {
            return;
        }
        InputMethodManager imm = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null) {
            imm.restartInput(this);
        }
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        InputConnection connection = super.onCreateInputConnection(outAttrs);
        outAttrs.imeOptions |= imeOptions;
        mConnected = true;
        mConnectedInputType = outAttrs.inputType;
        mConnectedImeOptions = imeOptions;
        return connection;
    }
}
