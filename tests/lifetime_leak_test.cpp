// Leak tests of the Lua/C++ boundary: what C++ keeps of Lua (LuaFunction handles, futures' Lua links) must not keep a
// dropped element alive, and repeated create/drop cycles must not grow the Lua registry or the C++ instance count.
#include <gtest/gtest.h>
#ifdef _DEBUG
#include <crtdbg.h>
#endif

import std;

import lua;
import imlui.lua.errors;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.future;
import imlui.types.lua_function;
import imlui.types.script_object;
import imlui.types.type_builder;
import imlui.runtime.main_thread;
import imlui.test.headless_frame;

using namespace imlui;

namespace {

int liveHolders = 0;
/// A copy of a handle that FnHolder::share gave away: it outlives the element.
std::optional<LuaFunction> shared;
/// What FnHolder::destroyed() got from calling its function.
std::optional<int> calledInDestroyed;

/// An element that keeps Lua functions: a property and a method argument.
class FnHolder final : public Element {
public:
    static void declare(TypeBuilder<FnHolder>& type) {
        type.property("fn", &FnHolder::fn, &FnHolder::setFn)
            .property("callOnDestroy", &FnHolder::callOnDestroy, &FnHolder::setCallOnDestroy)
            .method("take", &FnHolder::take)
            .method("share", &FnHolder::share)
            .method("give", &FnHolder::give)
            .method("receive", &FnHolder::receive)
            .method("use", &FnHolder::use)
            .nonVisual();
    }
    FnHolder() { ++liveHolders; }
    ~FnHolder() override { --liveHolders; }
    FnHolder(const FnHolder&) = delete;
    FnHolder& operator=(const FnHolder&) = delete;
    FnHolder(FnHolder&&) = delete;
    FnHolder& operator=(FnHolder&&) = delete;
    void render(Frame&) override {}

    [[nodiscard]] const std::optional<LuaFunction>& fn() const { return m_fn; }
    void setFn(std::optional<LuaFunction> f) { m_fn = std::move(f); }
    void take(LuaFunction f) { m_taken = std::move(f); }
    void share() { shared = m_taken; }
    /// Hands the only handle on: receive() of another element takes it.
    void give() { shared = std::exchange(m_taken, {}); }
    void receive() { m_taken = std::exchange(shared, std::nullopt).value_or(LuaFunction{}); }
    /// Takes a function for the call only.
    void use(const LuaFunction& f) { f.call(); } // NOLINT(readability-convert-member-functions-to-static)
    [[nodiscard]] bool callOnDestroy() const { return m_callOnDestroy; }
    void setCallOnDestroy(bool v) { m_callOnDestroy = v; }
    void destroyed() override {
        if (m_callOnDestroy) calledInDestroyed = m_taken.call<int>();
    }

private:
    bool m_callOnDestroy = false;
    std::optional<LuaFunction> m_fn;
    LuaFunction m_taken;
};

int liveKeepers = 0;

/// An element whose method returns a future it keeps, pending until the element dies.
class Keeper final : public Element {
public:
    static void declare(TypeBuilder<Keeper>& type) {
        type.method("kept", &Keeper::kept)
            .method("keep", &Keeper::keep)
            .method("cancelKept", &Keeper::cancelKept)
            .nonVisual();
    }
    Keeper() { ++liveKeepers; }
    ~Keeper() override { --liveKeepers; }
    Keeper(const Keeper&) = delete;
    Keeper& operator=(const Keeper&) = delete;
    Keeper(Keeper&&) = delete;
    Keeper& operator=(Keeper&&) = delete;
    void render(Frame&) override {}

