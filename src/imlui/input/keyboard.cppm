// The on-screen keyboard (a phone's soft keyboard, the IME): what the text input being edited asks of it, where it is,
// and what the system did with it.
//
//   * What a field asks for: the active text input (a TextField, a SpinBox) calls request() with its Options each frame
//     it is being edited: the kind of keyboard (InputType: a number pad, an e-mail keyboard...), capitalization,
//     autocorrection, and the action key (ImeAction: Done, Next, Search...). The platform (imlui.platform.text_input)
//     turns the request into SDL's text input properties (and on Android the activity's input type and IME options)
//     when it starts the text input, and again when the request changes while it is on. A desktop ignores it.
//   * Next: a single-line field whose action is Next and that was accepted (Enter, the keyboard's Next key) calls
//     focusNext(); the next text field submitted on the same frame takes the focus (takeFocusNext()), and the platform
//     keeps the keyboard up while the focus moves (hopping()), so it doesn't go down and up again between the fields.
//   * Where it is: the platform reports the keyboard's height over the window's bottom edge (setPlatformInset, window
//     coordinates) and whether it is shown (setPlatformShown); tests and previews inject one in dp (inject; Lua:
//     native.injectKeyboard). beginFrame() fixes the frame's inset(), which imlui.runtime.safe_area takes off the
//     bottom of the main viewport's work rect (the content lays out above the keyboard), and which
//     imlui.runtime.keyboard_reveal keeps the edited field above.
//   * The system hid it (Android's Back, the keyboard's own hide key): hiddenBySystem(); the next beginFrame() stops
//     the text input being edited, so the field isn't left active with no keyboard (a tap on it shows the keyboard
//     again: it activates the field anew). A tap on a field that is still active asks for the keyboard (requestShow()).
//
// A base module: the platform's wrapper feeds it, as it feeds imlui.input.pointer_input. Main thread only, like ImGui.
export module imlui.input.keyboard;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.theme.dpi;

export namespace imlui::keyboard {

/// The kind of text a field takes, which picks the keyboard.
enum class InputType { Text, Number, Decimal, Email, Url, Phone };
/// Which letters the keyboard capitalizes as it types.
enum class Capitalize { None, Sentences, Words, Characters };
/// The keyboard's action key (Android's IME action): what Enter shows as.
enum class ImeAction { Done, Next, Search, Go, Send };

/// What a text input asks of the keyboard.
struct Options {
    InputType type = InputType::Text;
    bool password = false;        ///< a password (or a PIN, with a number type): no suggestions, no learning
    bool passwordVisible = false; ///< the password is shown (its visibility toggle): a visible-password keyboard
    bool multiline = false;       ///< Enter types a new line (no action key)
    bool signedNumber = false;    ///< a number may be negative (a minus key)
    /// Unset: sentences for plain text, none for the other types and passwords (SDL's defaults).
    std::optional<Capitalize> capitalize = std::nullopt;
    /// Unset: on for plain text, off for the other types and passwords.
    std::optional<bool> autocorrect = std::nullopt;
    /// Unset: the keyboard's own choice (Android: unspecified).
    std::optional<ImeAction> action = std::nullopt;
    friend bool operator==(const Options&, const Options&) = default;
};

// ---- what the text input being edited asks for

/// The active text input's options, this frame: call each frame while it is being edited.
void request(const Options& options);
/// What the active text input asked for this frame (or last frame, between frames); nullopt when nothing did.
[[nodiscard]] std::optional<Options> requested();
/// A tap on a text input that was already being edited: the keyboard shows again if it was hidden.
void requestShow();
/// Takes requestShow()'s request: true once.
bool takeShowRequest();

// ---- Next

/// The text input just accepted with ImeAction::Next: the next text input submitted this frame takes the focus.
void focusNext();
/// A text input about to be submitted: true when it is the one focusNext() moves the focus to (it then calls
/// ImGui::SetKeyboardFocusHere()). Once per focusNext().
bool takeFocusNext();
/// The focus is on its way to the next text input (taken, not landed yet, a few frames at most): the platform keeps
/// the keyboard up meanwhile.
[[nodiscard]] bool hopping();

// ---- where the keyboard is

/// The platform's keyboard: its height over the window's bottom edge in window coordinates (0 when it is hidden or
/// floats), from the next beginFrame() on.
void setPlatformInset(float inset);
/// The platform shows its keyboard, or hid it.
void setPlatformShown(bool shown);
/// What setPlatformShown() was told last.
[[nodiscard]] bool platformShown();
/// The system hid the keyboard while text was being edited (Back, the keyboard's hide key): the next beginFrame()
/// stops the editing.
void hiddenBySystem();
/// A keyboard `dp` high (times dpiScale() at each frame), shown, in place of the platform's, until called with
/// nullopt: UI tests and previews.
void inject(std::optional<float> dp);
/// What inject() set, in dp; nullopt while the platform's keyboard applies.
[[nodiscard]] std::optional<float> injected();

/// Call right after ImGui::NewFrame(), before the safe area (applySafeArea): fixes this frame's inset(), stops the
/// text input being edited after hiddenBySystem(), and ends a focusNext() no text input took.
void beginFrame();
/// This frame's keyboard height over the window's bottom edge, in screen coordinates (ImGui's units); 0 while hidden.
[[nodiscard]] float inset();
/// The keyboard is up this frame (the platform's, or an injected one), whatever its inset (a floating one has none).
[[nodiscard]] bool visible();

/// Everything back to the start: no keyboard, no request, nothing injected (tests).
void reset();

} // namespace imlui::keyboard

