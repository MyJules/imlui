// Tests for the lua wrapper (Lua compiled as C++: errors are C++ exceptions), lua.stack_guard, imlui.lua.errors and
// imlui.lua.value.
#include <gtest/gtest.h>

import std;

import lua;
import lua.stack_guard;
import imlui.lua.errors;
import imlui.lua.value;

using namespace imlui;

namespace {

class LuaWrapperTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_state = lua::newstate();
        lua::openlibs(m_state);
        luaui::clearErrors();
    }

    void TearDown() override {
        lua::close(m_state);
        luaui::clearErrors();
    }

    /// Compiles `code` and pushes the resulting chunk (a function).
    void load(std::string_view code) {
        ASSERT_EQ(lua::loadbuffer(m_state, code, "=test"), lua::ok) << lua::tostring(m_state, -1);
    }

    /// Runs `code` and leaves its first result on the stack.
    void run(std::string_view code) {
        load(code);
        ASSERT_EQ(lua::pcall(m_state, 0, 1, 0), lua::ok) << lua::tostring(m_state, -1);
    }

    lua::State* m_state = nullptr;
};

bool contains(std::string_view text, std::string_view part) { return text.find(part) != std::string_view::npos; }

} // namespace

// ------------------------------------------------------------------ Lua errors are C++ exceptions

namespace {

/// Sets `*flag` when destroyed.
struct SetOnDestroy {
    bool* flag;
    explicit SetOnDestroy(bool* f) : flag{f} {}
    ~SetOnDestroy() { *flag = true; }
    SetOnDestroy(const SetOnDestroy&) = delete;
    SetOnDestroy& operator=(const SetOnDestroy&) = delete;
};

bool destroyed = false;

/// A C function with a live C++ object (a std::string too) that raises a Lua error.
int raiseWithLiveObject(lua::State* state) {
    const SetOnDestroy guard{&destroyed};
    const std::string message = "raised with " + std::string{"a live object"};
    lua::error(state, message);
}

/// Arg 1: a function. Calls it unprotected, with a live C++ object in this frame.
int callWithLiveObject(lua::State* state) {
    const SetOnDestroy guard{&destroyed};
    lua::pushvalue(state, 1);
    lua::call(state, 0, 0);
    return 0;
}

int throwBadAlloc(lua::State*) { throw std::bad_alloc{}; }

/// Raises after pushing values under a StackGuard: the guard must leave the error value on top.
int raiseUnderStackGuard(lua::State* state) {
    const lua::StackGuard guard{state};
    lua::pushinteger(state, 1);
    lua::pushinteger(state, 2);
    lua::error(state, "raised under a guard");
}

} // namespace

// The property this build exists for: a Lua error unwinds a C function's frame like a C++ exception, running the
// destructors of its live objects, and the protected call still gets the error message.
TEST_F(LuaWrapperTest, ALuaErrorRunsTheDestructorsOfTheFramesItUnwinds) {
    destroyed = false;
    lua::pushcfunction(m_state, &raiseWithLiveObject);
    ASSERT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_TRUE(destroyed);
    EXPECT_EQ(lua::tostring(m_state, -1), "raised with a live object");
}

// Through Lua frames too: C function -> Lua function -> C function that raises; both C frames are unwound.
TEST_F(LuaWrapperTest, ALuaErrorUnwindsCFramesAcrossLuaFrames) {
    destroyed = false;
    lua::pushcfunction(m_state, &raiseWithLiveObject);
    lua::setglobal(m_state, "raiser");
    lua::pushcfunction(m_state, &callWithLiveObject);
    load("raiser()");
    ASSERT_NE(lua::pcall(m_state, 1, 0, 0), lua::ok);
    EXPECT_TRUE(destroyed);
    EXPECT_EQ(lua::tostring(m_state, -1), "raised with a live object");
}

// C++ code can see the error pass as lua::Raised (and must rethrow it).
TEST_F(LuaWrapperTest, ALuaErrorIsRaisedThroughCxx) {
    lua::pushcfunction(m_state, [](lua::State* state) -> int {
        try {
            lua::error(state, "boom");
        } catch (const lua::Raised&) {
            lua::pushboolean(state, true);
            lua::setglobal(state, "seen");
            throw;
        }
    });
    ASSERT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_EQ(lua::tostring(m_state, -1), "boom");
    lua::getglobal(m_state, "seen");
    EXPECT_TRUE(lua::toboolean(m_state, -1));
}

