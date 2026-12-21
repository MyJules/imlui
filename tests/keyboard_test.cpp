// The on-screen keyboard (imlui.input.keyboard, imlui.runtime.keyboard_reveal, imlui.platform.text_input), without a
// device: a keyboard injected in dp (native.injectKeyboard) ends the main viewport's work rect above it, the field
// being edited is scrolled into view above it, the system hiding it stops the editing, a field's props pick the
// keyboard (textInputProperties: SDL's properties and Android's input type and IME options), and the Next action moves
// the focus on to the next field. A desktop (no keyboard) is left as it was.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.input.keyboard;
import imlui.input.text_edit_state;
import imlui.lua.errors;
import imlui.platform.text_input;
import imlui.runtime.safe_area;
import imlui.testing.headless_frame;

using namespace imlui;
using keyboard::ImeAction;
using keyboard::InputType;
using platform::SdlCapitalization;
using platform::SdlTextInputType;
using platform::textInputProperties;

namespace {

constexpr float displayW = 400.0f, displayH = 800.0f;

/// Android's constants (android.text.InputType, EditorInfo), as the tests expect them.
namespace android {
constexpr int classText = 0x1, classNumber = 0x2, classPhone = 0x3;
constexpr int variationUri = 0x10, variationEmail = 0x20, variationPassword = 0x80, variationVisiblePassword = 0x90;
constexpr int capCharacters = 0x1000, capWords = 0x2000, capSentences = 0x4000;
constexpr int autoCorrect = 0x8000, multiLine = 0x20000, noSuggestions = 0x80000;
constexpr int numberSigned = 0x1000, numberDecimal = 0x2000, numberPassword = 0x10;
constexpr int actionGo = 2, actionSearch = 3, actionSend = 4, actionNext = 5, actionDone = 6;
constexpr int noPersonalizedLearning = 0x1000000, noEnterAction = 0x40000000;
} // namespace android

class KeyboardTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        keyboard::reset();
    }
    void TearDown() override {
        keyboard::reset();
        injectSafeArea(std::nullopt);
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    void run(const std::string& code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    double number(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = " + expr), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        const double v = lua::tonumber(state, -1);
        lua::pop(state);
        return v;
    }
    std::string string(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = tostring(" + expr + ")"), "") << expr;
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        std::string v{lua::tostring(state, -1)};
        lua::pop(state);
        return v;
    }
    /// A tap in the middle of `element`'s rect (dp: the DPI scale is 1).
    void tap(const std::string& element) {
        const float x =
            static_cast<float>(number("ui.rectOf(" + element + ").x + ui.rectOf(" + element + ").width * 0.5"));
        const float y =
            static_cast<float>(number("ui.rectOf(" + element + ").y + ui.rectOf(" + element + ").height * 0.5"));
        m_h.click("root", x, y, 2);
    }
    void enter() {
        run(R"(ui.native.injectKey("Enter", true); ui.native.injectKey("Enter", false))");
        frames(4);
    }
    /// A text input is being edited.
    [[nodiscard]] static bool editing() { return imlui::text_edit::editing(ImGui::GetActiveID()); }
    /// The bottom of `element`'s rect, in dp from the window's top.
    double bottomOf(const std::string& element) {
        return number("ui.rectOf(" + element + ").y + ui.rectOf(" + element + ").height");
    }

    imlui::testing::HeadlessFrame m_h{imlui::testing::HeadlessFrame::Options{
        .width = displayW,
        .height = displayH,
        .builtins = true,
        .rootWindow = false,
    }};
};

/// A form taller than the window in a ScrollView that fills it: fields `f1` to `f12`, 56dp each and 8dp apart.
constexpr std::string_view form = R"(
    fields = {}
    for i = 1, 12 do
        fields[i] = TextField { label = "Field " .. i }
        _G["f" .. i] = fields[i]
    end
    view = ScrollView { height = "fill", spacing = 8, table.unpack(fields) }
    root = ApplicationWindow { padding = 0, scrollable = false, view })";

} // namespace

// ---- the properties a field's options map to

TEST(TextInputProperties, PlainTextCapitalizesSentencesAndCorrects) {
    const auto p = textInputProperties({});
    EXPECT_EQ(p.type, SdlTextInputType::Text);
    EXPECT_EQ(p.capitalization, SdlCapitalization::Sentences);
    EXPECT_TRUE(p.autocorrect);
    EXPECT_FALSE(p.multiline); // SDL's own default is multi-line: a single-line field says it isn't
    EXPECT_EQ(p.androidInputType, android::classText | android::capSentences | android::autoCorrect);
    EXPECT_EQ(p.androidImeOptions, 0); // the keyboard's own action key
}

