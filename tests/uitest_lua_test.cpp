// uitest (src/testing/resources/uitest/init.lua): the Lua library of scripted UI tests. A small runner here drives it
// through its step protocol as the imlui_testing runner does (frames / idle / quit / pass / fail), on headless frames
// (tests/support/headless_frame.cppm): the app is app:/main.lua, the test file test:/app_test.lua, both in memory, and
// the library is read from its source folder.
#include <gtest/gtest.h>

import std;

import imgui;
import lua;
import imlui.app.lifecycle;
import imlui.lua.errors;
import imlui.resources;
import imlui.resources.directory_mount;
import imlui.test.headless_frame;
import imlui.test.memory_mount;

using namespace imlui;

namespace {

using Files = std::initializer_list<std::pair<const std::string, std::string>>;

/// How a test ended: "pass", "fail" (with the message), or "error" when the protocol itself raised.
struct Outcome {
    std::string result;
    std::string message;
};

/// The 1-based line of `text` that contains `needle` (0 when none does).
int lineOf(std::string_view text, std::string_view needle) {
    const std::size_t at = text.find(needle);
    if (at == std::string_view::npos) return 0;
    return static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n')) + 1;
}

class UitestLuaTest : public ::testing::Test {
protected:
    void SetUp() override { luaui::clearErrors(); }
    void TearDown() override {
        if (m_h) EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
    }

    /// A fresh harness with the app `app` (app:/main.lua, its result the root) and the test file `tests`
    /// (test:/app_test.lua) mounted and loaded, as the runner does for each test. Returns loadFile's error, or "".
    std::string load(const std::string& app, const std::string& tests) {
        m_tests = tests;
        m_h.reset();
        m_h = std::make_unique<test::HeadlessFrame>(test::HeadlessFrame::Options{.builtins = true});
        Resources& r = m_h->resources();
        EXPECT_TRUE(r.mount("imlui:/uitest/", std::make_shared<DirectoryMount>(
                                                  std::filesystem::path{IMLUI_RESOURCES_DIR}.parent_path() /
                                                  "testing/resources/uitest")));
        EXPECT_TRUE(r.mount("app:/", std::make_shared<test::MemoryMount>(Files{{"main.lua", app}})));
        EXPECT_TRUE(r.mount("test:/", std::make_shared<test::MemoryMount>(Files{{"app_test.lua", tests}})));
        const std::string error = m_h->run("root = ui.__load('app:/main.lua')");
        EXPECT_EQ(error, "");
        return m_h->run("require('uitest').root = root; require('uitest').loadFile('test:/app_test.lua')");
    }
    void loadOk(const std::string& app, const std::string& tests) { ASSERT_EQ(load(app, tests), ""); }

    /// tostring(expr), evaluated in the script environment.
    std::string eval(std::string_view expr) {
        EXPECT_EQ(m_h->run(std::format("_G.__result = tostring({})", expr)), "") << expr;
        lua::State* state = m_h->state();
        lua::getglobal(state, "__result");
        std::string s = lua::toStringAny(state, -1);
        lua::pop(state);
        return s;
    }

