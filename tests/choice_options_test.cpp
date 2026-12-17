// Choosing by value (src/imlui/ui/choice_option.cppm): the `options` and `value` of ComboBox, SegmentedButton and
// RadioGroup. Options as strings and tables, each value type, integers against strings and floats, no match and nil,
// an uncontrolled control, bind() both ways, duplicate values, options changing under a value, icons, malformed options
// and values, and the removed names reported by a dev build's check of props.
#include <gtest/gtest.h>

import std;

import lua;
import imlui.lua.errors;
import imlui.types.lua_convert;
import imlui.test.headless_frame;
import imlui.ui.choice_option;
import imlui.ui.elements.combo_box;
import imlui.ui.elements.radio_group;
import imlui.ui.elements.segmented_button;

using namespace imlui;

namespace {

ChoiceValue text(std::string s) { return {std::move(s)}; }
ChoiceValue integer(std::int64_t i) { return {i}; }
ChoiceValue number(double d) { return {d}; }
ChoiceValue boolean(bool b) { return {b}; }

class ChoiceOptionsTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void frames(int n = 1) { m_h.renderFrames("root", n); }

    /// Clicks the radio button of option `i` (0-based) of a vertical RadioGroup at the root: rows 40 px high from the
    /// window padding (8, 8).
    void pickRadio(int i) {
        m_h.renderFrame("root");
        m_h.click("root", 28.0f, 28.0f + 40.0f * static_cast<float>(i));
    }

    [[nodiscard]] int selected() {
        RadioGroup* g = m_h.instance<RadioGroup>("root");
        return g ? indexOfValue(g->options(), g->value()) : -2;
    }

    void expectNoErrors() {
        for (const auto& e : luaui::errors())
            ADD_FAILURE() << e;
    }