module :private;

namespace imlui::keyboard {

namespace {

std::optional<Options> requestedOptions;
int requestedFrame = -1;
std::uint64_t requestedIn = 0; ///< the context's key
bool showRequested = false;

/// focusNext()'s progress: armed by the accepted field, taken by the next one, landed when a text input is active.
enum class Hop { None, Armed, Taken };
Hop hop = Hop::None;
int hopFrames = 0;
/// Frames a taken focus has to land in (ImGui's focus request lands on the next frame, the activation on the one
/// after).
constexpr int hopFrameLimit = 4;

float platformInset = 0.0f;
bool shownByPlatform = false;
bool systemHid = false;
std::optional<float> injectedDp;
float frameInset = 0.0f;
bool frameVisible = false;

int frameCount() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0; }

/// The ID of the text input being edited, 0 when none is.
ImGuiID activeTextInput() {
    if (!ImGui::GetCurrentContext()) return 0;
    const ImGuiID id = ImGui::GetActiveID();
    return ImGui::GetInputTextState(id) != nullptr ? id : 0;
}

} // namespace

void request(const Options& options) {
    requestedOptions = options;
    requestedFrame = frameCount();
    requestedIn = contextKey();
}

std::optional<Options> requested() {
    const int now = frameCount();
    if (requestedIn != contextKey() || (requestedFrame != now && requestedFrame != now - 1)) return std::nullopt;
    return requestedOptions;
}

void requestShow() { showRequested = true; }
bool takeShowRequest() { return std::exchange(showRequested, false); }

void focusNext() {
    hop = Hop::Armed;
    hopFrames = 0;
}

bool takeFocusNext() {
    if (hop != Hop::Armed) return false;
    hop = Hop::Taken;
    hopFrames = 0;
    return true;
}

bool hopping() { return hop == Hop::Taken; }

void setPlatformInset(float inset) { platformInset = std::max(0.0f, inset); }
void setPlatformShown(bool shown) { shownByPlatform = shown; }
bool platformShown() { return shownByPlatform; }
void hiddenBySystem() { systemHid = true; }
void inject(std::optional<float> dp) { injectedDp = dp ? std::optional{std::max(0.0f, *dp)} : std::nullopt; }
std::optional<float> injected() { return injectedDp; }

void beginFrame() {
    frameInset = injectedDp ? *injectedDp * dpiScale() : platformInset;
    frameVisible = injectedDp.has_value() || shownByPlatform || platformInset > 0.0f;
    // The keyboard went down under the user's hand: the field stops being edited (its text stays), as Back stops it
    // with a hardware keyboard (imlui.runtime.back_press).
    if (std::exchange(systemHid, false) && activeTextInput() != 0) ImGui::ClearActiveID();
    switch (hop) {
    case Hop::None: break;
    case Hop::Armed: hop = Hop::None; break; // no text input came after the accepted one: the keyboard may go
    case Hop::Taken:
        if (activeTextInput() != 0 || ++hopFrames > hopFrameLimit) hop = Hop::None;
        break;
    }
}

float inset() { return frameInset; }
bool visible() { return frameVisible; }

void reset() {
    requestedOptions.reset();
    requestedFrame = -1;
    requestedIn = 0;
    showRequested = false;
    hop = Hop::None;
    hopFrames = 0;
    platformInset = 0.0f;
    shownByPlatform = false;
    systemHid = false;
    injectedDp.reset();
    frameInset = 0.0f;
    frameVisible = false;
}

} // namespace imlui::keyboard