// A std::bad_alloc that reaches a protected call is a Lua memory error, with Lua's own message.
TEST_F(LuaWrapperTest, BadAllocUnderAProtectedCallIsAMemoryError) {
    lua::pushcfunction(m_state, &throwBadAlloc);
    EXPECT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_EQ(lua::tostring(m_state, -1), "not enough memory");
    load("return pcall(...)"); // from Lua as well
    lua::pushcfunction(m_state, &throwBadAlloc);
    ASSERT_EQ(lua::pcall(m_state, 1, 2, 0), lua::ok);
    EXPECT_FALSE(lua::toboolean(m_state, -2));
    EXPECT_EQ(lua::tostring(m_state, -1), "not enough memory");
}

// Lua 5.5's coroutine.close() of the running coroutine throws to the coroutine's outermost protected call (its
// resume), past the pcall in between: the error carries its target, and the inner try block rethrows it.
TEST_F(LuaWrapperTest, ACoroutineClosingItselfUnwindsToItsResume) {
    run(R"(
        local log = {}
        local co = coroutine.create(function()
            local ok = pcall(function()
                local x <close> = setmetatable({}, { __close = function() log[#log + 1] = "closed" end })
                coroutine.close()
                log[#log + 1] = "after close"
            end)
            log[#log + 1] = "after pcall " .. tostring(ok)
        end)
        local resumed = coroutine.resume(co)
        return tostring(resumed) .. " " .. coroutine.status(co) .. " " .. table.concat(log, ","))");
    EXPECT_EQ(lua::tostring(m_state, -1), "true dead closed");
}

// catchCxx turns a C++ exception into a Lua error with its message, and lets a Lua error raised inside pass.
TEST_F(LuaWrapperTest, CatchCxxConvertsCxxExceptionsAndPassesLuaErrors) {
    lua::pushcfunction(m_state, [](lua::State* state) -> int {
        return luaui::catchCxx(state, []() -> int { throw std::runtime_error{"bad"}; }, "where", ".detail");
    });
    ASSERT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_EQ(lua::tostring(m_state, -1), "where.detail: bad");
    lua::pushcfunction(m_state, [](lua::State* state) -> int {
        return luaui::catchCxx(state, [state]() -> int { lua::error(state, "a Lua error"); }, "where");
    });
    ASSERT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_EQ(lua::tostring(m_state, -1), "a Lua error");
}

// ------------------------------------------------------------------ StackGuard

TEST_F(LuaWrapperTest, StackGuardRestoresTop) {
    lua::pushinteger(m_state, 1);
    int top = lua::gettop(m_state);
    {
        lua::StackGuard guard{m_state};
        lua::pushinteger(m_state, 2);
        lua::pushstring(m_state, "x");
        lua::newtable(m_state);
        EXPECT_EQ(lua::gettop(m_state), top + 3);
    }
    EXPECT_EQ(lua::gettop(m_state), top);
    EXPECT_EQ(lua::tointeger(m_state, -1), 1);
}

TEST_F(LuaWrapperTest, StackGuardsNest) {
    lua::StackGuard outer{m_state};
    lua::pushnil(m_state);
    {
        lua::StackGuard inner{m_state};
        lua::pushnil(m_state);
        lua::pushnil(m_state);
    }
    EXPECT_EQ(lua::gettop(m_state), 1);
}

// A Lua error unwinding a StackGuard leaves the stack alone: its message stays on top for the protected call.
TEST_F(LuaWrapperTest, StackGuardKeepsTheErrorOfALuaErrorThatUnwindsIt) {
    lua::pushcfunction(m_state, &raiseUnderStackGuard);
    ASSERT_NE(lua::pcall(m_state, 0, 0, 0), lua::ok);
    EXPECT_EQ(lua::tostring(m_state, -1), "raised under a guard");
}

// ------------------------------------------------------------------ safeCall

TEST_F(LuaWrapperTest, SafeCallSuccessLeavesResults) {
    load("return 10, 20");
    int top = lua::gettop(m_state) - 1;
    EXPECT_TRUE(luaui::safeCall(m_state, 0, 2));
    EXPECT_EQ(lua::gettop(m_state), top + 2);
    EXPECT_EQ(lua::tointeger(m_state, -2), 10);
    EXPECT_EQ(lua::tointeger(m_state, -1), 20);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LuaWrapperTest, SafeCallPassesArguments) {
    load("local a, b = ...; return a .. b");
    lua::pushstring(m_state, "foo");
    lua::pushstring(m_state, "bar");
    EXPECT_TRUE(luaui::safeCall(m_state, 2, 1));
    EXPECT_EQ(lua::tostring(m_state, -1), "foobar");
}

TEST_F(LuaWrapperTest, SafeCallFailureReportsErrorWithTraceback) {
    lua::pushstring(m_state, "below");
    int top = lua::gettop(m_state);
    load("local function inner() error('it broke') end inner()");
    lua::pushinteger(m_state, 1); // an argument, consumed by the call too
    EXPECT_FALSE(luaui::safeCall(m_state, 1, 3));
    // On failure nothing is left: not the function, its arguments or results.
    EXPECT_EQ(lua::gettop(m_state), top);
    EXPECT_EQ(lua::tostring(m_state, -1), "below");
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(contains(luaui::errors()[0], "it broke")) << luaui::errors()[0];
    EXPECT_TRUE(contains(luaui::errors()[0], "stack traceback")) << luaui::errors()[0];
}

TEST_F(LuaWrapperTest, SafeCallWithNonStringError) {
    load("error({})");
    EXPECT_FALSE(luaui::safeCall(m_state, 0, 0));
    EXPECT_EQ(lua::gettop(m_state), 0);
    ASSERT_EQ(luaui::errors().size(), 1u);
    EXPECT_TRUE(contains(luaui::errors()[0], "table")) << luaui::errors()[0];
}

// ------------------------------------------------------------------ errors

TEST_F(LuaWrapperTest, ReportErrorDeduplicates) {
    luaui::reportError("same");
    luaui::reportError("same");
    luaui::reportError("other");
    ASSERT_EQ(luaui::errors().size(), 2u);
    EXPECT_EQ(luaui::errors()[0], "same");
    EXPECT_EQ(luaui::errors()[1], "other");
    luaui::clearErrors();
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(LuaWrapperTest, ReportErrorKeepsNewest32) {
    for (int i = 0; i < 40; ++i) luaui::reportError("error " + std::to_string(i));
    ASSERT_EQ(luaui::errors().size(), 32u);
    EXPECT_EQ(luaui::errors().front(), "error 8");
    EXPECT_EQ(luaui::errors().back(), "error 39");
}

// ------------------------------------------------------------------ Type

TEST_F(LuaWrapperTest, TypeEnumMatchesValues) {
    run("return { nilValue = nil, b = true, n = 1.5, s = 'x', t = {}, f = print, co = coroutine.create(print) }");
    EXPECT_EQ(lua::getfield(m_state, -1, "nilValue"), lua::Type::Nil);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "b"), lua::Type::Boolean);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "n"), lua::Type::Number);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "s"), lua::Type::String);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "t"), lua::Type::Table);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "f"), lua::Type::Function);
    lua::pop(m_state);
    EXPECT_EQ(lua::getfield(m_state, -1, "co"), lua::Type::Thread);
    lua::pop(m_state);

    lua::pushlightuserdata(m_state, m_state);
    EXPECT_EQ(lua::type(m_state, -1), lua::Type::LightUserData);
    lua::pop(m_state);
    EXPECT_EQ(lua::type(m_state, lua::gettop(m_state) + 1), lua::Type::None);
}

