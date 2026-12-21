// SDL's text input for the on-screen keyboard: the keyboard a field asks for, the keyboard's height, and what the
// system does with it. The platform side of imlui.input.keyboard.
//
// The ImGui backend starts SDL's text input (SDL_StartTextInput) when a text input becomes active and stops it when
// none is, from ImGui's IME callback (Platform_SetImeDataFn, at the end of a frame whose IME data changed). install()
// wraps that callback, so the text input starts with the properties the active field asked for
// (keyboard::requested(), mapped by textInputProperties(): SDL_StartTextInputWithProperties), before the backend's call
// finds it already on. While it is on, a field asking for another keyboard (a tap from an e-mail field to a number
// field) gets it at once (sync(), each frame): SDL updates its properties, and on Android the activity restarts the
// input with the new input type (androidRestartInputCommand), without hiding the keyboard. While the focus moves on
// with the Next key (keyboard::hopping()), the stop the backend would make between the two fields is held back, so the
// keyboard stays up.
//
// On Android, SDL's own input type (SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, computed here: SDL has no URL or
// phone types) and IME options, which SDL doesn't set (the action key: Done, Next, Search...), go to the activity:
// androidImeOptionsCommand (SDL_SendAndroidMessage, before the text input starts), which imlui's ImluiActivity hands to
// its text editor view (ImluiTextEdit). Its keyboard height comes from the activity too: ImluiActivity reports the
// IME's window inset (WindowInsets.Type.ime()) through the native method nativeKeyboardInset, which wakes the frame
// loop with an event of this module's (handleEvent()).
//
// The system hiding the keyboard (Back, which SDL's text editor turns into SDL_StopTextInput; the keyboard's own hide
// key) sends SDL_EVENT_SCREEN_KEYBOARD_HIDDEN while a field is still being edited: keyboard::hiddenBySystem(), and the
// field stops being edited. A hide this module's stop caused (nothing being edited) is told apart: it comes within a
// second of the stop; if a field became active meanwhile (SDL doesn't show the keyboard while it still thinks it
// shown), the keyboard is asked for again. So is a rotation's: Android reports the keyboard gone while the window
// turns, with SDL's text input still on. A hide with the text input on is settled a moment later (hideSettleMs): a
// resize or a turn of the window around it, or the keyboard back, keeps the field edited and asks for the keyboard
// again; else (the keyboard's hide key) the editing ends. A tap on a field already being edited asks for it too
// (keyboard::requestShow()), if it is hidden.
//
// An input method's composition (SDL_EVENT_TEXT_EDITING; the system draws none, as SdlWindow sets
// SDL_HINT_IME_IMPLEMENTED_UI to "composition", but the candidates stay the system's) goes to
// imlui.input.text_edit_state (handleTextInputEvent()), where the field being edited shows it; what the input method
// commits comes as text (SDL_EVENT_TEXT_INPUT, the ImGui backend's). The field dropping the composition (a click,
// Escape, the editing ending) cancels the input method's (syncTextInput(): SDL_ClearComposition), as SDL_StopTextInput
// does. Android's keyboards and a phone's browser send none: their text being composed comes as typed text (SDL's input
// connection, the page's field).
//
// In a browser the keyboard is imlui.platform.web_keyboard's: started and stopped with SDL's text input, which has none
// there. The page reports its height (imlui_web_keyboard_inset) and that it went, and the same follows as above.
//
// Main thread only, but nativeKeyboardInset (Android's UI thread).
module;

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_internal.h" // ImGuiContext::PlatformImeData

#if defined(__ANDROID__)
#include <jni.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

export module imlui.platform.text_input;

import std;

import imlui.input.keyboard;
import imlui.input.text_edit_state;
import imlui.log;
import imlui.platform.web_keyboard;