    /// Runs test `name` to its end with the runner's step loop.
    Outcome runTest(std::string_view name) {
        const std::string started = m_h->run(std::format("require('uitest').start([[{}]])", name));
        if (!started.empty()) return {"error", started};
        lua::State* state = m_h->state();
        for (int i = 0; i < 100000; ++i) {
            const std::string error = m_h->run("_G.__kind, _G.__arg = require('uitest').step()");
            if (!error.empty()) return {"error", error};
            lua::getglobal(state, "__kind");
            const std::string kind = lua::toStringAny(state, -1);
            lua::getglobal(state, "__arg");
            const double number = lua::isnumber(state, -1) ? lua::tonumber(state, -1) : 0.0;
            const std::string text = lua::type(state, -1) == lua::Type::Nil ? "" : lua::toStringAny(state, -1);
            lua::pop(state, 2);
            if (kind == "frames") {
                EXPECT_GE(number, 1.0);
                m_h->renderFrames("root", static_cast<int>(number));
            } else if (kind == "idle") {
                m_h->advanceTime(number);
                m_h->renderFrame("root");
            } else if (kind == "quit") {
                runQuitHooks(state);
            } else {
                return {kind, text};
            }
        }
        return {"error", "the test didn't end"};
    }
    void expectPass(std::string_view name) {
        const Outcome o = runTest(name);
        EXPECT_EQ(o.result, "pass") << name << ": " << o.message;
    }
    /// Test `name` fails with a message that contains `part`, which it returns.
    std::string expectFail(std::string_view name, std::string_view part) {
        const Outcome o = runTest(name);
        EXPECT_EQ(o.result, "fail") << name << ": " << o.message;
        EXPECT_NE(o.message.find(part), std::string::npos) << name << ": " << o.message;
        return o.message;
    }
    /// "test:/app_test.lua:<line of `needle`>: ".
    std::string at(std::string_view needle) {
        const int line = lineOf(m_tests, needle);
        EXPECT_GT(line, 0) << needle;
        return std::format("test:/app_test.lua:{}: ", line);
    }

    std::unique_ptr<test::HeadlessFrame> m_h;
    std::string m_tests;
};

const std::string counterApp = R"lua(
s = state { count = 0, name = "", fired = false, shown = false }
return Column {
    Button { id = "inc", text = "Add", onClicked = function() s.count = s.count + 1 end },
    TextField { id = "nameField", text = bind(s, "name"), width = 300 },
    If { condition = function() return s.shown end, Button { id = "late", text = "Late",
                                                             onClicked = function() s.count = s.count + 10 end } },
}
)lua";

TEST_F(UitestLuaTest, NamesInDefinitionOrder) {
    loadOk("return Column {}", R"lua(
test("b first", function(t) end)
test("a second", function(t) end)
test.skip("skipped", function(t) end)
test("c third", function(t) end)
)lua");
    EXPECT_EQ(eval("table.concat(require('uitest').names(), '|')"), "b first|a second|c third");
    EXPECT_EQ(eval("table.concat(require('uitest').skipped(), '|')"), "skipped");
}

TEST_F(UitestLuaTest, OnlyNarrowsTheNames) {
    loadOk("return Column {}", R"lua(
test("one", function(t) end)
test.only("two", function(t) end)
test("three", function(t) end)
)lua");
    EXPECT_EQ(eval("table.concat(require('uitest').names(), '|')"), "two");
    EXPECT_EQ(eval("table.concat(require('uitest').skipped(), '|')"), "one|three");
}

TEST_F(UitestLuaTest, LoadErrors) {
    const std::string dup = R"lua(test("same", function(t) end)
test("same", function(t) end)
)lua";
    std::string error = load("return Column {}", dup);
    EXPECT_NE(error.find("test:/app_test.lua:2: test: duplicate test name 'same'"), std::string::npos) << error;

    error = load("return Column {}", "test('broken', function(t) end");
    EXPECT_NE(error.find("uitest: can't load test file 'test:/app_test.lua': test:/app_test.lua:1:"),
              std::string::npos)
        << error;

    error = load("return Column {}", "local x = nil\nprint(x.y)\n");
    EXPECT_NE(error.find("uitest: test file 'test:/app_test.lua' failed: test:/app_test.lua:2: attempt to index"),
              std::string::npos)
        << error;

    error = load("return Column {}", "test(42, function() end)\n");
    EXPECT_NE(error.find("test:/app_test.lua:1: test: the name must be a non-empty string, got 42"), std::string::npos)
        << error;

    ASSERT_EQ(load("return Column {}", "test('x', function(t) end)\n"), "");
    error = m_h->run("require('uitest').loadFile('test:/missing.lua')");
    EXPECT_NE(error.find("can't load test file 'test:/missing.lua'"), std::string::npos) << error;
    error = m_h->run("require('uitest').start('nope')");
    EXPECT_NE(error.find("no test named \"nope\""), std::string::npos) << error;
}