TEST(TextInputProperties, EachTypePicksItsKeyboard) {
    const auto email = textInputProperties({.type = InputType::Email});
    EXPECT_EQ(email.type, SdlTextInputType::Email);
    EXPECT_EQ(email.capitalization, SdlCapitalization::None);
    EXPECT_FALSE(email.autocorrect);
    EXPECT_EQ(email.androidInputType, android::classText | android::variationEmail | android::noSuggestions);

    const auto url = textInputProperties({.type = InputType::Url});
    EXPECT_EQ(url.type, SdlTextInputType::Text); // SDL has no URL type: Android's input type has it
    EXPECT_EQ(url.androidInputType, android::classText | android::variationUri | android::noSuggestions);

    const auto number = textInputProperties({.type = InputType::Number});
    EXPECT_EQ(number.type, SdlTextInputType::Number);
    EXPECT_EQ(number.androidInputType, android::classNumber);

    const auto decimal = textInputProperties({.type = InputType::Decimal});
    EXPECT_EQ(decimal.type, SdlTextInputType::Number);
    EXPECT_EQ(decimal.androidInputType, android::classNumber | android::numberDecimal | android::numberSigned);

    const auto negative = textInputProperties({.type = InputType::Number, .signedNumber = true});
    EXPECT_EQ(negative.androidInputType, android::classNumber | android::numberSigned);

    const auto phone = textInputProperties({.type = InputType::Phone});
    EXPECT_EQ(phone.type, SdlTextInputType::Number); // SDL has no phone type: its number pad
    EXPECT_EQ(phone.androidInputType, android::classPhone);
}

TEST(TextInputProperties, PasswordsAreHiddenOrVisibleAndNotLearned) {
    const auto hidden = textInputProperties({.password = true});
    EXPECT_EQ(hidden.type, SdlTextInputType::PasswordHidden);
    EXPECT_EQ(hidden.capitalization, SdlCapitalization::None);
    EXPECT_FALSE(hidden.autocorrect);
    EXPECT_EQ(hidden.androidInputType, android::classText | android::variationPassword | android::noSuggestions);
    EXPECT_EQ(hidden.androidImeOptions, android::noPersonalizedLearning);

    const auto visible = textInputProperties({.password = true, .passwordVisible = true});
    EXPECT_EQ(visible.type, SdlTextInputType::PasswordVisible);
    EXPECT_EQ(visible.androidInputType,
              android::classText | android::variationVisiblePassword | android::noSuggestions);

    const auto pin = textInputProperties({.type = InputType::Number, .password = true});
    EXPECT_EQ(pin.type, SdlTextInputType::NumberPasswordHidden);
    EXPECT_EQ(pin.androidInputType, android::classNumber | android::numberPassword);
    const auto shownPin = textInputProperties({.type = InputType::Number, .password = true, .passwordVisible = true});
    EXPECT_EQ(shownPin.type, SdlTextInputType::NumberPasswordVisible);
    EXPECT_EQ(shownPin.androidInputType, android::classNumber);
}

TEST(TextInputProperties, CapitalizationAndAutocorrectOverrideTheDefaults) {
    const auto name = textInputProperties({.capitalize = keyboard::Capitalize::Words, .autocorrect = false});
    EXPECT_EQ(name.capitalization, SdlCapitalization::Words);
    EXPECT_FALSE(name.autocorrect);
    EXPECT_EQ(name.androidInputType, android::classText | android::capWords | android::noSuggestions);

    const auto code = textInputProperties({.capitalize = keyboard::Capitalize::Characters});
    EXPECT_EQ(code.capitalization, SdlCapitalization::Letters);
    EXPECT_EQ(code.androidInputType, android::classText | android::capCharacters | android::autoCorrect);

    const auto email = textInputProperties({.type = InputType::Email, .autocorrect = true});
    EXPECT_TRUE(email.autocorrect);
    EXPECT_EQ(email.androidInputType, android::classText | android::variationEmail | android::autoCorrect);

    const auto none = textInputProperties({.capitalize = keyboard::Capitalize::None});
    EXPECT_EQ(none.capitalization, SdlCapitalization::None);
    EXPECT_EQ(none.androidInputType, android::classText | android::autoCorrect);
}