export namespace imlui::platform {

/// SDL's text input types (SDL_TextInputType), in its order.
enum class SdlTextInputType {
    Text,
    Name,
    Email,
    Username,
    PasswordHidden,
    PasswordVisible,
    Number,
    NumberPasswordHidden,
    NumberPasswordVisible,
};
/// SDL's capitalization (SDL_Capitalization), in its order.
enum class SdlCapitalization { None, Sentences, Words, Letters };

/// What SDL's text input starts with for a field's keyboard::Options.
struct TextInputProperties {
    SdlTextInputType type = SdlTextInputType::Text;             ///< SDL_PROP_TEXTINPUT_TYPE_NUMBER
    SdlCapitalization capitalization = SdlCapitalization::None; ///< SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER
    bool autocorrect = true;                                    ///< SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN
    bool multiline = false;                                     ///< SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN
    /// Android's EditorInfo.inputType (SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER): the class (text, number, phone),
    /// its variation and flags.
    int androidInputType = 0;
    /// Android's EditorInfo.imeOptions the activity adds to SDL's: the action, and flags.
    int androidImeOptions = 0;
    friend bool operator==(const TextInputProperties&, const TextInputProperties&) = default;
};

/// The text input properties for `options`, defaults resolved (see keyboard::Options). Pure.
[[nodiscard]] TextInputProperties textInputProperties(const keyboard::Options& options);

/// The activity's message for the IME options of the next text input (SDL_SendAndroidMessage): ImluiActivity's
/// COMMAND_IME_OPTIONS, the same number (the test android.constants checks).
inline constexpr std::uint32_t androidImeOptionsCommand = 0x8101;
/// The activity's message that restarts the text input with an input type (the IME options sent before it):
/// ImluiActivity's COMMAND_RESTART_INPUT.
inline constexpr std::uint32_t androidRestartInputCommand = 0x8102;

/// After the ImGui backend's init, for `window` (the app's main window): wraps the backend's IME callback, and reads
/// the keyboard's height the activity reported so far.
void installTextInput(SDL_Window* window);
/// Before the ImGui backend's shutdown: lets go of the window.
void uninstallTextInput();
/// Call before the ImGui backend handles `event`: a key after text the page's field got comes after that text (Enter
/// takes it). Only in a browser.
void beforeKeyEvent(const SDL_Event& event);
/// An event from the queue: the keyboard shown or hidden, its height changed, an input method's composition. True for
/// those (the loop renders a frame).
bool handleTextInputEvent(const SDL_Event& event);
/// Before each frame (before the backend's NewFrame): a composition the field dropped is canceled, a field that asks
/// for another keyboard gets it, a stop held back for Next goes once the focus landed elsewhere (or nowhere), a
/// keyboard asked for again shows.
void syncTextInput();

} // namespace imlui::platform

module :private;

#if defined(__ANDROID__)
extern "C" JNIEXPORT void JNICALL Java_org_imlui_ImluiActivity_nativeKeyboardInset(JNIEnv* env, jclass cls, jint inset);
#endif

