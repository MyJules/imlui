// The dev builds' check of a constructor's props (src/imlui/types/prop_check.cppm, the DSL's reportProp in
// src/resources/imlui/_dsl/elements.lua): a key its element's type doesn't take is logged as a warning with the line
// of the constructor's call and the name it most likely meant, once per line, type and prop. Everything an element
// takes says nothing: its type's members and their change handlers, the common props, a Lua-side container's own props.
// Neither an error nor a script error, and nothing at all in a shipped build (no full debug library).
#include <gtest/gtest.h>

import std;

import imlui.lua.errors;
import imlui.test.headless_frame;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

using namespace imlui;

namespace {

/// An app's element type: a property (with its change handler), a signal, a method and a raw property.
class Gauge final : public Element {
public:
    static void declare(TypeBuilder<Gauge>& type) {
        type.property("value", &Gauge::value, &Gauge::setValue)
            .signal("onPeak")
            .method("reset", &Gauge::reset)
            .rawProperty<double>("size");
    }
    void render(Frame&) override {}
    [[nodiscard]] double value() const { return m_value; }
    void setValue(double v) { m_value = v; }
    void reset() { m_value = 0.0; }

private:
    double m_value = 0.0;
};

// What the scripts below share: `logged` gets every message native.log is given (level: message), `warned(text)`
// counts those that contain `text`, and `lineOf()` is the line it is called on.
constexpr std::string_view capture = R"lua(
    local native = require("imlui").native
    logged = {}
    native.log = function(level, msg) logged[#logged + 1] = level .. ": " .. msg end
    function warned(text)
        local n = 0
        for _, m in ipairs(logged) do if m:find(text, 1, true) then n = n + 1 end end
        return n
    end
    function lineOf() return debug.getinfo(2, "l").currentline end
)lua";

class PropCheckTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        m_h.registerType<Gauge>("Gauge");
        ASSERT_EQ(m_h.run(capture), "");
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true, .fullDebug = true}};
};

} // namespace