TEST(TextInputProperties, ActionKeysAndMultiline) {
    const std::pair<ImeAction, int> actions[] = {{ImeAction::Done, android::actionDone},
                                                 {ImeAction::Next, android::actionNext},
                                                 {ImeAction::Search, android::actionSearch},
                                                 {ImeAction::Go, android::actionGo},
                                                 {ImeAction::Send, android::actionSend}};
    for (const auto& [action, code] : actions)
        EXPECT_EQ(textInputProperties({.action = action}).androidImeOptions, code);
    // Enter types a new line in a multi-line field: no action key, whatever was asked.
    const auto area = textInputProperties({.multiline = true, .action = ImeAction::Done});
    EXPECT_TRUE(area.multiline);
    EXPECT_EQ(area.androidImeOptions, android::noEnterAction);
    EXPECT_EQ(area.androidInputType,
              android::classText | android::capSentences | android::autoCorrect | android::multiLine);
}

// ---- the field asks for its keyboard

TEST_F(KeyboardTest, TheFieldBeingEditedAsksForItsKeyboard) {
    run(R"(
        email = TextField { label = "E-mail", inputType = "email", imeAction = "next", capitalize = "none" }
        pin = TextField { label = "PIN", inputType = "number", password = true, autocorrect = false }
        area = TextArea { label = "Notes" }
        spin = SpinBox { label = "Amount", decimals = 2 }
        root = ApplicationWindow { padding = 16, email, pin, area, spin })");
    frames(2);
    EXPECT_FALSE(keyboard::requested().has_value()); // nothing edited yet
    EXPECT_EQ(string("email.inputType"), "email");
    EXPECT_EQ(string("email.imeAction"), "next");
    EXPECT_EQ(string("pin.capitalize"), "nil");

    tap("email");
    ASSERT_TRUE(editing());
    auto asked = keyboard::requested();
    ASSERT_TRUE(asked.has_value());
    EXPECT_EQ(asked->type, InputType::Email);
    EXPECT_EQ(asked->action, ImeAction::Next);
    EXPECT_EQ(asked->capitalize, keyboard::Capitalize::None);
    EXPECT_FALSE(asked->password);
    EXPECT_EQ(textInputProperties(*asked).androidImeOptions, android::actionNext);

    tap("pin");
    asked = keyboard::requested();
    ASSERT_TRUE(asked.has_value());
    EXPECT_EQ(asked->type, InputType::Number);
    EXPECT_TRUE(asked->password);
    EXPECT_FALSE(asked->passwordVisible);
    EXPECT_EQ(asked->autocorrect, std::optional{false});
    EXPECT_EQ(textInputProperties(*asked).type, SdlTextInputType::NumberPasswordHidden);

    tap("area");
    asked = keyboard::requested();
    ASSERT_TRUE(asked.has_value());
    EXPECT_TRUE(asked->multiline);

    tap("spin");
    asked = keyboard::requested();
    ASSERT_TRUE(asked.has_value());
    EXPECT_EQ(asked->type, InputType::Decimal);
    EXPECT_TRUE(asked->signedNumber);
}