namespace imlui::platform {

namespace {

// Android's InputType and EditorInfo constants (android.text.InputType, android.view.inputmethod.EditorInfo).
namespace android {
constexpr int classText = 0x1, classNumber = 0x2, classPhone = 0x3;
constexpr int textVariationUri = 0x10, textVariationEmail = 0x20, textVariationPassword = 0x80,
              textVariationVisiblePassword = 0x90;
constexpr int textCapCharacters = 0x1000, textCapWords = 0x2000, textCapSentences = 0x4000;
constexpr int textAutoCorrect = 0x8000, textMultiLine = 0x20000, textNoSuggestions = 0x80000;
constexpr int numberSigned = 0x1000, numberDecimal = 0x2000, numberVariationPassword = 0x10;
constexpr int actionGo = 2, actionSearch = 3, actionSend = 4, actionNext = 5, actionDone = 6;
constexpr int flagNoPersonalizedLearning = 0x1000000, flagNoEnterAction = 0x40000000;
} // namespace android

static_assert(static_cast<int>(SdlTextInputType::Text) == SDL_TEXTINPUT_TYPE_TEXT);
static_assert(static_cast<int>(SdlTextInputType::Name) == SDL_TEXTINPUT_TYPE_TEXT_NAME);
static_assert(static_cast<int>(SdlTextInputType::Email) == SDL_TEXTINPUT_TYPE_TEXT_EMAIL);
static_assert(static_cast<int>(SdlTextInputType::Username) == SDL_TEXTINPUT_TYPE_TEXT_USERNAME);
static_assert(static_cast<int>(SdlTextInputType::PasswordHidden) == SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN);
static_assert(static_cast<int>(SdlTextInputType::PasswordVisible) == SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_VISIBLE);
static_assert(static_cast<int>(SdlTextInputType::Number) == SDL_TEXTINPUT_TYPE_NUMBER);
static_assert(static_cast<int>(SdlTextInputType::NumberPasswordHidden) == SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_HIDDEN);
static_assert(static_cast<int>(SdlTextInputType::NumberPasswordVisible) == SDL_TEXTINPUT_TYPE_NUMBER_PASSWORD_VISIBLE);
static_assert(static_cast<int>(SdlCapitalization::None) == SDL_CAPITALIZE_NONE);
static_assert(static_cast<int>(SdlCapitalization::Sentences) == SDL_CAPITALIZE_SENTENCES);
static_assert(static_cast<int>(SdlCapitalization::Words) == SDL_CAPITALIZE_WORDS);
static_assert(static_cast<int>(SdlCapitalization::Letters) == SDL_CAPITALIZE_LETTERS);

using keyboard::InputType;

SDL_Window* imeWindow = nullptr;
using SetImeDataFn = void (*)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*);
SetImeDataFn backendSetImeData = nullptr;
/// The last IME data passed on wanted text input.
bool wanted = false;
/// The options the running text input was started (or last changed) with.
std::optional<keyboard::Options> applied;
/// A stop held back while the focus moves on with Next: the viewport and the data, passed on once it landed elsewhere.
std::optional<std::pair<ImGuiViewport*, ImGuiPlatformImeData>> withheld;
/// When this module's stop hid the keyboard (SDL_GetTicks), 0 for none: the hidden event that follows is its own.
std::uint64_t ownHideAt = 0;
constexpr std::uint64_t ownHideMs = 1000;
/// The keyboard is to be asked for again (a field became active while SDL still thought it shown).
bool reshow = false;
/// A hide with SDL's text input still on, not settled yet (SDL_GetTicks), 0 for none; and the last resize or turn of
/// the window, which makes such a hide a rotation's.
std::uint64_t pendingHideAt = 0;
std::uint64_t resizedAt = 0;
constexpr std::uint64_t hideSettleMs = 400;
constexpr std::uint64_t resizeNearMs = 1000;

#if defined(__EMSCRIPTEN__)
/// When the keyboard was last asked for (SDL_GetTicks). A browser reports its changes late: that it went, just after
/// that, is about the field before.
std::uint64_t askedAt = 0;
constexpr std::uint64_t staleHideMs = 1500;
#endif

/// The keyboard's height the activity reported (window coordinates), -1 before any; and the event it wakes the loop
/// with (0 while there is no window). insetMutex is held from reading the type until the push returns, and by
/// uninstallTextInput() while it clears it, as Window's wake event does.
std::atomic<int> reportedInset{-1};
std::atomic<std::uint32_t> insetEventType{0};
std::atomic<bool> insetEventPending{false};
std::mutex insetMutex;

/// What the active text input asked for; one that asked nothing (an editor or ImGui input used as it is) gets plain
/// text, multi-line or password as it is.
keyboard::Options currentOptions() {
    if (const std::optional<keyboard::Options> asked = keyboard::requested()) return *asked;
    keyboard::Options o;
    o.multiline = text_edit::multiline();
    o.password = text_edit::password();
    return o;
}

/// Starts (or updates) SDL's text input on `window` with `options`: on Android the IME options first, for the editor
/// view the keyboard connects to.
void startTextInput(SDL_Window* window, const keyboard::Options& options) {
    const TextInputProperties p = textInputProperties(options);
#if defined(__ANDROID__)
    SDL_SendAndroidMessage(androidImeOptionsCommand, p.androidImeOptions);
#endif
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, static_cast<Sint64>(p.type));
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, static_cast<Sint64>(p.capitalization));
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, p.autocorrect);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, p.multiline);
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, p.androidInputType);
    if (!SDL_StartTextInputWithProperties(window, props))
        log::warn("SDL_StartTextInputWithProperties: {}", SDL_GetError());
    SDL_DestroyProperties(props);