TEST_F(UitestLuaTest, PassAndFailWithTheLine) {
    loadOk("return Column {}", R"lua(
test("passes", function(t)
    t:frames(3)
    expect(1 + 1):eq(2)
end)
test("fails", function(t)
    t:frames()
    expect(1 + 1):eq(3) -- the failing line
end)
test("fails in a helper", function(t)
    local function check(v) expect(v, "the value"):truthy() end -- helper line
    check(false)
end)
test("t:fail", function(t)
    t:fail("gave up") -- fail line
end)
)lua");
    expectPass("passes");
    EXPECT_EQ(expectFail("fails", "expected 3, got 2"), at("the failing line") + "expected 3, got 2");
    EXPECT_EQ(expectFail("fails in a helper", "the value"),
              at("helper line") + "the value: expected a truthy value, got false");
    EXPECT_EQ(expectFail("t:fail", "gave up"), at("fail line") + "gave up");
}

TEST_F(UitestLuaTest, UnexpectedErrorHasATraceback) {
    loadOk("return Column {}", R"lua(
local function deeper()
    local x = nil
    return x.field -- the error
end
test("errors", function(t)
    t:frames()
    deeper() -- the call
end)
)lua");
    const std::string message = expectFail("errors", "attempt to index");
    EXPECT_EQ(message.rfind(at("the error"), 0), 0u) << message;
    EXPECT_NE(message.find("stack traceback:"), std::string::npos) << message;
    EXPECT_NE(message.find(at("the call").substr(0, at("the call").size() - 1)), std::string::npos) << message;
}

TEST_F(UitestLuaTest, YieldingOutsideTheApiFails) {
    loadOk("return Column {}", R"lua(
test("yields", function(t) coroutine.yield() end)
test("from a timer", function(t)
    local err
    setTimeout(function() local ok, e = pcall(t.frames, t) err = e end, 0)
    t:frames(2)
    expect(tostring(err)):contains("call it from the test function itself")
end)
)lua");
    expectFail("yields", "yielded by itself");
    expectPass("from a timer");
}

TEST_F(UitestLuaTest, ClickAButton) {
    loadOk(counterApp, R"lua(
test("click", function(t)
    t:click("inc")
    expect(s.count):eq(1)
    t:click(inc) -- the element itself
    expect(s.count):eq(2)
    t:doubleClick("inc")
    expect(s.count):eq(4)
end)
)lua");
    expectPass("click");
}

TEST_F(UitestLuaTest, TypeIntoATextField) {
    loadOk(counterApp, R"lua(
test("type", function(t)
    t:type("nameField", "Ann")
    expect(s.name):eq("Ann")
    t:type(" Bé")
    expect(s.name):eq("Ann Bé")
    t:press("Backspace")
    expect(s.name):eq("Ann B")
    t:press("Shift+LeftArrow", "Shift+LeftArrow") -- selects " B"
    t:type("!")
    expect(s.name):eq("Ann!")
    t:fill("nameField", "Zoe")
    expect(s.name):eq("Zoe")
    t:fill("nameField", "")
    expect(s.name):eq("")
end)
)lua");
    expectPass("type");
}

TEST_F(UitestLuaTest, PressParsesModifiers) {
    loadOk("s = state { closed = 0 }\nreturn Column {}", R"lua(
test("unknown key", function(t)
    t:press("Ctrl+Nope") -- bad key
end)
test("unknown modifier", function(t)
    t:press("Hyper+S")
end)
test("no key", function(t)
    t:press("Ctrl+")
end)
)lua");
    EXPECT_EQ(expectFail("unknown key", "unknown key 'Nope'").rfind(at("bad key"), 0), 0u);
    expectFail("unknown modifier", "unknown modifier \"Hyper\" in \"Hyper+S\"");
    expectFail("no key", "no key after the modifiers");
}