TEST_F(KeyboardTest, NextMovesTheFocusToTheNextField) {
    run(R"(
        accepted = {}
        a = TextField { label = "A", imeAction = "next", onAccepted = function(self, t) accepted[#accepted + 1] = "a" end }
        skipped = TextField { label = "Read only", readOnly = true }
        b = TextField { label = "B", imeAction = "done", onAccepted = function(self, t) accepted[#accepted + 1] = "b" end }
        root = ApplicationWindow { padding = 16, a, skipped, b }
        native.injectKeyboard(300))");
    frames(2);
    tap("a");
    ASSERT_TRUE(editing());
    run(R"(ui.native.injectText("one"))");
    frames(2);
    enter();
    EXPECT_EQ(string("a.text"), "one");
    EXPECT_EQ(string("accepted[1]"), "a");
    // The read-only field is passed over: B takes the focus, and the typing.
    ASSERT_TRUE(editing());
    EXPECT_FALSE(keyboard::hopping());                          // landed
    EXPECT_FALSE(ImGui::GetCurrentContext()->NavCursorVisible); // no navigation frame from the action key's Enter
    run(R"(ui.native.injectText("two"))");
    frames(2);
    EXPECT_EQ(string("b.text"), "two");
    EXPECT_EQ(string("skipped.text or ''"), "");
    // Done: the editing ends.
    enter();
    EXPECT_EQ(string("accepted[2]"), "b");
    EXPECT_FALSE(editing());
}

TEST_F(KeyboardTest, NextOnTheLastFieldEndsTheEditing) {
    run(R"(
        a = TextField { label = "A", imeAction = "next" }
        root = ApplicationWindow { padding = 16, a })");
    frames(2);
    tap("a");
    ASSERT_TRUE(editing());
    enter();
    EXPECT_FALSE(editing());
    EXPECT_FALSE(keyboard::hopping());
}

// ---- where the keyboard is

TEST_F(KeyboardTest, AnInjectedKeyboardEndsTheWorkRectAboveIt) {
    run(std::string{form});
    run("native.injectSafeArea(40, 0, 24, 0)");
    frames(2);
    EXPECT_EQ(number("ui.keyboardInset()"), 0.0);
    EXPECT_EQ(ImGui::GetMainViewport()->WorkSize.y, displayH - 40.0f - 24.0f);

    run("native.injectKeyboard(300)");
    frames(2);
    EXPECT_TRUE(keyboard::visible());
    EXPECT_EQ(number("ui.keyboardInset()"), 300.0);
    // The keyboard reaches from the window's bottom edge, over the gesture bar's inset: the larger one counts.
    EXPECT_EQ(ImGui::GetMainViewport()->WorkSize.y, displayH - 40.0f - 300.0f);
    EXPECT_EQ(number("ui.safeArea().bottom"), 24.0); // the bars' insets, without the keyboard
    EXPECT_EQ(number("ui.rectOf(view).y + ui.rectOf(view).height"), displayH - 300.0f);

    // A keyboard lower than the bars' inset changes nothing.
    run("native.injectKeyboard(10)");
    frames(2);
    EXPECT_EQ(ImGui::GetMainViewport()->WorkSize.y, displayH - 40.0f - 24.0f);

    run("native.injectKeyboard(nil)");
    frames(2);
    EXPECT_FALSE(keyboard::visible());
    EXPECT_EQ(number("ui.keyboardInset()"), 0.0);
    EXPECT_EQ(ImGui::GetMainViewport()->WorkSize.y, displayH - 40.0f - 24.0f);
}

TEST_F(KeyboardTest, TheFieldBeingEditedScrollsIntoViewAboveTheKeyboard) {
    run(std::string{form});
    frames(3);
    // f10 is on screen (from 576 to 632 dp), where the keyboard will come up.
    ASSERT_LT(bottomOf("f10"), displayH);
    tap("f10");
    ASSERT_TRUE(editing());
    EXPECT_EQ(number("view.contentY"), 0.0); // no keyboard: nothing scrolls

    constexpr float keyboardH = 320.0f;
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames(4);
    ASSERT_TRUE(editing());
    // The whole field is above the keyboard, with the margin.
    EXPECT_LE(bottomOf("f10"), displayH - keyboardH - 16.0f + 0.5f);
    EXPECT_GE(number("ui.rectOf(f10).y"), 0.0);
    EXPECT_GT(number("view.contentY"), 0.0);

    // The last field: the view, shorter now, scrolls to its end to show it.
    run("native.injectKeyboard(nil)");
    frames(2);
    run("view:scrollToTop()");
    frames(3);
    tap("f12");
    ASSERT_TRUE(editing());
    run(std::format("native.injectKeyboard({})", keyboardH));
    frames(4);
    ASSERT_TRUE(editing());
    EXPECT_LE(bottomOf("f12"), displayH - keyboardH + 0.5f);
    EXPECT_GE(number("ui.rectOf(f12).y"), 0.0);
}

TEST_F(KeyboardTest, ScrollingAwayWhileTypingIsLeftAlone) {
    run(std::string{form});
    frames(3);
    run("native.injectKeyboard(320)");
    frames(2);
    tap("f6");
    ASSERT_TRUE(editing());
    frames(3);
    const double revealed = number("view.contentY");
    // The user scrolls the view back to the top while the field is still edited: it stays there.
    run("view:scrollToTop()");
    frames(4);
    EXPECT_EQ(number("view.contentY"), 0.0);
    ASSERT_TRUE(editing());
    // Typing brings the field back.
    run(R"(ui.native.injectText("x"))");
    frames(4);
    EXPECT_EQ(number("view.contentY"), revealed);
}

TEST_F(KeyboardTest, ARotationKeepsTheFieldEdited) {
    run(std::string{form});
    frames(3);
    tap("f12");
    ASSERT_TRUE(editing());
    run("native.injectKeyboard(320)");
    frames(4);
    ASSERT_TRUE(editing());
    // The window turns: wider, lower, a lower keyboard. The field stays edited, and in view above the keyboard.
    m_h.setSize(displayH, displayW);
    run("native.injectKeyboard(200)");
    frames(4);
    ASSERT_TRUE(editing());
    EXPECT_LE(bottomOf("f12"), static_cast<double>(displayW) - 200.0);
}

TEST_F(KeyboardTest, ARotationThatPutsTheKeyboardDownKeepsTheFieldEditedAndInView) {
    // The field is in a Card (a child window): out of view, ImGui skips the whole Card, the field with it.
    run(R"(
        filler = {}
        for i = 1, 8 do filler[i] = TextField { label = "Filler " .. i } end
        email = TextField { label = "Email", inputType = "email", imeAction = "next" }
        view = ScrollView { height = "fill", spacing = 8,
            Card { spacing = 8, table.unpack(filler) },
            Card { spacing = 8, Text { "Keyboard" }, email },
        }
        root = ApplicationWindow { padding = 0, scrollable = false, view })");
    frames(3);
    tap("email");
    ASSERT_TRUE(editing());
    run("native.injectKeyboard(320)");
    frames(4);
    ASSERT_TRUE(editing());
    // The window turns, lower than the field's place, and Android puts the keyboard down as it does: nothing reveals
    // the field, whose Card is now below the view.
    constexpr float turnedH = 300.0f;
    m_h.setSize(displayH, turnedH);
    run("native.injectKeyboard(nil)");
    frames(6);
    ASSERT_TRUE(editing());
    // Still the field's own keyboard (not a plain text one), and the field in view.
    const auto asked = keyboard::requested();
    ASSERT_TRUE(asked.has_value());
    EXPECT_EQ(asked->type, InputType::Email);
    EXPECT_EQ(asked->action, ImeAction::Next);
    EXPECT_GE(number("ui.rectOf(email).y"), 0.0);
    EXPECT_LE(bottomOf("email"), static_cast<double>(turnedH));
}

// A Dialog that fits until the keyboard comes up: the work rect above the keyboard is too short for it, so its content
// scrolls between its title and its actions, the field goes on being edited (its ID is the same in the scrolling
// region) and is scrolled into view above the keyboard.
TEST_F(KeyboardTest, ADialogThatNoLongerFitsAboveTheKeyboardScrollsToTheField) {
    run(R"(
        field = TextField { label = "Name" }
        ok = Button { text = "OK" }
        dlg = Dialog { open = true, title = "Edit", Spacer { height = 450 }, field, actions = { ok } }
        root = Column { dlg })");
    frames(4);
    tap("field");
    ASSERT_TRUE(editing());
    const double dialogBottom = number("ui.rectOf(dlg).y + ui.rectOf(dlg).height");
    EXPECT_GT(dialogBottom, static_cast<double>(displayH) - 320.0); // it would be under the keyboard
    run("native.injectKeyboard(320)");
    frames(6);
    ASSERT_TRUE(editing());
    // The dialog is at most 90% of the room above the keyboard, and the field is in view in it, above the actions.
    const double top = number("ui.rectOf(dlg).y");
    const double height = number("ui.rectOf(dlg).height");
    EXPECT_LE(height, (static_cast<double>(displayH) - 320.0) * 0.9 + 1.0);
    EXPECT_GE(top, 0.0);
    EXPECT_LE(bottomOf("field"), number("ui.rectOf(ok).y"));
    EXPECT_GE(number("ui.rectOf(field).y"), top);
    EXPECT_LE(bottomOf("ok"), top + height);
    // The keyboard goes: the dialog fits again, the field still edited.
    run("native.injectKeyboard(nil)");
    frames(6);
    ASSERT_TRUE(editing());
    EXPECT_NEAR(number("ui.rectOf(dlg).y + ui.rectOf(dlg).height"), dialogBottom, 1.0);
}

TEST_F(KeyboardTest, TheSystemHidingTheKeyboardEndsTheEditing) {
    run(std::string{form});
    frames(2);
    tap("f1");
    ASSERT_TRUE(editing());
    run(R"(ui.native.injectText("kept"))");
    frames(2);
    // Back, or the keyboard's own hide key: the platform says so.
    keyboard::hiddenBySystem();
    frames(2);
    EXPECT_FALSE(editing());
    EXPECT_EQ(string("f1.text"), "kept");
    // A tap edits it again (the platform then shows the keyboard).
    tap("f1");
    EXPECT_TRUE(editing());
}

TEST_F(KeyboardTest, ATapOnTheFieldBeingEditedAsksForTheKeyboard) {
    run(std::string{form});
    frames(2);
    tap("f1");
    ASSERT_TRUE(editing());
    keyboard::takeShowRequest(); // the tap that started the editing doesn't count
    tap("f1");
    ASSERT_TRUE(editing());
    EXPECT_TRUE(keyboard::takeShowRequest());
    EXPECT_FALSE(keyboard::takeShowRequest()); // once
}