#if defined(__EMSCRIPTEN__)
    showWebKeyboard(options);
    askedAt = SDL_GetTicks();
#endif
    applied = options;
}

/// The running text input takes `options`: SDL's properties, and on Android the input restarted with the new type
/// (SDL only applies it when it shows the keyboard).
void changeTextInput(SDL_Window* window, const keyboard::Options& options) {
    startTextInput(window, options);
#if defined(__ANDROID__)
    SDL_SendAndroidMessage(androidRestartInputCommand, textInputProperties(options).androidInputType);
#endif
}

/// The text input area at the caret, as the backend sets it (before the text input starts: SDL's Android editor view
/// takes its place when it shows).
void setInputArea(SDL_Window* window, const ImGuiViewport* viewport, const ImGuiPlatformImeData& data) {
    if (!data.WantVisible) return;
    const ImVec2 origin = viewport ? viewport->Pos : ImVec2{0.0f, 0.0f};
    const SDL_Rect r{static_cast<int>(data.InputPos.x - origin.x), static_cast<int>(data.InputPos.y - origin.y), 1,
                     static_cast<int>(data.InputLineHeight)};
    SDL_SetTextInputArea(window, &r, 0);
}

void forward(ImGuiContext* ctx, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
    SDL_Window* window = SDL_GetKeyboardFocus();
    const bool want = data->WantVisible || data->WantTextInput;
    if (window != nullptr && window == imeWindow) {
        if (want) {
            const keyboard::Options options = currentOptions();
            if (!SDL_TextInputActive(window)) {
                setInputArea(window, viewport, *data);
                startTextInput(window, options);
                ownHideAt = 0;
            } else if (options != applied) {
                changeTextInput(window, options);
            }
        } else if (wanted && SDL_TextInputActive(window) && SDL_ScreenKeyboardShown(window)) {
            ownHideAt = std::max<std::uint64_t>(SDL_GetTicks(), 1);
        }
#if defined(__EMSCRIPTEN__)
        if (!want) hideWebKeyboard();
#endif
    }
    wanted = want;
    if (backendSetImeData) backendSetImeData(ctx, viewport, data);
    // The backend only stops what it started itself, not what ran before a lost renderer started again.
    if (!want && imeWindow && SDL_TextInputActive(imeWindow)) SDL_StopTextInput(imeWindow);
}

/// ImGui's IME callback: the backend's, after the text input started with the field's properties.
void setImeData(ImGuiContext* ctx, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
    const bool want = data->WantVisible || data->WantTextInput;
    if (!want && wanted && keyboard::hopping()) {
        // Next moves the focus on: the keyboard stays up until the next field is active (or the move gave up).
        withheld.emplace(viewport, *data);
        return;
    }
    withheld.reset();
    forward(ctx, viewport, data);
}

[[maybe_unused]] void reportInset(int inset) { // called by Android and by the page, below
    reportedInset = inset;
    if (insetEventPending.exchange(true)) return; // one event wakes the loop for a burst (an animation)
    const std::scoped_lock lock{insetMutex};
    const std::uint32_t type = insetEventType;
    if (type == 0) {
        insetEventPending = false;
        return;
    }
    SDL_Event event{};
    event.type = type;
    if (!SDL_PushEvent(&event)) insetEventPending = false;
}

#if defined(__EMSCRIPTEN__)
/// The user changed the page's field since the last syncTextInput().
bool pageTyped = false;

/// What SDL sends where it has a keyboard.
void pushKeyboardEvent(bool shown) {
    SDL_Event event{};
    event.type = shown ? SDL_EVENT_SCREEN_KEYBOARD_SHOWN : SDL_EVENT_SCREEN_KEYBOARD_HIDDEN;
    SDL_PushEvent(&event);
}
#endif