    [[nodiscard]] Future<int> kept() const { return m_kept.second; }
    void keep(Future<int> f) { m_adopted = std::move(f); }
    bool cancelKept() { return m_adopted.cancel(); }

private:
    std::pair<Promise<int>, Future<int>> m_kept = makePromise<int>();
    Future<int> m_adopted;
};

/// A singleton that keeps what scripts give it across hot reloads: a function, a pending future it hands out, a Lua
/// future it adopted, and a signal scripts connect to.
class Service final : public ScriptObject {
public:
    static void declare(TypeBuilder<Service>& type) {
        type.property("filter", &Service::filter, &Service::setFilter)
            .signal("onPing")
            .method("ping", &Service::ping)
            .method("pending", &Service::pending)
            .method("keep", &Service::keep);
    }
    [[nodiscard]] const std::optional<LuaFunction>& filter() const { return m_filter; }
    void setFilter(std::optional<LuaFunction> f) { m_filter = std::move(f); }
    void ping() { emit("onPing", 1); }
    [[nodiscard]] Future<int> pending() const { return m_pending.second; }
    void keep(Future<int> f) { m_kept = std::move(f); }
    [[nodiscard]] const Future<int>& keptFuture() const { return m_kept; }

private:
    std::optional<LuaFunction> m_filter;
    std::pair<Promise<int>, Future<int>> m_pending = makePromise<int>();
    Future<int> m_kept;
};

/// Bytes the C++ heap holds (the debug CRT's count), or nullopt without the debug CRT.
std::optional<std::size_t> heapBytes() {
#ifdef _DEBUG
    _CrtMemState state{};
    _CrtMemCheckpoint(&state);
    return state.lSizes[_NORMAL_BLOCK] + state.lSizes[_CLIENT_BLOCK];
#else
    return std::nullopt;
#endif
}

/// Entries of the Lua registry's array part (the references luaL_ref handed out and not released).
lua::Integer registrySize(lua::State* state) {
    lua::Integer n = 0;
    lua::pushvalue(state, lua::registryIndex);
    lua::pushnil(state);
    while (lua::next(state, -2) != 0) {
        if (lua::type(state, -2) == lua::Type::Number) ++n;
        lua::pop(state);
    }
    lua::pop(state);
    return n;
}

/// Entries of the registry table `key` (0 when there is none).
int tableSize(lua::State* state, const char* key) {
    int n = 0;
    if (lua::getfield(state, lua::registryIndex, key) == lua::Type::Table) {
        lua::pushnil(state);
        while (lua::next(state, -2) != 0) {
            ++n;
            lua::pop(state);
        }
    }
    lua::pop(state);
    return n;
}

/// A Lua state with a handle of a function of it, closed during static destruction, after the main thread's
/// thread_local objects are gone. Ends the process: with 0 when the handle expired.
struct ClosedAtExit {
    lua::State* state = lua::newstate();
    LuaFunction fn;

    ClosedAtExit() {
        lua::pushcfunction(state, [](lua::State*) { return 0; });
        fn = LuaFunction{state, -1};
    }
    ~ClosedAtExit() {
        if (fn.expired()) std::_Exit(3);
        lua::close(state);
        const bool expired = fn.expired(); // reads the state's token, which the handle holds
        fn = {};
        std::_Exit(expired ? 0 : 4); // not the exit leak report: gtest's own objects are live in the child process
    }
    ClosedAtExit(const ClosedAtExit&) = delete;
    ClosedAtExit& operator=(const ClosedAtExit&) = delete;
    ClosedAtExit(ClosedAtExit&&) = delete;
    ClosedAtExit& operator=(ClosedAtExit&&) = delete;
};

class LifetimeLeakTest : public ::testing::Test {
protected:
    void SetUp() override {
        luaui::clearErrors();
        m_h = std::make_unique<test::HeadlessFrame>(test::HeadlessFrame::Options{.builtins = true});
        m_h->registerType<FnHolder>("FnHolder");
        m_h->registerType<Keeper>("Keeper");
    }
    void TearDown() override {
        shared.reset();
        calledInDestroyed.reset();
        m_h.reset();
        runPosted();
    }
    void run(std::string_view code) { ASSERT_EQ(m_h->run(code), ""); }
    void collect() { run("collectgarbage(); collectgarbage(); collectgarbage()"); }

    std::unique_ptr<test::HeadlessFrame> m_h;
};

} // namespace

// A LuaFunction property whose function refers to its own element: the handle's registry reference must not keep the
// element alive (Lua -> element table -> instance -> registry -> function -> element table is a cycle Lua can't see).
TEST_F(LifetimeLeakTest, FunctionPropertyReferringToItsElementDoesNotKeepIt) {
    run("for i = 1, 50 do local h; h = FnHolder { fn = function() return h end }; h:take(function() return h end) end");
    collect();
    EXPECT_EQ(liveHolders, 0);
    const lua::Integer before = registrySize(m_h->state());
    run("for i = 1, 200 do local h; h = FnHolder { fn = function() return h end }; h:take(function() return h end) end");
    collect();
    EXPECT_EQ(liveHolders, 0);
    EXPECT_LE(registrySize(m_h->state()), before + 2);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.weak"), 0);
}