TEST_F(LuaWrapperTest, TypeEnumValuesMatchLuaConstants) {
    EXPECT_EQ(static_cast<int>(lua::Type::None), -1);
    EXPECT_EQ(static_cast<int>(lua::Type::Nil), 0);
    EXPECT_EQ(static_cast<int>(lua::Type::Thread), 8);
}

TEST_F(LuaWrapperTest, GlobalAndRawAccessReturnTypes) {
    run("answer = 42; return { 'first' }");
    EXPECT_EQ(lua::rawgeti(m_state, -1, 1), lua::Type::String);
    EXPECT_EQ(lua::tostring(m_state, -1), "first");
    lua::pop(m_state);
    EXPECT_EQ(lua::rawgeti(m_state, -1, 2), lua::Type::Nil);
    lua::pop(m_state);
    EXPECT_EQ(lua::getglobal(m_state, "answer"), lua::Type::Number);
    EXPECT_EQ(lua::tointeger(m_state, -1), 42);
    lua::pop(m_state);
    EXPECT_EQ(lua::getglobal(m_state, "missing"), lua::Type::Nil);
}

TEST_F(LuaWrapperTest, TypeNameAndToStringAny) {
    run("return setmetatable({}, { __tostring = function() return 'custom' end })");
    EXPECT_STREQ(lua::typeName(m_state, -1), "table");
    int top = lua::gettop(m_state);
    EXPECT_EQ(lua::toStringAny(m_state, -1), "custom");
    EXPECT_EQ(lua::gettop(m_state), top);
    lua::pushboolean(m_state, true);
    EXPECT_EQ(lua::toStringAny(m_state, -1), "true");
}

