package org.libsdl.app;

import android.content.Context;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;

/**
 * SDL's invisible text editor view (the one the on-screen keyboard connects to), with the IME options imlui asks for:
 * the action key (Done, Next, Search...), which SDL doesn't set.
 *
 * <p>imlui's, in SDL's package because {@link SDLDummyEdit}'s constructor and {@code setInputType} are package
 * private; SDL's sources stay as they are. {@code org.imlui.ImluiActivity} puts it in place of SDL's
 * ({@code SDLActivity.mTextEdit}, which SDL only makes when there is none) and sets {@link #imeOptions} from the C++
 * side's message before each text input starts (src/wrap/text_input.cppm).
 */
public class ImluiTextEdit extends SDLDummyEdit {
    /** Added to SDL's IME options (no extract UI, no fullscreen) when the keyboard connects. */
    public int imeOptions;

    public ImluiTextEdit(Context context) {
        super(context);
    }

    /** SDL's input type (the class, variation and flags of {@code android.text.InputType}) for the next connection. */
    public void setTextInputType(int inputType) {
        setInputType(inputType);
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        InputConnection connection = super.onCreateInputConnection(outAttrs);
        outAttrs.imeOptions |= imeOptions;
        return connection;
    }
}