/// Whether the system has a keyboard that is asked for again, and isn't up.
bool canShowKeyboard() {
#if defined(__EMSCRIPTEN__)
    return !keyboard::platformShown();
#else
    return SDL_HasScreenKeyboardSupport() && !SDL_ScreenKeyboardShown(imeWindow);
#endif
}

/// Wakes the frame loop in `ms` (an SDL timer pushing the inset event), so a pending hide settles while nothing else
/// happens.
void wakeIn(std::uint64_t ms) {
    SDL_AddTimer(static_cast<Uint32>(ms),
                 [](void*, SDL_TimerID, Uint32) -> Uint32 {
                     const std::scoped_lock lock{insetMutex};
                     if (const std::uint32_t type = insetEventType; type != 0) {
                         SDL_Event event{};
                         event.type = type;
                         SDL_PushEvent(&event);
                     }
                     return 0;
                 },
                 nullptr);
}

} // namespace

TextInputProperties textInputProperties(const keyboard::Options& o) {
    TextInputProperties p;
    const bool number = o.type == InputType::Number || o.type == InputType::Decimal;
    const bool digits = number || o.type == InputType::Phone; // SDL has no phone keyboard: its number pad
    const bool plain = o.type == InputType::Text && !o.password;
    const keyboard::Capitalize capitalize =
        o.capitalize.value_or(plain ? keyboard::Capitalize::Sentences : keyboard::Capitalize::None);
    p.autocorrect = o.autocorrect.value_or(plain);
    p.multiline = o.multiline;
    switch (capitalize) {
    case keyboard::Capitalize::None: p.capitalization = SdlCapitalization::None; break;
    case keyboard::Capitalize::Sentences: p.capitalization = SdlCapitalization::Sentences; break;
    case keyboard::Capitalize::Words: p.capitalization = SdlCapitalization::Words; break;
    case keyboard::Capitalize::Characters: p.capitalization = SdlCapitalization::Letters; break;
    }
    if (o.password)
        p.type = digits ? (o.passwordVisible ? SdlTextInputType::NumberPasswordVisible
                                             : SdlTextInputType::NumberPasswordHidden)
                        : (o.passwordVisible ? SdlTextInputType::PasswordVisible : SdlTextInputType::PasswordHidden);
    else if (digits)
        p.type = SdlTextInputType::Number;
    else if (o.type == InputType::Email)
        p.type = SdlTextInputType::Email;
    else
        p.type = SdlTextInputType::Text;

    if (o.type == InputType::Phone && !o.password) {
        p.androidInputType = android::classPhone;
    } else if (digits) {
        p.androidInputType = android::classNumber;
        if (o.type == InputType::Decimal) p.androidInputType |= android::numberDecimal | android::numberSigned;
        if (o.signedNumber) p.androidInputType |= android::numberSigned;
        if (o.password && !o.passwordVisible) p.androidInputType |= android::numberVariationPassword;
    } else {
        p.androidInputType = android::classText;
        if (o.password)
            p.androidInputType |=
                o.passwordVisible ? android::textVariationVisiblePassword : android::textVariationPassword;
        else if (o.type == InputType::Email)
            p.androidInputType |= android::textVariationEmail;
        else if (o.type == InputType::Url)
            p.androidInputType |= android::textVariationUri;
        switch (capitalize) {
        case keyboard::Capitalize::None: break;
        case keyboard::Capitalize::Sentences: p.androidInputType |= android::textCapSentences; break;
        case keyboard::Capitalize::Words: p.androidInputType |= android::textCapWords; break;
        case keyboard::Capitalize::Characters: p.androidInputType |= android::textCapCharacters; break;
        }
        p.androidInputType |= p.autocorrect ? android::textAutoCorrect : android::textNoSuggestions;
        if (o.multiline) p.androidInputType |= android::textMultiLine;
    }

    if (o.multiline) {
        p.androidImeOptions = android::flagNoEnterAction; // Enter types a new line
    } else if (o.action) {
        switch (*o.action) {
        case keyboard::ImeAction::Done: p.androidImeOptions = android::actionDone; break;
        case keyboard::ImeAction::Next: p.androidImeOptions = android::actionNext; break;
        case keyboard::ImeAction::Search: p.androidImeOptions = android::actionSearch; break;
        case keyboard::ImeAction::Go: p.androidImeOptions = android::actionGo; break;
        case keyboard::ImeAction::Send: p.androidImeOptions = android::actionSend; break;
        }
    }
    if (o.password) p.androidImeOptions |= android::flagNoPersonalizedLearning;
    return p;
}