TEST_F(PropCheckTest, AMisspelledPropIsReportedWithTheNameItMeant) {
    run(R"lua(
        local line = lineOf(); Text { "x", colr = "error" }
        assert(#logged == 1, #logged)
        assert(logged[1] == "warn: test:" .. line .. ": Text has no prop 'colr' (did you mean 'color'?)", logged[1])
        Button { "OK", onClick = function() end }
        assert(warned("Button has no prop 'onClick' (did you mean 'onClicked'?)") == 1, logged[2])
        Text { "x", Color = "error" } -- case alone
        assert(warned("Text has no prop 'Color' (did you mean 'color'?)") == 1, logged[3])
    )lua");
    EXPECT_TRUE(luaui::errors().empty()) << "a warning, not an error";
}

TEST_F(PropCheckTest, AnUnknownPropWithNothingCloseHasNoSuggestion) {
    run(R"lua(
        Text { "x", frobnicate = 1 }
        assert(#logged == 1 and logged[1]:find("Text has no prop 'frobnicate'$"), logged[1])
    )lua");
}

// The type's members: properties, signals, methods (a name a script would only call: not reported) and raw properties;
// a property's change handler, and a near miss of one.
TEST_F(PropCheckTest, AnAppTypesMembersAndChangeHandlersAreProps) {
    run(R"lua(
        Gauge { value = 1, onValueChanged = function() end, onPeak = function() end, size = 3, reset = false }
        Slider { value = 1, onValueChanged = function() end, onReleased = function() end, min = 0, max = 2 }
        Text { "x", menu = Menu {} } -- a built-in's raw property
        assert(#logged == 0, logged[1])
        Gauge { valu = 2 }
        Slider { onValueChange = function() end }
        assert(warned("Gauge has no prop 'valu' (did you mean 'value'?)") == 1, logged[1])
        assert(warned("Slider has no prop 'onValueChange' (did you mean 'onValueChanged'?)") == 1, logged[2])
    )lua");
}

TEST_F(PropCheckTest, TheCommonPropsAreEveryElementsAndInternalFieldsAreNotLookedAt) {
    run(R"lua(
        local f = function() end
        Gauge { id = "gauge1", keepUiState = false, visible = true, enabled = true, width = 10, height = "fill",
                tooltip = "t", tooltipAppearance = "normal", hovered = false, onHoveredChanged = f, pressed = false,
                onPressedChanged = f, focused = false, onFocusedChanged = f, onClicked = f, windowDrag = false,
                dragValue = 1, onDropped = f, opacity = 1, offsetX = 0, offsetY = 0, scale = 1, scaleX = 1, scaleY = 1,
                transition = {}, enter = {}, exit = {}, enterOnStart = false, anchor = "center", margin = 4,
                marginLeft = 1, marginBottom = 2, __mine = true, Text { "a child" } }
        Timer { interval = 100, opacity = 1 } -- a non-visual type takes them too
        assert(#logged == 0, logged[1])
    )lua");
}

// Every field of ElementProps in the hand-written Lua definitions (what the editor offers on every element) is a common
// prop to the check.
TEST_F(PropCheckTest, EveryFieldOfElementPropsInTheDefinitionsIsACommonProp) {
    std::ifstream in{std::filesystem::path{IMLUI_RESOURCES_DIR} / "definitions" / "imlui.lua"};
    ASSERT_TRUE(in) << "src/resources/definitions/imlui.lua";
    std::string line;
    std::vector<std::string> fields;
    bool inClass = false;
    static const std::regex field{R"(^---@field ([A-Za-z_][A-Za-z0-9_]*)\??\s)"};
    while (std::getline(in, line)) {
        if (line.starts_with("---@class ")) inClass = line.starts_with("---@class ElementProps<");
        std::smatch m;
        if (inClass && std::regex_search(line, m, field)) fields.push_back(m[1].str());
    }
    ASSERT_GT(fields.size(), 30u);
    for (const std::string& name : fields) {
        SCOPED_TRACE(name);
        run(std::format(R"(Gauge {{ {} = "{}" }}; assert(#logged == 0, logged[1]))", name, name == "id" ? "g" : name));
    }
}

// The Lua-side containers take their own props (their types declare none of them) and the common ones.
TEST_F(PropCheckTest, TheLuaSideContainersTakeTheirOwnProps) {
    run(R"lua(
        local f = function() return Text { "x" } end
        Repeater { model = { 1 }, delegate = f, key = function(item) return item end, enter = { opacity = 0 } }
        ListView { model = { 1 }, delegate = f, key = f, height = 100, spacing = 4 }
        If { condition = true, Text { "a" }, otherwise = Text { "b" } }
        Loader { item = f }
        Responsive { compact = Text { "c" }, medium = false, expanded = f, large = f, extraLarge = f, visible = true }
        assert(#logged == 0, logged[1])
        Repeater { model = { 1 }, delegate = f, modle = { 2 } }
        If { condition = true, otherwse = Text { "b" } }
        Responsive { compact = f, Medium = f }
        assert(warned("Repeater has no prop 'modle' (did you mean 'model'?)") == 1, logged[1])
        assert(warned("If has no prop 'otherwse' (did you mean 'otherwise'?)") == 1, logged[2])
        assert(warned("Responsive has no prop 'Medium' (did you mean 'medium'?)") == 1, logged[3])
    )lua");
}

// The constructors' short path (a fresh table: types.checkedBuild) and the general one (a table with a metatable, an
// element-valued prop, a Lua-side wrapper: finishElement) report alike.
TEST_F(PropCheckTest, TheShortAndTheGeneralPathReportAlike) {
    run(R"lua(
        local a = lineOf(); Text { "x", sise = 12 }
        local b = lineOf(); Text(setmetatable({ "x", sise = 12 }, {}))
        local c = lineOf(); NavigationRail { header = Text { "h" }, sise = 12 }
        local d = lineOf(); RadioButton { "r", group = "g", sise = 12 } -- RadioButton's wrapper (groups)
        assert(#logged == 4, #logged)
        assert(logged[1] == "warn: test:" .. a .. ": Text has no prop 'sise' (did you mean 'size'?)", logged[1])
        assert(logged[2] == "warn: test:" .. b .. ": Text has no prop 'sise' (did you mean 'size'?)", logged[2])
        assert(logged[3]:find("^warn: test:" .. c .. ": NavigationRail has no prop 'sise'"), logged[3])
        assert(logged[4]:find("^warn: test:" .. d .. ": RadioButton has no prop 'sise'"), logged[4])
    )lua");
}

TEST_F(PropCheckTest, EachLineTypeAndPropIsReportedOnce) {
    run(R"lua(
        for _ = 1, 3 do Text { "x", colr = 1, sise = 2 } end -- two props, three times: two warnings
        for _ = 1, 3 do Gauge { colr = 1 } end                -- another type
        Text { "x", colr = 1 }                                -- another line
        assert(#logged == 4, #logged)
        assert(warned("Text has no prop 'colr'") == 2 and warned("Text has no prop 'sise'") == 1)
        assert(warned("Gauge has no prop 'colr'") == 1)
        -- A delegate's row, built once per item as the list renders: said once.
        root = Column { Repeater { model = 5, delegate = function(i) return Text { "x", colr = i } end } }
    )lua");
    m_h.renderFrames("root", 1);
    run(R"lua(assert(#logged == 5 and warned("Text has no prop 'colr'") == 3, #logged))lua");
}

// A tail call hides the frame of the constructor's call: the line given is then the caller's, and says so.
TEST_F(PropCheckTest, ATailCallIsSaid) {
    run(R"lua(
        local function make() return Text { "x", colr = 1 } end
        local line = lineOf(); make()
        assert(logged[1] == "warn: test:" .. line .. " (...tail calls...): Text has no prop 'colr' (did you mean "
            .. "'color'?)", logged[1])
    )lua");
}

// What isn't an element's constructor table isn't checked: a component's props (its own), and fields a script sets on
// an element later.
TEST_F(PropCheckTest, AComponentsPropsAndLaterFieldsAreNotChecked) {
    run(R"lua(
        local Card2 = component(function(props) return Card { Text { props.caption } } end)
        Card2 { caption = "c", whatever = 1 }
        local t = Text { "x" }
        t.mine = 1
        assert(#logged == 0, logged[1])
    )lua");
}

// A UI test run checks without the debug library (Options::checkProps), and its host says which warnings are new.
TEST(PropCheckUiTests, WarnsOncePerRunWithoutTheDebugLibrary) {
    std::set<std::string> said;
    const auto load = [&said] {
        test::HeadlessFrame h{test::HeadlessFrame::Options{
            .builtins = true, .checkProps = true, .firstWarning = [&said](std::string_view warning) {
                return said.emplace(warning).second;
            }}};
        EXPECT_EQ(h.run(R"lua(
            assert(debug.getinfo == nil)
            Text { "x", colr = 1 }
        )lua"),
                  "");
    };
    load();
    ASSERT_EQ(said.size(), 1u);
    EXPECT_NE(said.begin()->find("Text has no prop 'colr' (did you mean 'color'?)"), std::string::npos);
    load();
    EXPECT_EQ(said.size(), 1u);
}

// A shipped build (NativeHooks::checkProps off) checks nothing.
TEST(PropCheckShipped, AShippedBuildChecksNothing) {
    test::HeadlessFrame h{test::HeadlessFrame::Options{.builtins = true}};
    EXPECT_EQ(h.run(R"lua(
        local native = require("imlui").native
        local logged = {}
        native.log = function(level, msg) logged[#logged + 1] = msg end
        Text { "x", colr = 1 }
        Text(setmetatable({ "x", colr = 1 }, {}))
        Repeater { model = 1, delegate = function() return Text { "x" } end, modle = 1 }
        assert(#logged == 0, logged[1])
    )lua"),
              "");
}
