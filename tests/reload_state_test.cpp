// State across a hot reload: the plain data of `state {}` tables is carried from the old Lua state to the new one
// (imlui.lua.carried_states, the DSL's "States across a hot reload"), matched by script and order, or by name; type
// changes, keys dropped from the initial values, values that aren't plain data and the states made after the load
// start fresh; ui.reload{ fresh = true } skips it once; a failed reload keeps the old state's values.
#include <gtest/gtest.h>

import std;

import imlui.test.headless_frame;

using namespace imlui;

namespace {

class ReloadStateTest : public ::testing::Test {
protected:
    /// Loads `code` as a hot reload does (the first one starts the harness), then renders a frame: the load ends.
    void load(std::string_view code) {
        ASSERT_EQ(m_h.reload(std::string{code} + "\nroot = Column {}"), "");
        m_h.renderFrame("root");
    }
    void check(std::string_view code) { EXPECT_EQ(m_h.run(code), ""); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

TEST_F(ReloadStateTest, UnnamedStatesMatchByOrder) {
    const std::string script = "a = state { count = 0 }\nb = state { text = '' }\nc = state()";
    load(script);
    check("a.count = 5; b.text = 'typed'; c.picked = true");
    load(script);
    check("assert(a.count == 5, a.count); assert(b.text == 'typed', b.text); assert(c.picked == true)");
    // Again: the values carried are the new state's, remembered for the next reload too.
    check("a.count = a.count + 1");
    load(script);
    check("assert(a.count == 6, a.count)");
}

TEST_F(ReloadStateTest, NamedStatesSurviveReorderingAndNewStates) {
    load("first = state('first', { n = 0 })\nsecond = state('second', { n = 0 })");
    check("first.n = 1; second.n = 2");
    // A new unnamed state in front, and the named ones swapped: each finds its own predecessor.
    load("extra = state { n = 0 }\nsecond = state('second', { n = 0 })\nfirst = state('first', { n = 0 })");
    check("assert(first.n == 1, first.n); assert(second.n == 2, second.n); assert(extra.n == 0)");
}

TEST_F(ReloadStateTest, UnnamedOrderCountsPerScript) {
    // A state made by another script (a component's file) doesn't shift the main script's order.
    const std::string other = "local make = load('local s = state { v = 0 }; return s', '@app:/Other.lua', 't', ui.env)\n";
    load(other + "a = state { v = 0 }\nb = state { v = 0 }");
    check("a.v = 1; b.v = 2");
    load(other + "o = make()\na = state { v = 0 }\no2 = make()\nb = state { v = 0 }");
    check("assert(a.v == 1, a.v); assert(b.v == 2, b.v); assert(o.v == 0 and o2.v == 0)");
}

TEST_F(ReloadStateTest, ADuplicateNameStartsFresh) {
    load("x = state('dup', { v = 0 })\ny = state('dup', { v = 0 })");
    check("x.v = 1; y.v = 2");
    load("x = state('dup', { v = 0 })\ny = state('dup', { v = 0 })");
    check("assert(x.v == 1, x.v); assert(y.v == 0, y.v)");
}

TEST_F(ReloadStateTest, KeysFollowTheNewInitialValues) {
    load("s = state { kept = 0, retyped = 0, removed = 1, nilled = 'init' }");
    check("s.kept = 5; s.retyped = 5; s.removed = 5; s.nilled = nil; s.gained = 'runtime'");
    load("s = state { kept = 0, retyped = 'text', nilled = 'init', added = true }");
    check(R"(
        assert(s.kept == 5, 'kept')
        assert(s.retyped == 'text', 'a key whose type changed starts from its initial value')
        assert(s.removed == nil, 'a key no longer in the initial values is dropped')
        assert(s.nilled == 'init', 'a key cleared at runtime starts from its initial value')
        assert(s.gained == 'runtime', 'a key gained at runtime is carried')
        assert(s.added == true, 'a new key has its initial value'))");
}

// The type rule is about the script's initial value, not the value at runtime: a placeholder (`false`, `0`, `""`) that
// the app replaces with a value of another type is carried while the initial value keeps its type.
TEST_F(ReloadStateTest, APlaceholderReplacedByAnotherTypeIsCarried) {
    const std::string script = "s = state { selected = false, count = 0, label = '' }";
    load(script);
    check("s.selected = 730; s.count = 'many'; s.label = { 'a', 'b' }");
    load(script);
    check(R"(
        assert(s.selected == 730, tostring(s.selected))
        assert(s.count == 'many', tostring(s.count))
        assert(type(s.label) == 'table' and s.label[2] == 'b', 'a table that replaced a string'))");
    // Changing the initial value's type in the script still starts the key fresh.
    load("s = state { selected = 0, count = 0, label = '' }");
    check("assert(s.selected == 0, tostring(s.selected)); assert(s.count == 'many')");
}

TEST_F(ReloadStateTest, NestedPlainTablesCarryWhole) {
    load("s = state { todos = {}, pos = { x = 0, y = 0 } }");
    check("s.todos = { { text = 'a', done = false }, { text = 'b', done = true, tags = { 'x', 'y' } } }\n"
          "s.pos = { x = 1.5, y = -2 }");
    // The new initial value of a table key doesn't merge into the old table: the old one is taken whole.
    load("s = state { todos = { { text = 'seed' } }, pos = { x = 0, y = 0, z = 0 } }");
    check(R"(
        assert(#s.todos == 2 and s.todos[1].text == 'a' and s.todos[2].done == true)
        assert(s.todos[2].tags[2] == 'y')
        assert(s.pos.x == 1.5 and s.pos.y == -2 and s.pos.z == nil)
        assert(math.type(s.pos.y) == 'integer'))");
}

TEST_F(ReloadStateTest, ValuesThatArentPlainDataStartFresh) {
    load("s = state { fn = false, meta = false, cyc = false, deep = false, el = false, ok = 0 }");
    check(R"(
        s.fn = function() end
        s.meta = setmetatable({}, {})
        local c = {}; c.self = c; s.cyc = c
        s.deep = { inner = { f = print } }
        s.el = Column {}
        s.ok = 1
        s.gainedFn = print)");
    load("s = state { fn = false, meta = false, cyc = false, deep = false, el = false, ok = 0 }");
    check(R"(
        assert(s.fn == false and s.meta == false and s.cyc == false and s.deep == false and s.el == false)
        assert(s.ok == 1)
        assert(s.gainedFn == nil))");
}

TEST_F(ReloadStateTest, StatesMadeAfterTheLoadArentCarried) {
    load("a = state { v = 0 }");
    check("late = state { v = 0 }; late.v = 9; a.v = 1"); // after the first frame: not the load's
    load("a = state { v = 0 }\nlate = state { v = 0 }");
    check("assert(a.v == 1); assert(late.v == 0, late.v)");
}

TEST_F(ReloadStateTest, FreshReloadStartsFromTheInitialValues) {
    const std::string script = "a = state { v = 0 }\nn = state('n', { v = 0 })";
    load(script);
    check("a.v = 1; n.v = 1; ui.reload { fresh = true }");
    load(script);
    check("assert(a.v == 0 and n.v == 0)");
    // Once: the next reload carries again.
    check("a.v = 2");
    load(script);
    check("assert(a.v == 2)");
    EXPECT_NE(m_h.run("ui.reload(true)").find("reload: an options table expected"), std::string::npos);
}

// A fresh reload that fails doesn't use the request up: the old state runs on, and the next load is still fresh.
TEST_F(ReloadStateTest, AFailedFreshReloadStaysFresh) {
    const std::string script = "a = state { v = 0 }";
    load(script);
    check("a.v = 1; ui.reload { fresh = true }");
    EXPECT_NE(m_h.reload(script + "\nerror('broken')"), "");
    check("assert(a.v == 1)"); // the old state runs on
    load(script);
    check("assert(a.v == 0, a.v)");
}

TEST_F(ReloadStateTest, AFailedReloadKeepsTheOldValues) {
    const std::string script = "a = state { v = 0 }";
    load(script);
    check("a.v = 3");
    EXPECT_NE(m_h.reload(script + "\nerror('broken')"), "");
    check("assert(a.v == 3)"); // the old state runs on
    check("a.v = 4");
    load(script);
    check("assert(a.v == 4, a.v)");
}

TEST_F(ReloadStateTest, ThemeStateIsCarriedToo) {
    const std::string script = "t = themeState('theme', { dark = true })";
    load(script);
    check("t.dark = false");
    load(script);
    check("assert(t.dark == false, 'carried')");
    check("assert(ui.__theme.dark == false, 'applied as the theme')");
}

TEST_F(ReloadStateTest, ANameMustNotBeEmpty) {
    EXPECT_NE(m_h.run("state('', {})").find("state: a state's name must not be empty"), std::string::npos);
}

} // namespace