void installTextInput(SDL_Window* window) {
    imeWindow = window;
    ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    if (io.Platform_SetImeDataFn != &setImeData) {
        backendSetImeData = io.Platform_SetImeDataFn;
        io.Platform_SetImeDataFn = &setImeData;
    }
    // ImGui only tells of changes, and this backend may be another one than it told (a lost renderer started again with
    // a field being edited): data no frame leaves, so the next one's is a change, with a field and without. The caret's
    // place stays, as imlui.runtime.keyboard_reveal reads it.
    ImGuiPlatformImeData& told = ImGui::GetCurrentContext()->PlatformImeData;
    told.WantTextInput = true;
    told.ViewportId = ~ImGuiID{0};
    wanted = SDL_TextInputActive(window);
    applied.reset();
    withheld.reset();
    ownHideAt = 0;
    reshow = false;
    pendingHideAt = 0;
    resizedAt = 0;
    keyboard::setPlatformShown(SDL_ScreenKeyboardShown(window));
    keyboard::setPlatformInset(static_cast<float>(std::max(0, reportedInset.load())));
    const std::scoped_lock lock{insetMutex};
    insetEventType = SDL_RegisterEvents(1);
    insetEventPending = false;
#if defined(__EMSCRIPTEN__)
    listenWebKeyboard();
#endif
}

void uninstallTextInput() {
    {
        const std::scoped_lock lock{insetMutex};
        insetEventType = 0;
        insetEventPending = false;
    }
    if (ImGui::GetCurrentContext()) {
        ImGuiPlatformIO& io = ImGui::GetPlatformIO();
        if (io.Platform_SetImeDataFn == &setImeData) io.Platform_SetImeDataFn = backendSetImeData;
    }
    backendSetImeData = nullptr;
    imeWindow = nullptr;
#if defined(__EMSCRIPTEN__)
    hideWebKeyboard();
#endif
    wanted = false;
    applied.reset();
    withheld.reset();
    keyboard::setPlatformShown(false);
    keyboard::setPlatformInset(0.0f);
}

void beforeKeyEvent([[maybe_unused]] const SDL_Event& event) {
#if defined(__EMSCRIPTEN__)
    if (event.type == SDL_EVENT_KEY_DOWN && pageTyped) syncWebKeyboard(std::exchange(pageTyped, false));
#endif
}

bool handleTextInputEvent(const SDL_Event& event) {
    const std::uint32_t insetType = insetEventType;
    if (insetType != 0 && event.type == insetType) {
        insetEventPending = false;
        keyboard::setPlatformInset(static_cast<float>(std::max(0, reportedInset.load())));
        return true;
    }
    switch (event.type) {
    case SDL_EVENT_TEXT_EDITING:
        // Its start and length are characters (code points; Windows counts UTF-16 units, the same but past U+FFFF).
        text_edit::setComposition(event.edit.text ? event.edit.text : "", event.edit.start, event.edit.length);
        return true;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_DISPLAY_ORIENTATION: resizedAt = std::max<std::uint64_t>(SDL_GetTicks(), 1); return false;
    case SDL_EVENT_SCREEN_KEYBOARD_SHOWN:
        keyboard::setPlatformShown(true);
        pendingHideAt = 0; // back before the hide settled: nothing to do
        return true;
    case SDL_EVENT_SCREEN_KEYBOARD_HIDDEN: {
        keyboard::setPlatformShown(false);
        const std::uint64_t now = std::max<std::uint64_t>(SDL_GetTicks(), 1);
#if defined(__EMSCRIPTEN__)
        if (now - askedAt < staleHideMs) return true;
#endif
        if (ownHideAt != 0 && now - ownHideAt < ownHideMs) {
            // This module's stop hid it. A field active since then started its text input while SDL still thought the
            // keyboard shown, which doesn't show it: asked for again.
            ownHideAt = 0;
            reshow = wanted;
        } else if (wanted && imeWindow && SDL_TextInputActive(imeWindow)) {
            // The keyboard's hide key, or a rotation: settled in syncTextInput().
            pendingHideAt = now;
            wakeIn(hideSettleMs);
        } else if (wanted) {
            keyboard::hiddenBySystem(); // Back: SDL's editor stopped the text input
        }
        return true;
    }
    default: return false;
    }
}

