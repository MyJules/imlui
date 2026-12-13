package org.libsdl.app;

import android.content.Context;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;

/**
 * SDL's invisible text editor view (the one the on-screen keyboard connects to), with the IME options imlui asks for:
 * the action key (Done, Next, Search...), which SDL doesn't set.
 *
 * <p>imlui's, in SDL's package because {@link SDLDummyEdit}'s constructor and {@code setInputType} are package
 * private; SDL's sources stay as they are. {@code org.imlui.ImluiActivity} puts it in place of SDL's
 * ({@code SDLActivity.mTextEdit}, which SDL only makes when there is none) and sets {@link #imeOptions} from the C++
 * side's message before each text input starts (src/imlui/features/window/text_input.cppm).
 *
 * <p>A new input type (SDL's, as it shows the keyboard; or imlui's, for a field asking for another keyboard) restarts
 * the input when this view already has the focus and its connection was made with other attributes: the keyboard
 * reads them only when it connects. SDL moves the focus away only when it hides the keyboard itself; after the
 * keyboard's own hide key this view keeps it, and the next field's keyboard came back with the previous field's type.
 */
public class ImluiTextEdit extends SDLDummyEdit {
    /** Added to SDL's IME options (no extract UI, no fullscreen) when the keyboard connects. */
    public int imeOptions;

    /** The input type and imlui's IME options the keyboard's connection was made with; false before one is made. */
    private boolean mConnected = false;
    private int mConnectedInputType;
    private int mConnectedImeOptions;

    public ImluiTextEdit(Context context) {
        super(context);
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