TEST_F(UitestLuaTest, WaitUntil) {
    loadOk(R"lua(
s = state { ready = false }
setTimeout(function() s.ready = true end, 200)
return Column {}
)lua",
           R"lua(
test("succeeds", function(t)
    local start = ui.time()
    expect(t:waitUntil(function() return s.ready end)):eq(true)
    expect(ui.time() - start):ge(0.2)
    expect(ui.time() - start):lt(0.3)
end)
test("times out", function(t)
    t:waitUntil(function() return false end, 100) -- wait line
end)
test("times out with a message", function(t)
    t:waitUntil(function() return false end, 50, "the toast")
end)
)lua");
    expectPass("succeeds");
    const std::string m = expectFail("times out", "the condition was still false after 1");
    EXPECT_EQ(m.rfind(at("wait line") + "t:waitUntil: the condition was still false after", 0), 0u) << m;
    expectFail("times out with a message", "t:waitUntil: timed out waiting for the toast after");
}

TEST_F(UitestLuaTest, WaitAdvancesTheClock) {
    loadOk("s = state { fired = false }\nreturn Column {}", R"lua(
test("wait", function(t)
    setTimeout(function() s.fired = true end, 5000)
    local start = ui.time()
    t:wait(4000)
    expect(s.fired):eq(false)
    t:wait(1000)
    expect(s.fired):eq(true)
    expect(ui.time() - start):near(5, 0.05)
end)
)lua");
    const int before = m_h->frames();
    expectPass("wait");
    EXPECT_LE(m_h->frames() - before, 3); // idle, not frames
}

TEST_F(UitestLuaTest, AutoWaitsForAnElement) {
    loadOk(counterApp, R"lua(
test("appears", function(t)
    setTimeout(function() s.shown = true end, 300)
    t:click("late")
    expect(s.count):eq(10)
end)
test("never appears", function(t)
    t:click("ghost") -- ghost line
end)
test("short timeout", function(t)
    t.timeout = 100
    t:click("late")
end)
test("rect", function(t)
    local r = t:rect("inc")
    expect(r.width):gt(0)
    expect(r):eq(ui.rectOf("inc"))
end)
)lua");
    expectFail("short timeout", "t:click: element 'late' is not on screen after 1"); // before "appears" shows it
    expectPass("appears");
    EXPECT_EQ(expectFail("never appears", "not on screen"),
              at("ghost line") + "t:click: element 'ghost' is not on screen (no app-level element has this id) after "
                                 "1000 ms");
    expectPass("rect");
}