void syncTextInput() {
    if (!imeWindow || !ImGui::GetCurrentContext()) return;
    if (text_edit::takeCompositionCancel() && SDL_TextInputActive(imeWindow)) SDL_ClearComposition(imeWindow);
    if (withheld && !keyboard::hopping()) {
        auto [viewport, data] = *std::exchange(withheld, std::nullopt);
        forward(ImGui::GetCurrentContext(), viewport, &data);
    }
    if (!wanted || SDL_GetKeyboardFocus() != imeWindow) {
        keyboard::takeShowRequest();
        reshow = false;
        pendingHideAt = 0;
        return;
    }
    if (pendingHideAt != 0) {
        const std::uint64_t now = SDL_GetTicks();
        const bool turned = resizedAt != 0 && resizedAt + resizeNearMs >= pendingHideAt && resizedAt <= now;
        if (turned) {
            pendingHideAt = 0;
            reshow = true; // the window turned: the field is still edited, and wants its keyboard back
        } else if (now - pendingHideAt >= hideSettleMs) {
            pendingHideAt = 0;
            keyboard::hiddenBySystem(); // the keyboard's own hide key
            return;
        }
    }
    if (SDL_TextInputActive(imeWindow)) {
        if (const keyboard::Options options = currentOptions(); options != applied) changeTextInput(imeWindow, options);
    }
    const bool tapped = keyboard::takeShowRequest();
    const bool show = std::exchange(reshow, false) || tapped;
    if (show && canShowKeyboard()) startTextInput(imeWindow, applied.value_or(currentOptions()));
#if defined(__EMSCRIPTEN__)
    syncWebKeyboard(std::exchange(pageTyped, false));
#endif
}

} // namespace imlui::platform

#if defined(__ANDROID__)
// ImluiActivity's report of the keyboard's height over the window's bottom edge (pixels: SDL's window coordinates on
// Android), on its UI thread.
extern "C" JNIEXPORT void JNICALL Java_org_imlui_ImluiActivity_nativeKeyboardInset(JNIEnv*, jclass, jint inset) {
    imlui::platform::reportInset(static_cast<int>(inset));
}
#endif

#if defined(__EMSCRIPTEN__)
// Called by web/imlui.lib.js: the user changed its field's text or selection.
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_keyboard_changed() {
    imlui::platform::pageTyped = true;
    imlui::platform::reportInset(imlui::platform::reportedInset); // a frame for it
}

// The keyboard's height over the page's bottom edge (window coordinates).
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_keyboard_inset(int inset) {
    // Less is a bar over it, with a hardware keyboard.
    constexpr int keyboard = 100;
    const int before = imlui::platform::reportedInset;
    imlui::platform::reportInset(inset);
    if ((before >= keyboard) != (inset >= keyboard)) imlui::platform::pushKeyboardEvent(inset >= keyboard);
}

// The field lost the focus, though a text input is edited (a phone's Done key).
extern "C" EMSCRIPTEN_KEEPALIVE void imlui_web_keyboard_hidden() { imlui::platform::pushKeyboardEvent(false); }
#endif