// A handle that outlives its element (a copy it gave away) keeps working, like one taken anywhere else, until it dies;
// and the element's own destroyed() can still call its functions.
TEST_F(LifetimeLeakTest, HandleThatOutlivesItsElementKeepsItsFunction) {
    run(R"(
        do
            local h
            h = FnHolder { callOnDestroy = true }
            h:take(function() return h and 7 end)
            h:share()
        end)");
    collect();
    EXPECT_EQ(liveHolders, 0);
    EXPECT_EQ(calledInDestroyed, 7);
    ASSERT_TRUE(shared.has_value());
    EXPECT_FALSE(shared->expired());
    EXPECT_EQ(shared->call<int>(), 7);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 1);
    shared.reset();
    collect();
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.weak"), 0);
}

// An element whose handles all died before it (a method that takes a function for the call only) leaves nothing.
TEST_F(LifetimeLeakTest, ElementWhoseHandlesDiedFirstLeavesNothing) {
    run("calls = 0; for i = 1, 100 do FnHolder {}:use(function() calls = calls + 1 end) end; assert(calls == 100)");
    collect();
    EXPECT_EQ(liveHolders, 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.owned"), 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.weak"), 0);
}

// The last handle of an element's function belongs to another element, made later and collected in the same cycle: it
// is finalized first, when Lua has cleared the weak references to the first one already. The handle still works then,
// and the function goes with it.
TEST_F(LifetimeLeakTest, HandleOfAnElementThatDiesInTheSameCycle) {
    run(R"(
        captured = setmetatable({}, { __mode = "k" })
        for i = 1, 20 do
            local big = {}
            captured[big] = true
            local e = FnHolder {}
            e:take(function() return e and big and 9 end)
            e:give()
            local a = FnHolder { callOnDestroy = true }
            a:receive()
        end)");
    collect();
    EXPECT_EQ(liveHolders, 0);
    EXPECT_EQ(calledInDestroyed, 9);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 0);
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.weak"), 0);
    run("assert(next(captured) == nil, 'the function is still held')");
}

// A state that closes during static destruction (a host with a static Engine that calls std::exit).
TEST(LifetimeLeakDeathTest, StateClosedDuringStaticDestruction) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            static const ClosedAtExit closed;
            std::exit(5);
        },
        ::testing::ExitedWithCode(0), "");
}

// The handles still work while the element lives, and a function the element no longer holds is released.
TEST_F(LifetimeLeakTest, FunctionPropertyStillCallableWhileItsElementLives) {
    run(R"(
        calls = 0
        keep = FnHolder { fn = function() calls = calls + 1; return keep end }
        keep:take(function() end))");
    collect();
    EXPECT_EQ(liveHolders, 1);
    run("keep = nil");
    collect();
    EXPECT_EQ(liveHolders, 0);
}

// A pending future that an element keeps, with a Lua handler that refers to the element: the future's Lua link must
// not keep the element alive (and the element's death cancels the future).
TEST_F(LifetimeLeakTest, PendingFutureHandlerReferringToItsElementDoesNotKeepIt) {
    run(R"(
        settled = 0
        for i = 1, 100 do
            local k = Keeper {}
            k:kept():next(function() return k end)
            async(function() -- awaits it, and refers to the element too
                local ok, err = pcall(await, k:kept())
                if not ok and err == "cancelled" and k then settled = settled + 1 end
            end)()
        end)");
    collect();
    runPosted(); // the promises' destructors cancel the futures: Lua is told
    EXPECT_EQ(liveKeepers, 0);
    run("assert(settled == 100, settled)");
    collect();
    EXPECT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.orphans"), 0);
}

// A Lua future handed to C++ (adopted), which C++ drops while it's pending: nothing can settle it any more, so it must
// not stay in the registry for good (its receiver holds the C++ state, whose link held the future).
TEST_F(LifetimeLeakTest, DroppedAdoptedFutureIsCollected) {
    run(R"(
        k = Keeper {}
        weak = setmetatable({}, { __mode = "v" })
        for i = 1, 100 do
            local f = future()
            weak[i] = f
            k:keep(f)
        end
        k:keep(future())
        n = 0)");
    collect();
    run("for _ in pairs(weak) do n = n + 1 end");
    run("assert(n == 0, n .. ' adopted futures still alive')");
}

// An adopted future that Lua still holds is still reached: C++ cancels it after any number of collections (the future
// holds its link, which C++ only reads).
TEST_F(LifetimeLeakTest, HeldAdoptedFutureStillTakesACancel) {
    run("k = Keeper {}; f = future(); k:keep(f)");
    collect();
    run("assert(k:cancelKept()); assert(f.state == 'cancelled', f.state)");
}