    /// Whether a reported error contains `text`; a failure lists the errors.
    [[nodiscard]] static ::testing::AssertionResult reported(std::string_view text) {
        if (std::ranges::any_of(luaui::errors(), [&](const std::string& e) { return e.contains(text); }))
            return ::testing::AssertionSuccess();
        auto failure = ::testing::AssertionFailure() << "no error contains \"" << text << "\"; reported:";
        for (const std::string& e : luaui::errors())
            failure << "\n  " << e;
        return failure;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST(ChoiceValueTest, EqualAsInLua) {
    EXPECT_EQ(integer(2), integer(2));
    EXPECT_EQ(integer(2), number(2.0));
    EXPECT_EQ(number(2.0), integer(2));
    EXPECT_NE(integer(2), number(2.5));
    EXPECT_NE(integer(2), text("2"));
    EXPECT_NE(text("true"), boolean(true));
    EXPECT_NE(boolean(false), integer(0));
    EXPECT_EQ(text("a"), text("a"));
    EXPECT_NE(number(std::nan("")), number(std::nan("")));
    EXPECT_NE(integer(std::numeric_limits<std::int64_t>::max()), number(9223372036854775808.0));
    EXPECT_EQ(integer(std::numeric_limits<std::int64_t>::min()), number(-9223372036854775808.0));
}

TEST(ChoiceValueTest, IndexOfValueTakesTheFirstMatch) {
    const std::vector<ChoiceOption> options{{.text = "A", .value = integer(1), .icon = ""},
                                            {.text = "B", .value = integer(1), .icon = ""},
                                            {.text = "C", .value = text("1"), .icon = ""}};
    EXPECT_EQ(indexOfValue(options, integer(1)), 0);
    EXPECT_EQ(indexOfValue(options, number(1.0)), 0);
    EXPECT_EQ(indexOfValue(options, text("1")), 2);
    EXPECT_EQ(indexOfValue(options, text("A")), -1);
    EXPECT_EQ(indexOfValue(options, std::nullopt), -1);
    EXPECT_EQ(indexOfValue({}, integer(1)), -1);
}

TEST_F(ChoiceOptionsTest, StringsAndTablesConvertInEveryControl) {
    run(R"(
        opts = { "Plain", { "Name", value = "name", icon = "sort" }, { "Two", value = 2 }, { "Half", value = 0.5 },
                 { "Yes", value = true }, { "No", value = false }, { "Text only" } }
        root = Column { ComboBox { id = "c", options = opts }, SegmentedButton { id = "s", options = opts },
                        RadioGroup { id = "r", options = opts } })");
    frames();
    const std::vector<ChoiceOption> want{{.text = "Plain", .value = text("Plain"), .icon = ""},
                                         {.text = "Name", .value = text("name"), .icon = "sort"},
                                         {.text = "Two", .value = integer(2), .icon = ""},
                                         {.text = "Half", .value = number(0.5), .icon = ""},
                                         {.text = "Yes", .value = boolean(true), .icon = ""},
                                         {.text = "No", .value = boolean(false), .icon = ""},
                                         {.text = "Text only", .value = text("Text only"), .icon = ""}};
    EXPECT_EQ(m_h.instance<ComboBox>("c")->options(), want);
    EXPECT_EQ(m_h.instance<SegmentedButton>("s")->options(), want);
    EXPECT_EQ(m_h.instance<RadioGroup>("r")->options(), want);
    expectNoErrors();
}

// An option pushed to Lua reads back the same, and compares in place equal to itself: a string where it is only its
// text, else a table.
TEST_F(ChoiceOptionsTest, AnOptionRoundTripsThroughLua) {
    lua::State* s = m_h.state();
    for (const ChoiceOption& o : {ChoiceOption{.text = "a", .value = text("a"), .icon = ""},
                                  ChoiceOption{.text = "a", .value = text("b"), .icon = ""},
                                  ChoiceOption{.text = "a", .value = integer(2), .icon = "home"},
                                  ChoiceOption{.text = "a", .value = number(2.0), .icon = ""},
                                  ChoiceOption{.text = "a", .value = boolean(false), .icon = ""}}) {
        LuaConvert<ChoiceOption>::push(s, o);
        EXPECT_EQ(lua::type(s, -1), o.value == text("a") ? lua::Type::String : lua::Type::Table);
        ASSERT_TRUE(LuaConvert<ChoiceOption>::check(s, -1));
        const ChoiceOption back = LuaConvert<ChoiceOption>::get(s, -1);
        EXPECT_EQ(back, o);
        EXPECT_EQ(back.value.value.index(), o.value.value.index()); // 2.0 stays a float
        EXPECT_TRUE(LuaConvert<ChoiceOption>::equals(s, -1, o));
        EXPECT_FALSE(LuaConvert<ChoiceOption>::equals(s, -1, ChoiceOption{.text = "z", .value = o.value, .icon = ""}));
        lua::pop(s, 1);
    }
}

// The sync compares an unchanged list of options in place, so it isn't converted (and allocated) again every frame.
TEST_F(ChoiceOptionsTest, AnUnchangedListComparesInPlace) {
    run(R"(opts = { "a", { "B", value = 2, icon = "home" }, { "C", value = false } })");
    lua::State* s = m_h.state();
    ASSERT_EQ(m_h.pushName("opts"), lua::Type::Table);
    const std::optional<std::vector<ChoiceOption>> options = luaTryGet<std::vector<ChoiceOption>>(s, -1);
    ASSERT_TRUE(options.has_value());
    EXPECT_TRUE(luaEquals(s, -1, *options));
    std::vector<ChoiceOption> other = *options;
    other[1].icon = "";
    EXPECT_FALSE(luaEquals(s, -1, other));
    other = *options;
    other[2].value = integer(0);
    EXPECT_FALSE(luaEquals(s, -1, other));
    lua::pop(s, 1);
}

// Each value type is written back with its Lua type, and handed to onValueChanged.
TEST_F(ChoiceOptionsTest, APickWritesTheValueWithItsLuaType) {
    run(R"(
        s = state { v = "none" }
        got = {}
        root = RadioGroup { options = { { "Int", value = 2 }, { "Float", value = 2.5 }, { "Whole float", value = 3.0 },
                                        { "Yes", value = true }, { "No", value = false }, { "Two", value = "2" } },
                            value = bind(s, "v"),
                            onValueChanged = function(self, v) got[#got + 1] = v end })");
    pickRadio(0);
    run(R"(assert(s.v == 2 and math.type(s.v) == "integer", tostring(s.v)))");
    pickRadio(1);
    run(R"(assert(s.v == 2.5, tostring(s.v)))");
    pickRadio(2);
    run(R"(assert(s.v == 3 and math.type(s.v) == "float", tostring(s.v) .. " " .. tostring(math.type(s.v))))");
    pickRadio(3);
    run(R"(assert(s.v == true, tostring(s.v)))");
    pickRadio(4);
    run(R"(assert(s.v == false, tostring(s.v)))");
    pickRadio(5);
    run(R"(assert(s.v == "2" and type(s.v) == "string", tostring(s.v)))");
    run(R"(
        assert(#got == 6, #got)
        assert(math.type(got[1]) == "integer" and got[3] == 3.0 and got[4] == true and got[5] == false)
        assert(got[6] == "2"))");
    expectNoErrors();
}

// 2 and "2" are different values; 2 and 2.0 are the same one.
TEST_F(ChoiceOptionsTest, AnIntegerAndAStringDifferAndAFloatMatchesItsInteger) {
    run(R"(
        s = state { v = "2" }
        root = RadioGroup { options = { { "Int", value = 2 }, { "Str", value = "2" } }, value = bind(s, "v") })");
    frames();
    EXPECT_EQ(selected(), 1);
    run("s.v = 2");
    frames();
    EXPECT_EQ(selected(), 0);
    run("s.v = 2.0");
    frames();
    EXPECT_EQ(selected(), 0);
    run("s.v = 2.5");
    frames();
    EXPECT_EQ(selected(), -1);
    expectNoErrors();
}

// A value no option has, nil, NaN: nothing selected, nothing written back, no handler called.
TEST_F(ChoiceOptionsTest, NoMatchOrNilSelectsNothingAndWritesNothing) {
    run(R"(
        s = state { v = "zzz" }
        calls = 0
        root = Column {
            RadioGroup { id = "r", options = { "a", "b" }, value = bind(s, "v"),
                         onValueChanged = function() calls = calls + 1 end },
            SegmentedButton { id = "g", options = { "a", "b" }, value = bind(s, "v"),
                              onValueChanged = function() calls = calls + 1 end },
            ComboBox { id = "c", options = { "a", "b" }, value = bind(s, "v"),
                       onValueChanged = function() calls = calls + 1 end } })");
    frames(3);
    RadioGroup* r = m_h.instance<RadioGroup>("r");
    EXPECT_EQ(indexOfValue(r->options(), r->value()), -1);
    run(R"(assert(s.v == "zzz" and calls == 0, tostring(s.v)))");
    run("s.v = nil");
    frames(3);
    EXPECT_FALSE(m_h.instance<RadioGroup>("r")->value().has_value());
    EXPECT_FALSE(m_h.instance<SegmentedButton>("g")->value().has_value());
    EXPECT_FALSE(m_h.instance<ComboBox>("c")->value().has_value());
    run(R"(assert(s.v == nil and calls == 0))");
    run("s.v = 0/0");
    frames(3);
    run(R"(assert(s.v ~= s.v and calls == 0))");
    expectNoErrors();
}

// Without a value the control starts with nothing selected, and a pick changes what it shows.
TEST_F(ChoiceOptionsTest, AnUnsetValueWorksUncontrolled) {
    run(R"(
        got = nil
        root = RadioGroup { options = { "a", "b", "c" }, onValueChanged = function(self, v) got = v end })");
    frames();
    EXPECT_EQ(selected(), -1);
    pickRadio(1);
    EXPECT_EQ(selected(), 1);
    run(R"(assert(root.value == "b" and got == "b", tostring(root.value)))");
    pickRadio(2);
    EXPECT_EQ(selected(), 2);
    run(R"(assert(root.value == "c" and got == "c"))");
    expectNoErrors();
}

TEST_F(ChoiceOptionsTest, ABindWorksBothWays) {
    run(R"(
        s = state { size = "m" }
        root = RadioGroup { options = { { "Small", value = "s" }, { "Medium", value = "m" }, { "Large", value = "l" } },
                            value = bind(s, "size") })");
    frames();
    EXPECT_EQ(selected(), 1);
    run(R"(s.size = "l")");
    frames();
    EXPECT_EQ(selected(), 2);
    pickRadio(0);
    run(R"(assert(s.size == "s", tostring(s.size)))");
    EXPECT_EQ(selected(), 0);
    expectNoErrors();
}

// Two options with the same value: the first is the selected one, and picking the second changes nothing.
TEST_F(ChoiceOptionsTest, TheFirstOfTwoOptionsWithTheSameValueIsSelected) {
    run(R"(
        s = state { v = 1 }
        calls = 0
        root = RadioGroup { options = { { "One", value = 1 }, { "Also one", value = 1 }, { "Two", value = 2 } },
                            value = bind(s, "v"), onValueChanged = function() calls = calls + 1 end })");
    frames();
    EXPECT_EQ(selected(), 0);
    pickRadio(1);
    EXPECT_EQ(selected(), 0);
    run(R"(assert(s.v == 1 and calls == 0, calls))");
    pickRadio(2);
    run(R"(assert(s.v == 2 and calls == 1, calls))");
    pickRadio(1);
    EXPECT_EQ(selected(), 0);
    run(R"(assert(s.v == 1 and calls == 2, calls))");
    expectNoErrors();
}

// The selection follows the value when the options change: replaced, edited in place, or from a function.
TEST_F(ChoiceOptionsTest, OptionsChangingUnderAValue) {
    run(R"(
        s = state { v = "b" }
        opts = { "a", "b", "c" }
        root = RadioGroup { options = function() return opts end, value = bind(s, "v") })");
    frames();
    EXPECT_EQ(selected(), 1);
    run(R"(opts = { "b", "c" })");
    frames();
    EXPECT_EQ(selected(), 0);
    run(R"(opts[1] = "x")"); // in place
    frames();
    EXPECT_EQ(selected(), -1);
    EXPECT_EQ(m_h.instance<RadioGroup>("root")->options()[0].text, "x");
    run(R"(assert(s.v == "b", tostring(s.v)))"); // nothing written back
    run(R"(opts[2] = { "Bee", value = "b" })");
    frames();
    EXPECT_EQ(selected(), 1);
    expectNoErrors();
}

TEST_F(ChoiceOptionsTest, IconsComeFromTheOptions) {
    run(R"(
        root = Column {
            SegmentedButton { id = "s", options = { { "Day", icon = "today" }, "Week" }, value = "Week" },
            ComboBox { id = "c", options = { { "Home", icon = "home" }, "Away" } } })");
    frames(2);
    SegmentedButton* sb = m_h.instance<SegmentedButton>("s");
    ASSERT_EQ(sb->options().size(), 2u);
    EXPECT_EQ(sb->options()[0].icon, "today");
    EXPECT_EQ(sb->options()[0].value, text("Day"));
    EXPECT_EQ(sb->options()[1].icon, "");
    EXPECT_EQ(m_h.instance<ComboBox>("c")->options()[0].icon, "home");
    expectNoErrors();
}

// A malformed option or value is a script error naming where it is; the control keeps what it had.
TEST_F(ChoiceOptionsTest, MalformedOptionsAndValuesAreReported) {
    run(R"(root = ComboBox { options = { "a", 5 } })");
    frames();
    EXPECT_TRUE(reported("ComboBox.options[2]: an option (a string, or a table with its text first) expected, got "
                         "number"));
    EXPECT_TRUE(m_h.instance<ComboBox>("root")->options().empty());

    luaui::clearErrors();
    run(R"(root = SegmentedButton { options = { "a", { value = 1 } } })");
    frames();
    EXPECT_TRUE(reported("SegmentedButton.options[2][1]: the option's text (a string) expected, got nil"));

    luaui::clearErrors();
    run(R"(root = RadioGroup { options = { { "a", value = {} } } })");
    frames();
    EXPECT_TRUE(reported("RadioGroup.options[1].value: a string, number or boolean expected, got table"));

    luaui::clearErrors();
    run(R"(root = RadioGroup { options = { { "a", icon = 3 } } })");
    frames();
    EXPECT_TRUE(reported("RadioGroup.options[1].icon: an icon's name (a string) expected, got number"));

    luaui::clearErrors();
    run(R"(root = RadioGroup { options = { "a" }, value = {} })");
    frames();
    EXPECT_TRUE(reported("RadioGroup.value: a string, number or boolean expected, got table"));
}

// The names these controls no longer take are unknown props to a dev build's check, which says what they should be.
TEST(ChoiceOptionsPropCheckTest, TheIndexNamesAreUnknownProps) {
    luaui::clearErrors();
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true, .fullDebug = true}};
    ASSERT_EQ(h.run(R"lua(
        local native = require("imlui").native
        logged = {}
        native.log = function(level, msg) logged[#logged + 1] = msg end
        local f = function() end
        ComboBox { model = { "a" }, currentIndex = 1, icons = { "home" }, onCurrentIndexChanged = f }
        SegmentedButton { model = { "a" }, currentIndex = 1, icons = { "home" }, onCurrentIndexChanged = f }
        RadioGroup { model = { "a" }, currentIndex = 1, onCurrentIndexChanged = f }
        ComboBox { options = { "a" }, value = "a", onValueChanged = f }
        SegmentedButton { options = { "a" }, value = "a", onValueChanged = f }
        RadioGroup { options = { "a" }, value = "a", onValueChanged = f }
    )lua"),
              "");
    const std::vector<std::string> want{"ComboBox has no prop 'model'",
                                        "ComboBox has no prop 'currentIndex'",
                                        "ComboBox has no prop 'icons'",
                                        "ComboBox has no prop 'onCurrentIndexChanged'",
                                        "SegmentedButton has no prop 'model'",
                                        "SegmentedButton has no prop 'currentIndex'",
                                        "SegmentedButton has no prop 'icons'",
                                        "SegmentedButton has no prop 'onCurrentIndexChanged'",
                                        "RadioGroup has no prop 'model'",
                                        "RadioGroup has no prop 'currentIndex'",
                                        "RadioGroup has no prop 'onCurrentIndexChanged'"};
    ASSERT_EQ(h.run("n = #logged"), "");
    for (const std::string& w : want) {
        const std::string check = std::format(R"lua(
            local hits = 0
            for _, m in ipairs(logged) do if m:find("{}", 1, true) then hits = hits + 1 end end
            assert(hits == 1, "{}: " .. hits .. " in " .. table.concat(logged, " | ")))lua",
                                              w, w);
        EXPECT_EQ(h.run(check), "");
    }
    EXPECT_EQ(h.run("assert(#logged == 11, table.concat(logged, ' | '))"), "");
}