TEST_F(UitestLuaTest, Matchers) {
    loadOk("return Column {}", R"lua(
test("pass", function(t)
    expect(1):eq(1):ne(2):gt(0):ge(1):lt(2):le(1)
    expect({ 1, { a = "x" } }):eq({ 1, { a = "x" } })
    expect(0 / 0):eq(0 / 0)
    expect(nil):falsy()
    expect(0):truthy()
    expect(0.1 + 0.2):near(0.3)
    expect(1.05):near(1, 0.1)
    expect("hello world"):contains("o w"):matches("^h%a+")
    expect({ 3, { k = 1 } }):contains({ k = 1 })
    expect("a"):lt("b")
end)
test("eq", function(t) expect("a"):eq("b") end)
test("eq tables", function(t) expect({ 1, x = 2 }):eq({ 1, x = 3 }) end)
test("ne", function(t) expect({ 1 }):ne({ 1 }) end)
test("truthy", function(t) expect(nil):truthy() end)
test("falsy", function(t) expect("s"):falsy() end)
test("near", function(t) expect(1):near(2, 0.5) end)
test("near type", function(t) expect("1"):near(1) end)
test("contains", function(t) expect("abc"):contains("x") end)
test("contains table", function(t) expect({ 1, 2 }):contains(3) end)
test("matches", function(t) expect("abc"):matches("^%d") end)
test("gt", function(t) expect(1):gt(2) end)
test("compare types", function(t) expect(1):lt("2") end)
test("label", function(t) expect(5, "the count"):eq(6) end)
)lua");
    expectPass("pass");
    expectFail("eq", "expected \"b\", got \"a\"");
    expectFail("eq tables", "expected { 1, x = 3 }, got { 1, x = 2 }");
    expectFail("ne", "expected a value other than { 1 }");
    expectFail("truthy", "expected a truthy value, got nil");
    expectFail("falsy", "expected a falsy value, got \"s\"");
    expectFail("near", "expected 1 within 0.5 of 2");
    expectFail("near type", ":near: expected a number, got \"1\"");
    expectFail("contains", "expected \"abc\" to contain \"x\"");
    expectFail("contains table", "expected { 1, 2 } to contain 3");
    expectFail("matches", "expected \"abc\" to match \"^%d\"");
    expectFail("gt", "expected 1 > 2");
    expectFail("compare types", "expected 1 < \"2\": not comparable");
    expectFail("label", "the count: expected 6, got 5");
}

TEST_F(UitestLuaTest, VisibleAndHidden) {
    loadOk(counterApp, R"lua(
test("pass", function(t)
    expect("inc"):visible()
    expect("late"):hidden()
    s.shown = true
    expect("late"):visible()
    expect(late):visible()
    s.shown = false
    expect("late"):hidden()
end)
test("visible fails", function(t)
    expect("late"):visible(100)
end)
test("hidden fails", function(t)
    expect("inc"):hidden(100)
end)
)lua");
    expectPass("pass");
    expectFail("visible fails", "element 'late' is not on screen after 1");
    expectFail("hidden fails", "element 'inc' is still on screen after 1");
}

TEST_F(UitestLuaTest, ScrollAndDrag) {
    loadOk(R"lua(
s = state { y = 0, v = 0 }
return Column {
    ScrollView { id = "view", width = 300, height = 200, spacing = 0, contentY = bind(s, "y"),
                 Spacer { height = 2000 } },
    Slider { id = "slider", value = bind(s, "v"), width = 200, hovered = false },
}
)lua",
           R"lua(
test("scroll", function(t)
    t:scroll("view", 3)
    t:waitUntil(function() return s.y > 0 end, 1000)
    local y = s.y
    t:scroll("view", -1)
    t:waitUntil(function() return s.y < y end, 1000)
end)
test("drag", function(t)
    local r = t:rect("slider")
    t:drag("slider", { dx = r.width - 4 }, { x = 2 })
    expect(s.v):gt(0.8)
end)
test("hover", function(t)
    expect(slider.hovered):eq(false)
    t:hover("slider")
    expect(slider.hovered):eq(true)
end)
)lua");
    expectPass("scroll");
    expectPass("hover"); // before the drag leaves the mouse on the slider
    expectPass("drag");
}

TEST_F(UitestLuaTest, TestFileGlobalsStayInTheFile) {
    loadOk("appValue = 7\nreturn Column { Button { id = 'inc', text = 'x' } }", R"lua(
fileValue = 3
test("names", function(t)
    expect(appValue):eq(7)        -- an app global
    expect(inc):ne(nil)           -- an app-level id
    expect(ui):ne(nil)
    expect(fileValue):eq(3)
end)
)lua");
    expectPass("names");
    EXPECT_EQ(eval("rawget(ui.env, 'fileValue')"), "nil");
}

TEST_F(UitestLuaTest, MouseReleasedWhenATestEndsHoldingIt) {
    loadOk("return Column {}", R"lua(
test("holds", function(t)
    t:frames()
    ui.native.injectMouse(10, 10, true)
    t.mouseX, t.mouseY, t.mouseDown = 10, 10, true -- as a press the test didn't release
    t:frames()
    error("boom")
end)
)lua");
    expectFail("holds", "boom");
    m_h->renderFrame("root");
    EXPECT_FALSE(ImGui::GetIO().MouseDown[0]);
}