// watch() with keys that come and go: a removed watcher leaves nothing behind for its key.
TEST_F(LifetimeLeakTest, WatchersOfManyKeysLeaveNothing) {
    run(R"(
        s = state {}
        collectgarbage(); collectgarbage()
        before = collectgarbage("count")
        for i = 1, 20000 do local stop = watch(s, "k" .. i, function() end); stop() end
        collectgarbage(); collectgarbage()
        grew = collectgarbage("count") - before)");
    run("assert(grew < 64, ('grew %.0f KB'):format(grew))");
}

// The same for watchers a component instance set up on keys of its own: once the instance is collected, its keys go too
// (swept each time the number of keys doubled). A first round warms the tables up (a weak table's cleared entries keep
// its size until it rehashes).
TEST_F(LifetimeLeakTest, ScopedWatchersOfManyKeysLeaveNothing) {
    run(R"(
        s = state {}
        Row = component(function(props) watch(s, props.key, function() end); return Column {} end)
        local function round(from)
            for i = from, from + 19999 do local r = Row { key = "k" .. i } end
            collectgarbage(); collectgarbage()
        end
        round(1)
        before = collectgarbage("count")
        round(20001)
        round(40001)
        grew = collectgarbage("count") - before)");
    // What is left is the keys since the last sweep, whatever the number of instances, while unswept keys would take
    // 9.5 MB here. With lua::newstate's collector (incremental, pause 130) it is -13 to 15 KB over 180 runs under load
    // (Lua 5.5's stock incremental settings let it lag up to ~3 MB behind).
    run("assert(grew < 1024, ('grew %.0f KB'):format(grew))");
}

// Hot reloads: each closes the Lua state and starts a new one, whose script hands the singleton new functions, futures
// and listeners, and builds elements that keep functions; then a reload fails. What the old states left must go with them: 200 reloads take
// no more C++ memory than 20 did (the C++ heap is counted by the debug CRT: skipped without it).
TEST_F(LifetimeLeakTest, ReloadsLeaveNothingBehind) {
    auto service = std::make_shared<Service>();
    m_h->types().registerSingleton("service", service);
    const std::string script = R"(
        service.filter = function(x) return root end
        service.onPing = function() return root end
        connect(service, "onPing", function() return root end)
        service:pending():next(function() return root end)
        local f = future()
        service:keep(f)
        held = f
        root = Column { FnHolder { fn = function() return root end }, Keeper {} }
        root[2]:kept():next(function() return root end)
        service:ping()
        state0 = state { n = 0 }
        watch(state0, "n", function() return root end)
        setInterval(function() return root end, 1000))";
    const auto cycle = [&] {
        m_h->reload();
        ASSERT_EQ(m_h->run(script), "");
        // A failed reload, as the Engine does it: a new state gets the types and singletons, its script fails, it is
        // closed and the singletons go back to the running state.
        lua::State* failed = lua::newstate();
        lua::openlibs(failed);
        m_h->types().install(failed);
        lua::close(failed);
        m_h->types().detachState(failed);
        m_h->types().activate(m_h->state());
        ASSERT_EQ(m_h->run("service:ping()"), "");
        runPosted();
    };
    // The live state's own garbage is in the count too (Lua allocates from the CRT heap): uncollected, it is 0 or about
    // 50 KB depending on where the collector stands after the script ran, which is noise here. Measured after a full
    // collection, only what the closed states left remains.
    const auto measure = [&] {
        EXPECT_EQ(m_h->run("collectgarbage(); collectgarbage()"), "");
        return heapBytes();
    };
    for (int i = 0; i < 20; ++i)
        cycle();
    const std::optional<std::size_t> before = measure();
    for (int i = 0; i < 180; ++i)
        cycle();
    const std::optional<std::size_t> after = measure();
    EXPECT_EQ(liveHolders, 1);
    EXPECT_EQ(liveKeepers, 1);
    if (!before || !after) GTEST_SKIP() << "no debug CRT: the heap isn't counted";
    // A debug build's STL leaks a 16-byte iterator proxy per box the collector clears (clearBox reconstructs the Box,
    // which Lua then frees without a destructor): 5 boxes a reload here. Release builds allocate nothing there.
    EXPECT_LE(*after, *before + 180 * 128) << "grew " << (*after - *before) << " bytes in 180 reloads";
}