// ------------------------------------------------------------------ state memory

// newstate()'s pool: blocks of every size class and past it, grown, shrunk and moved between classes and the C heap
// (strings, a table's array and hash parts, garbage collected and reused) keep their contents.
TEST_F(LuaWrapperTest, StateMemoryKeepsValuesAcrossSizesAndReuse) {
    run(R"(
        for round = 1, 3 do
            local strings, t = {}, {}
            for n = 1, 700, 7 do strings[#strings + 1] = string.rep(string.char(65 + n % 26), n) end
            for i = 1, 3000 do t[i] = i; t["k" .. i] = i end   -- both parts grow through every size
            for i = 1, 3000, 2 do t[i] = nil; t["k" .. i] = nil end
            collectgarbage()
            for i = 2, 3000, 2 do assert(t[i] == i and t["k" .. i] == i, "table " .. i) end
            for i, s in ipairs(strings) do
                local n = 1 + (i - 1) * 7
                assert(#s == n and s == string.rep(string.char(65 + n % 26), n), "string " .. n)
            end
        end
        return true)");
    EXPECT_TRUE(lua::toboolean(m_state, -1));
}

TEST_F(LuaWrapperTest, ReserveHashKeepsTheTable) {
    run("return { 1, 2, a = 'x', b = 'y' }");
    lua::reservehash(m_state, -1, 5);
    lua::reservehash(m_state, -1, 0);
    for (const char* k : {"c", "d", "e"}) {
        lua::pushcstring(m_state, k);
        lua::setfield(m_state, -2, k);
    }
    lua::setglobal(m_state, "t");
    run(R"(
        local keys = 0
        for _ in pairs(t) do keys = keys + 1 end
        return keys == 7 and t[1] == 1 and t[2] == 2 and t.a == "x" and t.b == "y" and t.c == "c" and t.e == "e")");
    EXPECT_TRUE(lua::toboolean(m_state, -1));
    lua::newtable(m_state); // an empty table (no hash part yet)
    lua::reservehash(m_state, -1, 2);
    EXPECT_EQ(lua::rawlen(m_state, -1), 0);
}

// ------------------------------------------------------------------ Value

TEST_F(LuaWrapperTest, PushValueKinds) {
    luaui::pushValue(m_state, luaui::Value{});
    EXPECT_EQ(lua::type(m_state, -1), lua::Type::Nil);
    luaui::pushValue(m_state, luaui::Value{true});
    EXPECT_EQ(lua::type(m_state, -1), lua::Type::Boolean);
    EXPECT_TRUE(lua::toboolean(m_state, -1));
    luaui::pushValue(m_state, luaui::Value{3.0});
    EXPECT_TRUE(lua::isinteger(m_state, -1));
    EXPECT_EQ(lua::tointeger(m_state, -1), 3);
    luaui::pushValue(m_state, luaui::Value{2.5});
    EXPECT_FALSE(lua::isinteger(m_state, -1));
    EXPECT_DOUBLE_EQ(lua::tonumber(m_state, -1), 2.5);
    luaui::pushValue(m_state, luaui::Value{std::string{"hello"}});
    EXPECT_EQ(lua::tostring(m_state, -1), "hello");
    EXPECT_EQ(lua::gettop(m_state), 5);
}

TEST_F(LuaWrapperTest, IsBindDetectsBindObjects) {
    run("return { yes = { __bind = true }, no = { __bind = false }, plain = {}, str = 'x' }");
    for (const char* key : {"yes", "no", "plain", "str"}) {
        lua::getfield(m_state, -1, key);
        int top = lua::gettop(m_state);
        EXPECT_EQ(luaui::isBind(m_state, -1), std::string_view{key} == "yes") << key;
        EXPECT_EQ(lua::gettop(m_state), top) << key;
        lua::pop(m_state);
    }
}

// rawgetfield reads a field by any C string, a temporary buffer whose bytes change at the same address included (the
// key is found by its bytes, not its address).
TEST_F(LuaWrapperTest, RawGetFieldReadsByTheKeysBytes) {
    run("return { alpha = 1, beta = 2 }");
    std::array<char, 8> key{"alpha"};
    EXPECT_EQ(lua::rawgetfield(m_state, -1, key.data()), lua::Type::Number);
    EXPECT_EQ(lua::tointeger(m_state, -1), 1);
    lua::pop(m_state);
    std::ranges::copy(std::string_view{"beta"}, key.begin());
    key[4] = '\0';
    EXPECT_EQ(lua::rawgetfield(m_state, -1, key.data()), lua::Type::Number);
    EXPECT_EQ(lua::tointeger(m_state, -1), 2);
    lua::pop(m_state);
    EXPECT_EQ(lua::rawgetfield(m_state, -1, "gamma"), lua::Type::Nil); // pushes nil
    EXPECT_EQ(lua::gettop(m_state), 2);
}

// A lua::Key reads its field raw (no __index), in any thread of the state (a coroutine made before the key's first read
// too) and after full collections (its string is kept alive), and in another state with a cache of its own.
lua::Type readKeyed(lua::State* state, int idx) {
    static const lua::Key key{"someKeyedField"};
    return lua::rawget(state, idx, key);
}
int keyedFieldFn(lua::State* state) {
    readKeyed(state, 1);
    return 1;
}

TEST_F(LuaWrapperTest, KeysReadTheirFieldInEveryThreadAndState) {
    lua::pushcfunction(m_state, &keyedFieldFn);
    lua::setglobal(m_state, "keyed");
    run(R"(
        t = setmetatable({ someKeyedField = "here" }, { __index = function() return "meta" end })
        co = coroutine.wrap(function() coroutine.yield(keyed(t)); return keyed(t) end)
        return co())");
    EXPECT_EQ(lua::tostring(m_state, -1), "here"); // first read ever, inside the coroutine
    lua::pop(m_state);
    for (int i = 0; i < 3; ++i) {
        run("collectgarbage(); collectgarbage(); return t");
        EXPECT_EQ(readKeyed(m_state, -1), lua::Type::String);
        EXPECT_EQ(lua::tostring(m_state, -1), "here");
        lua::settop(m_state, 0);
    }
    run("return co()"); // the coroutine again, after the main thread's reads
    EXPECT_EQ(lua::tostring(m_state, -1), "here");
    lua::pop(m_state);
    run("return {}"); // absent: nil
    EXPECT_EQ(readKeyed(m_state, -1), lua::Type::Nil);
    lua::settop(m_state, 0);

    lua::State* other = lua::newstate();
    lua::createtable(other, 0, 1);
    lua::pushcstring(other, "elsewhere");
    lua::setfield(other, -2, "someKeyedField");
    EXPECT_EQ(readKeyed(other, -1), lua::Type::String);
    EXPECT_EQ(lua::tostring(other, -1), "elsewhere");
    lua::close(other);
}

// strid: the same string gives the same id, other strings (and long ones) other ids.
TEST_F(LuaWrapperTest, StringIdsTellStringsApart) {
    run("local long = string.rep('x', 100) return { 'abc', 'abc', 'abd', long, long .. '' , string.rep('x', 101) }");
    std::vector<std::uint64_t> ids;
    for (int i = 1; i <= 6; ++i) {
        lua::rawgeti(m_state, -1, i);
        ids.push_back(lua::strid(m_state, -1));
        lua::pop(m_state);
    }
    EXPECT_EQ(ids[0], ids[1]); // short strings are one object
    EXPECT_NE(ids[0], ids[2]);
    EXPECT_NE(ids[3], ids[5]);
}

// tableStamp reads [1] from the array part (laid out apart from its tags since Lua 5.5) and the string keys from the
// hash part: a write to either changes it, writing the old values back gives the old stamp (the same string objects:
// `keep` holds 'a' while t doesn't, or the generational collector may free it, and the new 'a' would be another one).
TEST_F(LuaWrapperTest, TableStampSeesTheFirstItemAndStringKeys) {
    const auto stamp = [&](std::string_view code) {
        run(code);
        const std::uint64_t s = lua::tableStamp(m_state, -1, 64);
        lua::pop(m_state);
        return s;
    };
    const std::uint64_t first = stamp("keep = 'a'; t = { 'a', 'b', x = 1 }; return t");
    EXPECT_NE(first, 0u);
    EXPECT_EQ(stamp("return t"), first);
    const std::uint64_t item = stamp("t[1] = 'z'; return t");
    EXPECT_NE(item, first);
    EXPECT_NE(stamp("t.x = 2; return t"), item);
    EXPECT_EQ(stamp("t[1] = 'a'; t.x = 1; return t"), first);
    EXPECT_NE(stamp("t[1] = nil; return t"), first);
}

// lastIndex, where a walk over an element's children ends, is the largest positive integer key wherever it lives (the
// array part, the hash part), whatever border `#t` picks; string keys and keys <= 0 don't count. A table with more
// holes past its array part than its values + holeSlack ends at its border.
TEST_F(LuaWrapperTest, LastIndexIsTheLargestIntegerKey) {
    const auto last = [&](std::string_view code) {
        run(code);
        const lua::Integer n = lua::lastIndex(m_state, -1);
        lua::pop(m_state);
        return n;
    };
    EXPECT_EQ(last("return {}"), 0);
    EXPECT_EQ(last("return { x = 1, [0] = 1, [-3] = 1, [1.5] = 1 }"), 0);
    EXPECT_EQ(last("return { 'a', nil, 'b', 'c' }"), 4); // 5.5: #t == 1
    EXPECT_EQ(last("return { nil, nil, 'a', x = 1 }"), 3);
    EXPECT_EQ(last("return { 'a', 'b', nil, nil }"), 2);
    EXPECT_EQ(last("local t = { 'a' }; t[5] = 'b'; t.x = 1; return t"), 5); // [5] in the hash part
    EXPECT_EQ(last("local t = {}; for i = 1, 20 do t[i] = i end; for i = 2, 19 do t[i] = nil end; return t"), 20);
    EXPECT_EQ(last("local t = {}; t[18] = 'a'; return t"), 18); // 17 holes, 1 value: within the slack
    EXPECT_EQ(last("local t = {}; t[19] = 'a'; return t"), 0);  // 18 holes: too sparse, its border (0)
    EXPECT_EQ(last("local t = { 'a' }; t[1000000] = 'b'; return t"), 1);
    run("return { 'a', nil, 'b', x = 1 }");
    const lua::IntKeys keys = lua::intKeys(m_state, -1, true);
    lua::pop(m_state);
    EXPECT_EQ(keys.maxn, 3);
    EXPECT_EQ(keys.count, 2);
    EXPECT_EQ(keys.others, 1);
}

// A state with an allocator of its own (the resource manifest's sandbox) has newstate()'s panic function: an error
// outside every protected call is logged before Lua aborts, instead of Lua's raw lua_newstate leaving none.
TEST(LuaWrapperState, AStateWithAnAllocatorHasThePanicFunction) {
    const lua::Alloc alloc = [](void*, void* ptr, std::size_t, std::size_t nsize) -> void* {
        if (nsize == 0) {
            std::free(ptr);
            return nullptr;
        }
        return std::realloc(ptr, nsize);
    };
    lua::State* own = lua::newstate(alloc, nullptr);
    ASSERT_NE(own, nullptr);
    lua::State* usual = lua::newstate();
    ASSERT_NE(usual, nullptr);
    const lua::CFunction panic = lua::atpanic(own, nullptr);
    EXPECT_NE(panic, nullptr);
    EXPECT_EQ(panic, lua::atpanic(usual, nullptr));
    lua::close(usual);
    lua::close(own);
}

// compactHash (imlui_lua_compacthash: the registry's tables, imlui.types' registry) shrinks a hash part of 64 slots or
// more that holds less than a quarter of them, keeping every key left and the array part; a table that fills its hash
// part, or one too small, is left alone.
TEST_F(LuaWrapperTest, CompactHashShrinksASparseHashPart) {
    run(R"(
        t = { 'a', 'b', 'c' }
        for i = 1, 200 do t['k' .. i] = i end  -- 256 slots
        return t)");
    const lua::Integer arraySize = lua::intKeys(m_state, -1, false).arraySize;
    EXPECT_GE(arraySize, 3);
    EXPECT_FALSE(lua::compactHash(m_state, -1)) << "dense: 200 of 256 slots used";
    lua::pop(m_state);
    run("for i = 11, 200 do t['k' .. i] = nil end return t"); // 10 of 256 used
    EXPECT_EQ(lua::tableStamp(m_state, -1, 128), 0u) << "still 256 slots";
    EXPECT_TRUE(lua::compactHash(m_state, -1));
    EXPECT_NE(lua::tableStamp(m_state, -1, 16), 0u) << "16 slots or fewer now";
    EXPECT_FALSE(lua::compactHash(m_state, -1)) << "under 64 slots: nothing to do";
    lua::pop(m_state);
    run(R"(
        local keys = 0
        for _ in pairs(t) do keys = keys + 1 end
        local ok = keys == 13 and t[1] == 'a' and t[2] == 'b' and t[3] == 'c' and #t == 3
        for i = 1, 10 do ok = ok and t['k' .. i] == i end
        t.more = true -- still a working table
        return ok and t.more and t.k11 == nil)");
    EXPECT_TRUE(lua::toboolean(m_state, -1));
    lua::pop(m_state);
    run("return t");
    const lua::IntKeys keys = lua::intKeys(m_state, -1, true);
    EXPECT_EQ(keys.arraySize, arraySize) << "the array part kept";
    EXPECT_EQ(keys.count, 3);
    EXPECT_EQ(keys.others, 11);
}

// The hidden key (lua::hiddenKey(), a local patch to Lua: ltable.c's luaH_next) holds a value no traversal shows:
// `next`, `pairs` and lua::next skip it, so a script can't read or clear it, and intKeys doesn't count it. A raw read
// finds it, and the collector keeps it as long as the table, in either collector mode.
TEST_F(LuaWrapperTest, TheHiddenKeyIsSkippedByEveryTraversal) {
    for (const char* mode : {"generational", "incremental"}) {
        SCOPED_TRACE(mode);
        run(std::string{"collectgarbage('"} + mode +
            "') t = { 'a', x = 1 } w = setmetatable({}, { __mode = 'v' }) return t");
        const int t = lua::gettop(m_state);
        lua::newtable(m_state); // the hidden value, which only the hidden slot keeps once w lets it go
        lua::getglobal(m_state, "w");
        lua::pushvalue(m_state, -2);
        lua::rawseti(m_state, -2, 1);
        lua::pop(m_state);
        lua::rawsethidden(m_state, t);
        EXPECT_EQ(lua::rawgethidden(m_state, t), lua::Type::Table);
        lua::pop(m_state);
        int keys = 0;
        lua::pushnil(m_state);
        while (lua::next(m_state, t) != 0) {
            ++keys;
            EXPECT_NE(lua::type(m_state, -2), lua::Type::LightUserData);
            lua::pop(m_state);
        }
        EXPECT_EQ(keys, 2);
        EXPECT_EQ(lua::intKeys(m_state, t, true).others, 1);
        lua::pop(m_state);
        run(R"(
            local n = 0
            for k in pairs(t) do n = n + 1 end
            local k1 = next(t)
            local k2 = next(t, k1)
            local ok = n == 2 and next(t, k2) == nil and #t == 1
            for _ = 1, 3 do collectgarbage() end
            for _ = 1, 50 do local garbage = {} collectgarbage('step') end
            return ok and w[1] ~= nil)");
        EXPECT_TRUE(lua::toboolean(m_state, -1));
        lua::pop(m_state);
        run("t = nil collectgarbage() collectgarbage() return w[1] == nil");
        EXPECT_TRUE(lua::toboolean(m_state, -1)) << "the table gone, so is its hidden value";
        lua::pop(m_state);
    }
}

namespace {

/// The block of the userdata `b` (PushUserdataFailsOnceTheCollectorSeparatedIt), and what pushuserdata answered for it
/// from the finalizer of `a`.
void* separatedBlock = nullptr;
int pushedFromFinalizer = -1;

int finalizerPushingB(lua::State* state) {
    pushedFromFinalizer = lua::pushuserdata(state, separatedBlock, 1) ? 1 : 0;
    if (pushedFromFinalizer) lua::pop(state);
    return 0;
}

} // namespace

// lua::pushuserdata (imlui_lua_pushuserdata, with a local patch to Lua: lgc.c's separatetobefnz marks what it
// separates) pushes a userdata from its block while it lives, and no more once the collector found it unreachable: in
// the finalizer of `a`, collected in the same cycle as `b` (made first, so finalized after it), `b` isn't pushed,
// as a weak table's value would read nil. In either collector mode.
TEST_F(LuaWrapperTest, PushUserdataFailsOnceTheCollectorSeparatedIt) {
    for (const char* mode : {"generational", "incremental"}) {
        SCOPED_TRACE(mode);
        run(std::string{"collectgarbage('"} + mode + "') return true");
        lua::pop(m_state);
        separatedBlock = lua::newuserdata(m_state, 16, 1); // b, with a __gc so the collector separates it
        lua::createtable(m_state, 0, 1);
        lua::pushcfunction(m_state, [](lua::State*) { return 0; });
        lua::setfield(m_state, -2, "__gc");
        lua::setmetatable(m_state, -2);
        lua::newtable(m_state); // b's user value
        lua::setiuservalue(m_state, -2, 1);
        lua::setglobal(m_state, "b");
        lua::newuserdata(m_state, 16, 0); // a
        lua::createtable(m_state, 0, 1);
        lua::pushcfunction(m_state, &finalizerPushingB);
        lua::setfield(m_state, -2, "__gc");
        lua::setmetatable(m_state, -2);
        lua::setglobal(m_state, "a");
        run("collectgarbage() collectgarbage() return true");
        lua::pop(m_state);
        ASSERT_TRUE(lua::pushuserdata(m_state, separatedBlock, 1)) << "alive";
        lua::getglobal(m_state, "b");
        EXPECT_TRUE(lua::rawequal(m_state, -1, -2));
        EXPECT_EQ(lua::getiuservalue(m_state, -2, 1), lua::Type::Table);
        lua::pop(m_state, 3);
        pushedFromFinalizer = -1;
        run("a = nil b = nil collectgarbage() return true");
        lua::pop(m_state);
        EXPECT_EQ(pushedFromFinalizer, 0) << "b was separated with a, its finalizer still pending";
    }
}

// newstate() starts with Lua's warnings off, as 5.4 did (5.5's luaL_newstate turns them on): warn() prints nothing
// until a script asks for them with warn("@on").
TEST_F(LuaWrapperTest, WarningsStartOff) {
    ::testing::internal::CaptureStderr();
    run("warn('not shown') return true");
    EXPECT_EQ(::testing::internal::GetCapturedStderr(), "");
    ::testing::internal::CaptureStderr();
    run("warn('@on') warn('shown', ' now') warn('@off') warn('not again') return true");
    const std::string printed = ::testing::internal::GetCapturedStderr();
    EXPECT_TRUE(contains(printed, "shown now")) << printed;
    EXPECT_FALSE(contains(printed, "not again")) << printed;
}

// tableStamp doesn't look at a table whose hash part has more than `maxNodes` slots: 0.
TEST_F(LuaWrapperTest, TableStampSkipsABigHashPart) {
    run("local t = {} for i = 1, 20 do t['k' .. i] = i end return t"); // 32 slots
    EXPECT_EQ(lua::tableStamp(m_state, -1, 16), 0u);
    EXPECT_NE(lua::tableStamp(m_state, -1, 32), 0u);
}

// intKeys counts the positive integer keys only when asked, or when the largest is past the array part (lastIndex
// needs the count there); the largest is found from the end of the array part, past its trailing nils.
TEST_F(LuaWrapperTest, IntKeysCountsWhenAskedOrPastTheArray) {
    const auto keys = [&](std::string_view code, bool count) {
        run(code);
        const lua::IntKeys k = lua::intKeys(m_state, -1, count);
        lua::pop(m_state);
        return k;
    };
    lua::IntKeys k = keys("return { 'a', 'b', 'c', 'd' }", false);
    EXPECT_EQ(k.maxn, 4);
    EXPECT_EQ(k.count, -1);
    EXPECT_EQ(k.arraySize, 4);
    EXPECT_EQ(keys("return { 'a', 'b', 'c', 'd' }", true).count, 4);
    // The largest key inside the array part, its last slots empty.
    const std::string_view trailing = "local t = { 'a', 'b', 'c', 'd' } t[4] = nil t[3] = nil return t";
    k = keys(trailing, false);
    EXPECT_EQ(k.maxn, 2);
    EXPECT_EQ(k.count, -1);
    EXPECT_EQ(k.arraySize, 4);
    EXPECT_EQ(keys(trailing, true).count, 2);
    // Past the array part: counted anyway.
    k = keys("local t = { 'a' } t[5] = 'b' t.x = 1 return t", false);
    EXPECT_EQ(k.maxn, 5);
    EXPECT_EQ(k.count, 2);
    EXPECT_EQ(k.others, 1);
}