// t:quit asks the runner for the app's end ("quit"), once per test, and the test goes on.
TEST_F(UitestLuaTest, Quit) {
    loadOk(counterApp, R"lua(
local seen = {}
onQuit(function() seen[#seen + 1] = "a" end)
onQuit(function() seen[#seen + 1] = "b" end)
test("quits", function(t)
    t:quit()
    expect(seen):eq({ "a", "b" })
    t:click("inc")
    expect(s.count):eq(1)
end)
test("quits again", function(t)
    t:quit()
    expect(seen):eq({ "a", "b", "a", "b" })
end)
test("twice", function(t)
    t:quit()
    t:quit() -- the second
end)
test("from a timer", function(t)
    local ok, err
    ui.setTimeout(function() ok, err = pcall(t.quit, t) end, 10)
    t:wait(20)
    expect(ok):eq(false)
    expect(tostring(err)):contains("t:quit: call it from the test function itself")
    expect(seen):eq({})
end)
)lua");
    expectPass("from a timer");
    expectPass("quits");
    EXPECT_EQ(eval("require('uitest').lastAction.label"), R"(click "inc")");
    expectPass("quits again"); // the same state here: once is per test, not per state
    EXPECT_EQ(eval("require('uitest').lastAction.label"), "quit");
    expectFail("twice", at("-- the second") + "t:quit: the app has quit in this test already (an app quits once)");
}

// Every action records itself (uitest.lastAction, uitest.pointer) for a runner that shows it, the watch mode.
TEST_F(UitestLuaTest, ActionsAreRecorded) {
    loadOk(counterApp, R"lua(
test("click", function(t) t:frames(2); t:click("inc") end)
test("type", function(t) t:frames(2); t:type("nameField", "Ann") end)
test("type focused", function(t) t:type("x") end)
test("press", function(t) t:press("Ctrl+A") end)
test("fill", function(t) t:frames(2); t:fill("nameField", "Bo") end)
test("drag", function(t) t:frames(2); t:drag("inc", { dx = 10, dy = -5 }) end)
test("scroll", function(t) t:frames(2); t:scroll("inc", 2) end)
test("hover", function(t) t:frames(2); t:hover(inc) end)
)lua");
    const auto label = [&] { return eval("require('uitest').lastAction.label"); };
    EXPECT_EQ(eval("require('uitest').lastAction"), "nil");
    expectPass("click");
    EXPECT_EQ(label(), R"(click "inc")");
    EXPECT_EQ(eval("require('uitest').lastAction.kind"), "click");
    EXPECT_EQ(eval("require('uitest').lastAction.target"), R"("inc")");
    EXPECT_EQ(eval("require('uitest').lastAction.rect.width > 0"), "true");
    // The point is the rect's center, in window pixels (the dp scale is 1 here).
    EXPECT_EQ(eval("(function(a) return math.abs(a.x - (a.rect.x + a.rect.width / 2)) < 1e-6 end)("
                   "require('uitest').lastAction)"),
              "true");
    EXPECT_EQ(eval("require('uitest').pointer.down"), "false");
    const std::string seq = eval("require('uitest').lastAction.seq");
    expectPass("type");
    EXPECT_EQ(label(), R"(type "Ann" into "nameField")");
    EXPECT_NE(eval("require('uitest').lastAction.seq"), seq);
    expectPass("type focused");
    EXPECT_EQ(label(), R"(type "x")");
    EXPECT_EQ(eval("require('uitest').lastAction.rect"), "nil");
    expectPass("press");
    EXPECT_EQ(label(), "press Ctrl+A");
    expectPass("fill");
    EXPECT_EQ(label(), R"(fill "nameField" with "Bo")"); // its click and Ctrl+A aren't actions of their own
    expectPass("drag");
    EXPECT_EQ(label(), R"(drag "inc" to (+10, -5))");
    EXPECT_EQ(eval("(function(a) return a.toX - a.x end)(require('uitest').lastAction)"), "10.0");
    expectPass("scroll");
    EXPECT_EQ(label(), R"(scroll 2 over "inc")");
    expectPass("hover");
    EXPECT_EQ(label(), R"(hover "inc")"); // an element by its id
}

// uitest.holdActions: each action is handed to the runner ("action") once its target is found, before any input.
TEST_F(UitestLuaTest, HeldActionsStepBeforeTheirInput) {
    loadOk(counterApp, R"lua(
test("two", function(t)
    t:frames(2)
    t:click("inc")
    t:press("Tab")
end)
)lua");
    ASSERT_EQ(m_h->run("require('uitest').holdActions = true; require('uitest').start('two')"), "");
    lua::State* state = m_h->state();
    std::vector<std::string> actions;
    std::string kind;
    for (int i = 0; i < 1000 && kind != "pass" && kind != "fail"; ++i) {
        ASSERT_EQ(m_h->run("_G.__kind, _G.__arg = require('uitest').step()"), "");
        lua::getglobal(state, "__kind");
        kind = lua::toStringAny(state, -1);
        lua::getglobal(state, "__arg");
        const double number = lua::isnumber(state, -1) ? lua::tonumber(state, -1) : 0.0;
        lua::pop(state, 2);
        if (kind == "action") {
            actions.push_back(eval("require('uitest').lastAction.label"));
            // Nothing injected yet: the click hasn't counted.
            if (actions.size() == 1) EXPECT_EQ(eval("s.count"), "0");
        } else if (kind == "frames") {
            m_h->renderFrames("root", static_cast<int>(number));
        }
    }
    EXPECT_EQ(kind, "pass");
    EXPECT_EQ(actions, (std::vector<std::string>{R"(click "inc")", "press Tab"}));
    EXPECT_EQ(eval("s.count"), "1");
}

TEST_F(UitestLuaTest, Queries) {
    loadOk(counterApp, R"lua(
test("click by text", function(t)
    t:click({ text = "Add" })
    expect(s.count):eq(1)
    expect(t:find({ type = "TextField" })):eq(nameField)
    expect(t:find({ text = "Late", hidden = true }).id):eq("late") -- the If's child, not shown
    s.shown = true
    t:click({ type = "Button", text = "Late" }) -- waited for
    expect(s.count):eq(11)
    expect(#t:findAll({ type = "Button" })):eq(2)
    expect(t:count({ type = "Button", within = { type = "Column" } })):eq(2)
end)
test("off screen", function(t)
    t:click({ text = "Late" }) -- off screen line
end)
test("index past the matches", function(t)
    t:click({ type = "Button", index = 2 })
end)
test("within names nothing", function(t)
    t:click({ text = "Add", within = "nope" })
end)
test("still on screen", function(t)
    expect({ text = "Add" }):hidden(0)
end)
test("unknown key", function(t)
    t:click({ txt = "Add" })
end)
test("no criteria", function(t)
    t:click({ index = 1 })
end)
test("has takes no index", function(t)
    t:click({ has = { text = "Add", index = 1 } })
end)
test("findAll takes no index", function(t)
    t:findAll({ type = "Button", index = 1 })
end)
)lua");
    EXPECT_EQ(expectFail("off screen", "off screen"),
              at("off screen line") + "t:click: no element on screen matches { text = \"Late\" } after 1000 ms (1 off "
                                      "screen do: Button#late \"Late\"; hidden = true finds them)");
    expectFail("index past the matches",
               "t:click: index = 2, but 1 element matches { index = 2, type = \"Button\" } after 1000 ms: Button#inc "
               "\"Add\"");
    expectFail("within names nothing",
               "t:click: within \"nope\": no app-level element has the id \"nope\" after 1000 ms");
    expectFail("still on screen",
               "Button#inc \"Add\", which { text = \"Add\" } picks, is on screen (still after ");
    expectFail("unknown key", "t:click: unknown query key \"txt\"");
    expectFail("no criteria", "t:click: a query needs one of type, id, text, textContains, within, has or where");
    expectFail("has takes no index", "t:click: has: a `has` query takes no index");
    expectFail("findAll takes no index", "t:findAll: index picks one element");
    expectPass("click by text"); // last: it shows the If's button
}

// A NavigationSuite's `content` is searched as its children are, after the destinations.
TEST_F(UitestLuaTest, QueriesFindATablesCells) {
    loadOk(R"lua(
s = state { removed = "" }
files = {}
for i, name in ipairs { "h", "b", "e", "a", "g", "c", "f", "d" } do files[i] = { name = name } end
return Table { id = "files_list", rows = files, sortColumn = 1, key = function(f) return f end, columns = { { title = "Name", key = "name" },
    { title = "", cell = function(f)
        return Button { "Remove " .. f.name, onClicked = function() s.removed = f.name end } end } } }
)lua",
           R"lua(
test("cells", function(t)
    t:frames(2) -- the first only measures the card
    expect(t:count({ type = "Button", within = "files_list" })):eq(8)
    -- In the order they are shown, however the rows are kept.
    for i, name in ipairs { "a", "b", "c", "d", "e", "f", "g", "h" } do
        expect(t:text({ type = "Button", within = "files_list", index = i })):eq("Remove " .. name)
    end
    t:click({ text = "Remove b" })
    expect(s.removed):eq("b")
end)
)lua");
    expectPass("cells");
}

TEST_F(UitestLuaTest, QueriesFindANavigationSuitesContent) {
    loadOk(R"lua(
s = state { saved = 0 }
return NavigationSuite { id = "suite",
    content = Column { Text { "Page one" }, Button { "Save", onClicked = function() s.saved = s.saved + 1 end } },
    NavigationItem { "Home", icon = "home" }, NavigationItem { "Page one", icon = "list" } }
)lua",
           R"lua(
test("content", function(t)
    t:click({ text = "Save" })
    expect(s.saved):eq(1)
    expect(t:count({ type = "Text", within = "suite" })):eq(1)
    expect(t:find({ text = "Page one", index = 1 }).__type):eq("NavigationItem")
    expect(t:find({ text = "Page one", index = 2 }).__type):eq("Text")
end)
)lua");
    expectPass("content");
}

// What a test that failed in `during` held is let go of, as the mouse button is: the finger, and what another program
// dragged over the window (the watch mode's window shows the app on, and the next test runs in it).
TEST_F(UitestLuaTest, AFailureDuringADragOrADropLetsGo) {
    loadOk(R"lua(
return Box { id = "target", width = 200, height = 100, dropHovered = false, onDropped = function() dropped = true end }
)lua",
           R"lua(
test("finger", function(t)
    t:drag("target", { dx = 20, dy = 0 }, { touch = true, during = function()
        expect(#ui.native.touches()):eq(1)
        expect(1):eq(2)
    end })
end)
test("drop", function(t)
    t:drop("target", { text = "x" }, { during = function()
        expect(t:find("target").dropHovered):eq(true)
        expect(1):eq(2)
    end })
end)
)lua");
    expectFail("finger", "expected 2, got 1");
    m_h->renderFrames("root", 2);
    EXPECT_EQ(eval("#ui.native.touches()"), "0");
    EXPECT_FALSE(ImGui::GetIO().MouseDown[0]);
    expectFail("drop", "expected 2, got 1");
    m_h->renderFrames("root", 2);
    EXPECT_EQ(eval("target.dropHovered"), "false");
    EXPECT_EQ(eval("dropped"), "nil");
}

} // namespace