// Lua finalizes nothing made while its state closes (lua_close), so an element a script's finalizer builds then would
// never be destroyed: a Timer would stay in the ticking list, dangling. Building it raises instead.
TEST_F(LifetimeLeakTest, AFinalizerOfAClosingStateMakesNoElements) {
    run(R"(
        KEEP = setmetatable({}, { __gc = function() Timer { interval = 100 } end })
        KEEP2 = setmetatable({}, { __gc = function() FnHolder {} end }))");
    ASSERT_EQ(m_h->reload(), "");
    EXPECT_EQ(liveHolders, 0);
    EXPECT_TRUE(Element::tickingElements().empty());

    // In a coroutine (another thread of the closing state) too.
    run(R"(KEEP = setmetatable({}, { __gc = function()
        coroutine.wrap(function() FnHolder {} end)()
    end }))");
    ASSERT_EQ(m_h->reload(), "");
    EXPECT_EQ(liveHolders, 0);
    EXPECT_TRUE(luaui::errors().empty()); // an error in a finalizer is a Lua warning
}

// The same for a function that C++ calls from an element's destroyed() while the state closes.
TEST_F(LifetimeLeakTest, AFunctionCalledByDestroyedInAClosingStateMakesNoElements) {
    run(R"(
        FnHolder {}:take(function() end) -- makes the state's liveness token, which then outlives `h`
        h = FnHolder { callOnDestroy = true }
        h:take(function()
            made = pcall(FnHolder, {})
            return made and 1 or 2
        end))");
    ASSERT_EQ(m_h->reload(), "");
    EXPECT_EQ(calledInDestroyed, 2);
    EXPECT_EQ(liveHolders, 0);
}

// A state whose first LuaFunction is made while it closes: the handle is expired from the start, since the state's
// liveness token would never be finalized (the handle would call into the closed state).
TEST_F(LifetimeLeakTest, AHandleFirstMadeInAClosingStateIsExpired) {
    run(R"(
        h = FnHolder {} -- finalized after KEEP
        KEEP = setmetatable({}, { __gc = function() h:take(function() return 1 end); h:share() end }))");
    ASSERT_EQ(tableSize(m_h->state(), "imlui.LuaFunction.owned"), 0);
    ASSERT_EQ(lua::getfield(m_h->state(), lua::registryIndex, "imlui.LuaFunction.life"), lua::Type::Nil);
    lua::pop(m_h->state());
    ASSERT_EQ(m_h->reload(), "");
    ASSERT_TRUE(shared.has_value()); // KEEP's finalizer ran
    EXPECT_TRUE(shared->expired());
    EXPECT_FALSE(shared->call());
}

// A Lua future handed to C++ while the state closes: it isn't adopted, or the C++ future would stay pending for good
// (the finalizer that cancels it would never run).
TEST_F(LifetimeLeakTest, AClosingStateGivesCxxNoFutures) {
    auto service = std::make_shared<Service>();
    m_h->types().registerSingleton("service", service);
    run("KEEP = setmetatable({}, { __gc = function() service:ping(); service:keep(future()) end })");
    ASSERT_EQ(m_h->reload(), "");
    runPosted();
    EXPECT_FALSE(service->keptFuture().pending());
}

// A state closed by a finalizer of another one: both are closing then, and the outer one still is afterwards.
TEST(ClosingStateTest, ClosingNests) {
    lua::State* outer = lua::newstate();
    lua::State* inner = lua::newstate();
    EXPECT_FALSE(lua::closing(outer));
    static std::vector<bool> seen;
    seen.clear();
    const auto finalize = [](lua::State* state, lua::CFunction gc, lua::State* other) {
        lua::newuserdata(state, 1);
        lua::createtable(state, 0, 1);
        lua::pushlightuserdata(state, other);
        lua::pushcclosure(state, gc, 1);
        lua::setfield(state, -2, "__gc");
        lua::setmetatable(state, -2);
        lua::setfield(state, lua::registryIndex, "test.sentinel");
    };
    finalize(
        outer,
        [](lua::State* state) {
            auto* other = static_cast<lua::State*>(lua::touserdata(state, lua::upvalueindex(1)));
            seen.push_back(lua::closing(state));
            seen.push_back(lua::closing(other));
            lua::close(other);
            seen.push_back(lua::closing(state));
            return 0;
        },
        inner);
    finalize(
        inner,
        [](lua::State* state) {
            seen.push_back(lua::closing(state));
            seen.push_back(lua::closing(static_cast<lua::State*>(lua::touserdata(state, lua::upvalueindex(1)))));
            return 0;
        },
        outer);
    lua::close(outer);
    EXPECT_EQ(seen, (std::vector{true, false, true, true, true}));
}
