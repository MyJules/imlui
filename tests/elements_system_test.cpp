// The system elements as typed elements (Snackbar, ImGuiDemo, Timer, and Repeater / If / Loader as the root),
// through the headless frame harness. The Timer ticks whether or not it's rendered: on a hidden page, an
// unselected Loader page, or nowhere in the tree. Time is the harness's ImGui time: 1/16 s per frame here
// (exact in binary), so a 250 ms timer fires exactly every 4 frames.
#include <gtest/gtest.h>

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.ui.elements.snackbar;
import imlui.ui.elements.imgui_demo;
import imlui.ui.elements.timer;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.test.render_counter;

using namespace imlui;

namespace {

using Probe = test::RenderCounter; // a visual element that counts its renders

class SystemTest : public ::testing::Test {
protected:
    void SetUp() override { m_h.registerType<Probe>("Probe"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    int renders(const char* name) { return m_h.instance<Probe>(name)->renders(); }
    /// The value of a Lua expression in the script environment, as a number.
    double number(const std::string& expr) {
        EXPECT_EQ(m_h.run("_G.__result = " + expr), "");
        lua::State* state = m_h.state();
        lua::getglobal(state, "__result");
        const double v = lua::tonumber(state, -1);
        lua::pop(state);
        return v;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.deltaTime = 0.0625f, .builtins = true}};
};

} // namespace

// ------------------------------------------------------------------ Timer

TEST_F(SystemTest, TimerFiresAtItsIntervalWhenRendered) {
    run(R"(
        n = 0
        root = Column { Timer { id = "t", interval = 250, onTriggered = function() n = n + 1 end } })");
    m_h.renderFrame("root"); // starts the timer
    EXPECT_EQ(number("n"), 0);
    m_h.renderFrames("root", 3);
    EXPECT_EQ(number("n"), 0);
    m_h.renderFrame("root"); // 4 frames = 250 ms after the start
    EXPECT_EQ(number("n"), 1);
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 3);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, TimerFiresOnAHiddenPage) {
    run(R"(
        n = 0
        s = state { page = 1 }
        root = Column {
            Column { visible = function() return s.page == 1 end, Probe { id = "p1" } },
            Column { visible = function() return s.page == 2 end,
                     Timer { interval = 250, onTriggered = function() n = n + 1 end } },
        })");
    m_h.renderFrames("root", 1 + 8);
    EXPECT_EQ(number("n"), 2);
    EXPECT_EQ(renders("p1"), 9);
}

TEST_F(SystemTest, TimerFiresOnAnUnselectedLoaderPageAndInAFalseIf) {
    run(R"(
        a, b = 0, 0
        s = state { page = 1 }
        pages = {
            Probe { id = "p1" },
            Column { Timer { interval = 250, onTriggered = function() a = a + 1 end } },
        }
        root = Column {
            Loader { item = function() return pages[s.page] end },
            If { condition = function() return false end,
                 Timer { interval = 500, onTriggered = function() b = b + 1 end } },
        })");
    m_h.renderFrames("root", 1 + 8);
    EXPECT_EQ(number("a"), 2);
    EXPECT_EQ(number("b"), 1);
    EXPECT_EQ(renders("p1"), 9);
}

TEST_F(SystemTest, TimerOutsideTheTreeTicks) {
    run(R"(
        n = 0
        t = Timer { interval = 250, onTriggered = function(self) n = n + 1; assert(self == t) end }
        root = Column { })");
    m_h.renderFrames("root", 1 + 12);
    EXPECT_EQ(number("n"), 3);
    EXPECT_TRUE(luaui::errors().empty());
}

// A Timer built in an async function after an await is constructed on the coroutine's thread: it links to the main
// thread, so the frame's tick (which runs only the main thread's elements) finds it, also once the finished coroutine
// was collected.
TEST_F(SystemTest, TimerBuiltInAnAsyncFunctionTicks) {
    run(R"(
        n = 0
        gate = future()
        async(function()
            await(gate)
            t = Timer { interval = 250, onTriggered = function(self) n = n + 1; assert(self == t) end }
        end)()
        gate:resolve()
        gate = nil
        collectgarbage()
        collectgarbage()
        root = Column { })");
    m_h.renderFrames("root", 1 + 12);
    EXPECT_EQ(number("n"), 3);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, TimerNotRenderedSeesItsPropertyChanges) {
    run(R"(
        n = 0
        s = state { running = false, interval = 1000, show = false }
        root = Column { Column { visible = function() return s.show end,
            Timer { id = "t", running = function() return s.running end, interval = function() return s.interval end,
                    onTriggered = function() n = n + 1 end } } })");
    m_h.renderFrames("root", 10);
    EXPECT_EQ(number("n"), 0); // stopped

    run("s.running = true");
    m_h.renderFrames("root", 1 + 16); // 1 s
    EXPECT_EQ(number("n"), 1);

    // A shorter interval takes effect right away, without the timer being rendered.
    run("s.interval = 250");
    m_h.renderFrames("root", 4);
    EXPECT_EQ(number("n"), 2);
    m_h.renderFrames("root", 4);
    EXPECT_EQ(number("n"), 3);

    run("s.running = false");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 3);
    EXPECT_FALSE(m_h.instance<Timer>("t")->running());
}

TEST_F(SystemTest, TimerTriggeredOnStartAndOneShotWriteBack) {
    run(R"(
        n = 0
        s = state { running = true }
        t = Timer { interval = 250, ["repeat"] = false, triggeredOnStart = true, running = bind(s, "running"),
                    onTriggered = function() n = n + 1 end }
        root = Column { })");
    m_h.renderFrame("root");
    EXPECT_EQ(number("n"), 1); // triggeredOnStart
    m_h.renderFrames("root", 4);
    EXPECT_EQ(number("n"), 2);
    run("assert(s.running == false, 'a one-shot writes running = false back')");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 2);

    // Restarting it: triggeredOnStart fires again, then one more trigger.
    run("s.running = true");
    m_h.renderFrame("root");
    EXPECT_EQ(number("n"), 3);
    m_h.renderFrames("root", 4);
    EXPECT_EQ(number("n"), 4);
    run("assert(s.running == false)");
}

// restart() starts the period over, also while running; running = false then true before the next frame is no
// change (props sync once per frame).
TEST_F(SystemTest, TimerRestartStartsThePeriodOver) {
    run(R"(
        n = 0
        t = Timer { interval = 250, onTriggered = function() n = n + 1 end }
        root = Column { })");
    m_h.renderFrames("root", 3); // 125 ms after the start
    run("t:restart()");
    m_h.renderFrames("root", 4); // the restart frame + 3
    EXPECT_EQ(number("n"), 0);
    m_h.renderFrame("root");
    EXPECT_EQ(number("n"), 1);

    // A stopped timer: restart() turns it on and writes running = true back.
    run("t.running = false");
    m_h.renderFrames("root", 2);
    run("t:restart()");
    run("assert(t.running == true)");
    m_h.renderFrames("root", 5);
    EXPECT_EQ(number("n"), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

// An interval that isn't a positive number is reported once, and the timer doesn't fire (nor render every frame)
// until it gets a valid one.
TEST_F(SystemTest, TimerRejectsAnIntervalThatIsntPositive) {
    for (const char* interval : {"0", "-5", "0/0", "math.huge"}) {
        luaui::clearErrors();
        run(std::string{R"(
            n = 0
            t = Timer { interval = )"} + interval + R"(, onTriggered = function() n = n + 1 end }
            root = Column { })");
        m_h.renderFrames("root", 6);
        EXPECT_EQ(number("n"), 0) << interval;
        EXPECT_EQ(luaui::errors().size(), 1u) << interval;
        EXPECT_EQ(secondsUntilFrame(), std::numeric_limits<double>::infinity()) << interval;
        run("t.running = false; t = nil; collectgarbage(); collectgarbage()");
    }
    luaui::clearErrors();
    run(R"(
        n = 0
        t = Timer { interval = 0, onTriggered = function() n = n + 1 end }
        root = Column { })");
    m_h.renderFrames("root", 2);
    run("t.interval = 250");
    m_h.renderFrames("root", 5);
    EXPECT_EQ(number("n"), 1);
}

// An interval far shorter than a frame (positive, so valid) fires once a frame and keeps firing: the periods it
// skips don't overflow its arithmetic (a period start gone infinite would never fire again).
TEST_F(SystemTest, TimerWithATinyIntervalKeepsFiring) {
    for (const char* interval : {"1e-300", "1e-310", "5e-324", "1e-9"}) {
        luaui::clearErrors();
        run(std::string{R"(
            n = 0
            t = Timer { interval = )"} + interval + R"(, onTriggered = function() n = n + 1 end }
            root = Column { })");
        m_h.renderFrames("root", 6);
        EXPECT_EQ(number("n"), 5) << interval; // the first frame starts it
        EXPECT_TRUE(luaui::errors().empty()) << interval;
        run("t.running = false; t = nil; collectgarbage(); collectgarbage()");
    }
}

// A one-shot can't write false into a function binding: it stays stopped until the function returns false, then
// true again.
TEST_F(SystemTest, TimerOneShotUnderAFunctionBindingStaysStopped) {
    run(R"(
        n = 0
        changed = nil
        s = state { run = true }
        t = Timer { interval = 250, ["repeat"] = false, running = function() return s.run end,
                    onTriggered = function() n = n + 1 end, onRunningChanged = function(_, v) changed = v end }
        root = Column { })");
    m_h.renderFrames("root", 5);
    EXPECT_EQ(number("n"), 1);
    run("assert(changed == false)");
    m_h.renderFrames("root", 12);
    EXPECT_EQ(number("n"), 1); // not restarted by the binding's true

    run("s.run = false");
    m_h.renderFrame("root");
    run("s.run = true");
    m_h.renderFrames("root", 5);
    EXPECT_EQ(number("n"), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, TimerDefaultsAndNil) {
    run(R"(t = Timer { interval = 50, running = false, ["repeat"] = false, triggeredOnStart = true })");
    Timer* t = m_h.instance<Timer>("t");
    ASSERT_NE(t, nullptr);
    EXPECT_DOUBLE_EQ(t->interval(), 50.0);
    EXPECT_FALSE(t->running());
    EXPECT_FALSE(t->repeat());
    EXPECT_TRUE(t->triggeredOnStart());
    run("t.interval = nil; t.running = nil; t['repeat'] = nil; t.triggeredOnStart = nil");
    t = m_h.instance<Timer>("t");
    EXPECT_DOUBLE_EQ(t->interval(), 1000.0);
    EXPECT_TRUE(t->running());
    EXPECT_TRUE(t->repeat());
    EXPECT_FALSE(t->triggeredOnStart());
    EXPECT_TRUE(t->isTicking());
}

TEST_F(SystemTest, TimerRequestsAFrameAtItsDueTime) {
    run(R"(
        t = Timer { interval = 500 }
        root = Column { })");
    m_h.renderFrame("root");
    // The harness drops the requests of a frame at its start; the timer asked for one 500 ms from now.
    const double wait = secondsUntilFrame();
    EXPECT_GT(wait, 0.3);
    EXPECT_LE(wait, 0.5);
}

// Frames are on demand: a Timer created while the app sleeps, or during a frame (after the frame's requests were
// taken), asks for the frame that runs its first tick.
TEST_F(SystemTest, ANewTimerRequestsAFrame) {
    run(R"(
        n = 0
        root = Column { })");
    m_h.renderFrame("root");
    clearFrameRequests();
    run("t = Timer { interval = 250, triggeredOnStart = true, onTriggered = function() n = n + 1 end }");
    EXPECT_EQ(secondsUntilFrame(), 0.0);
    m_h.renderFrame("root");
    EXPECT_EQ(number("n"), 1);

    clearFrameRequests();
    run(R"(
        local remove
        remove = ui.onFrame(function()
            remove()
            t2 = Timer { interval = 250 }
        end))");
    m_h.renderFrame("root");
    EXPECT_EQ(secondsUntilFrame(), 0.0); // made after the frame took its requests: the next one ticks it
}

// ------------------------------------------------------------------ Lua timers

// setTimeout / setInterval ask for the frame they're due in, also when set outside a frame or during one.
TEST_F(SystemTest, LuaTimersRequestTheirFrame) {
    run("root = Column { }");
    m_h.renderFrame("root");
    clearFrameRequests();
    run("ui.setTimeout(function() end, 500)");
    double wait = secondsUntilFrame();
    EXPECT_GT(wait, 0.4);
    EXPECT_LE(wait, 0.5);

    clearFrameRequests();
    run("ui.setInterval(function() end, 250)");
    wait = secondsUntilFrame();
    EXPECT_GT(wait, 0.15);
    EXPECT_LE(wait, 0.25);

    clearFrameRequests();
    run("ui.setTimeout(function() end)");
    EXPECT_EQ(secondsUntilFrame(), 0.0);
}

// Timers due in the same frame fire in the order they came due, then in the order they were set, whatever order
// the timers table iterates in.
TEST_F(SystemTest, TimersDueInOneFrameFireInDueOrder) {
    run(R"(
        order = {}
        -- Many, so the table's hash part is in play; set in an order that isn't their due order.
        for i = 1, 40 do
            local ms = ((i * 17) % 40) -- 0..39 ms, all distinct
            ui.setTimeout(function() order[#order + 1] = ms end, ms)
        end
        ui.setTimeout(function() order[#order + 1] = "a" end, 50)
        ui.setTimeout(function() order[#order + 1] = "b" end, 50)
        ui.setTimeout(function() order[#order + 1] = "c" end, 50)
        root = Column { })");
    m_h.renderFrame("root"); // 62.5 ms: all due
    ASSERT_EQ(number("#order"), 43);
    EXPECT_EQ(m_h.run(R"(
        for i = 1, 40 do assert(order[i] == i - 1, "position " .. i .. ": " .. tostring(order[i])) end
        assert(order[41] == "a" and order[42] == "b" and order[43] == "c"))"),
              "");
}

// A period starts where the last one ended, not at the (late) frame that fired it: at 62.5 ms per frame, a 100 ms
// Timer or setInterval fires 10 times a second, not every 2 frames (8 times). A frame more than a period late fires
// once, and the grid goes on from there.
TEST_F(SystemTest, TimerAndSetIntervalDontDrift) {
    run(R"(
        timerHits, intervalHits = 0, 0
        ui.setInterval(function() intervalHits = intervalHits + 1 end, 100)
        t = Timer { interval = 100, onTriggered = function() timerHits = timerHits + 1 end }
        root = Column { })");
    m_h.renderFrame("root"); // the Timer starts (the interval started when it was set, at 0)
    m_h.renderFrames("root", 16); // 1 s later
    EXPECT_EQ(number("timerHits"), 10);
    EXPECT_EQ(number("intervalHits"), 10);

    m_h.advanceTime(1.0); // asleep for 10 periods
    m_h.renderFrame("root");
    EXPECT_EQ(number("timerHits"), 11);
    EXPECT_EQ(number("intervalHits"), 11);
    m_h.renderFrames("root", 16); // and on the grid again: 10 more in a second
    EXPECT_EQ(number("timerHits"), 21);
    EXPECT_EQ(number("intervalHits"), 21);
}

// clearTimer with no timer (an optional handle that was never set) does nothing.
TEST_F(SystemTest, ClearTimerIgnoresNil) {
    run(R"(
        n = 0
        local id = ui.setTimeout(function() n = n + 1 end, 0)
        ui.clearTimer(nil)
        ui.clearTimer()
        ui.clearTimer(0 / 0)
        root = Column { })");
    m_h.renderFrame("root");
    EXPECT_EQ(number("n"), 1);
}

// A timeout set between frames after an idle period counts from now (the app clock), not from the last frame's
// time: it doesn't fire on the next frame.
TEST_F(SystemTest, ATimeoutSetAfterAnIdlePeriodCountsFromNow) {
    run("n = 0; root = Column { }");
    m_h.renderFrame("root");
    m_h.advanceTime(10.0);
    run("ui.setTimeout(function() n = n + 1 end, 100)");
    m_h.renderFrame("root"); // 62.5 ms later
    EXPECT_EQ(number("n"), 0);
    m_h.renderFrame("root"); // 125 ms
    EXPECT_EQ(number("n"), 1);
}

// A Timer started between frames after an idle period: its period starts at the frame that ticks it first.
TEST_F(SystemTest, ATimerCreatedAfterAnIdlePeriodWaitsItsInterval) {
    run("n = 0; root = Column { }");
    m_h.renderFrame("root");
    m_h.advanceTime(10.0);
    run("t = Timer { interval = 125, onTriggered = function() n = n + 1 end }");
    m_h.renderFrames("root", 2); // starts, 62.5 ms
    EXPECT_EQ(number("n"), 0);
    m_h.renderFrame("root"); // 125 ms after its start
    EXPECT_EQ(number("n"), 1);
}

TEST_F(SystemTest, ACollectedTimerStopsTicking) {
    run(R"(
        n = 0
        t = Timer { interval = 250, onTriggered = function() n = n + 1 end }
        root = Column { })");
    m_h.renderFrame("root");
    const auto ticking = Element::tickingElements().size();
    run("t = nil; collectgarbage(); collectgarbage()");
    EXPECT_EQ(Element::tickingElements().size(), ticking - 1);
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 0);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, ATimerThatRemovesAnotherWhileTickingIsSafe) {
    run(R"(
        n = 0
        killer = Timer { interval = 250, triggeredOnStart = true,
                         onTriggered = function() victim = nil; collectgarbage(); collectgarbage(); n = n + 1 end }
        victim = Timer { interval = 250, triggeredOnStart = true, onTriggered = function() n = n + 100 end }
        root = Column { })");
    // The killer was created first, so it ticks first: the victim dies before its turn in the same frame.
    m_h.renderFrames("root", 1 + 4);
    EXPECT_EQ(number("n"), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, ATimerInARemovedRepeaterDelegateStops) {
    run(R"(
        n = 0
        s = state { count = 2 }
        root = Column { Repeater { model = function() return s.count end, delegate = function()
            return Column { Timer { interval = 250, onTriggered = function() n = n + 1 end } } end } })");
    m_h.renderFrames("root", 2 + 8); // the delegates are built while rendering frame 1, and start on frame 2
    EXPECT_EQ(number("n"), 4);       // two timers, twice each
    const auto ticking = Element::tickingElements().size();

    run("s.count = 1");
    m_h.renderFrame("root"); // the Repeater drops the second delegate
    m_h.renderFrame("root"); // ui.__tick collects it before ticking
    EXPECT_EQ(Element::tickingElements().size(), ticking - 1);
    run("n = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 2); // only the first delegate's timer
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, ATimerInARebuiltRepeaterDelegateIsReplaced) {
    run(R"(
        hits = { a = 0, b = 0 }
        s = state { items = { "a" } }
        root = Column { Repeater { model = function() return s.items end, delegate = function(item)
            return Timer { interval = 250, onTriggered = function() hits[item] = hits[item] + 1 end } end } })");
    m_h.renderFrames("root", 2 + 4); // built while rendering frame 1, started on frame 2
    EXPECT_EQ(number("hits.a"), 1);
    const auto ticking = Element::tickingElements().size();

    run(R"(s.items = { "b" })");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(Element::tickingElements().size(), ticking); // the old delegate's timer is gone, the new one ticks
    run("hits.a = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("hits.a"), 0);
    EXPECT_GE(number("hits.b"), 2);
}

TEST_F(SystemTest, ALoaderItemThatIsReplacedStopsItsTimer) {
    run(R"(
        hits = { a = 0, b = 0 }
        s = state { source = "a" }
        local current, currentSource
        local function load(source)
            return Column { Timer { interval = 250, onTriggered = function() hits[source] = hits[source] + 1 end } }
        end
        root = Column { Loader { item = function()
            if currentSource ~= s.source then currentSource = s.source; current = load(s.source) end
            return current
        end } })");
    m_h.renderFrames("root", 2 + 4); // built while rendering frame 1, started on frame 2
    EXPECT_EQ(number("hits.a"), 1);

    run(R"(s.source = "b")");
    m_h.renderFrames("root", 2);
    run("hits.a = 0; hits.b = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("hits.a"), 0); // the old item was dropped and collected
    EXPECT_EQ(number("hits.b"), 2);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, ATimerOnAKeptLoaderPageKeepsTickingAfterASwitch) {
    run(R"(
        n = 0
        s = state { page = 2 }
        pages = {
            Probe { id = "p1" },
            Column { Timer { interval = 250, onTriggered = function() n = n + 1 end } },
        }
        root = Column { Loader { item = function() return pages[s.page] end } })");
    m_h.renderFrames("root", 1 + 4);
    EXPECT_EQ(number("n"), 1);
    const auto ticking = Element::tickingElements().size();

    run("s.page = 1"); // page 2 leaves the tree, but `pages` still holds it
    m_h.renderFrames("root", 2);
    EXPECT_EQ(Element::tickingElements().size(), ticking);
    run("n = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 2);
}

// A Match keeps every case: a Timer on a case not shown keeps ticking, and switching never counts as dropped content.
TEST_F(SystemTest, ATimerOnAMatchCaseKeepsTickingAfterASwitch) {
    run(R"(
        n = 0
        s = state { page = "timer" }
        root = Column { Match { on = function() return s.page end, cases = {
            probe = Probe { id = "p1" },
            timer = function() return Column { Timer { interval = 250, onTriggered = function() n = n + 1 end } } end,
        } } })");
    // The timer case is built on the first frame, so its Timer counts from there: a frame more than a Loader's.
    m_h.renderFrames("root", 1 + 1 + 4);
    EXPECT_EQ(number("n"), 1);
    const auto ticking = Element::tickingElements().size();

    run("s.page = 'probe'");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(Element::tickingElements().size(), ticking);
    run("n = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("n"), 2);
}

// The tick collects only for dropped content with a ticking element in it: a Loader whose item function builds a new
// Text on every call drops one every frame, and with a Timer elsewhere, a full collection per frame would cost time in
// proportion to the whole heap. With the collector stopped, garbage made before the frames is still there after them.
TEST_F(SystemTest, DroppedContentWithoutATickingElementIsNotCollectedRightAway) {
    run(R"(
        n, k = 0, 0
        root = Column {
            Timer { interval = 250, onTriggered = function() n = n + 1 end },
            Loader { item = function() k = k + 1; return Text { text = "item " .. k } end },
        })");
    m_h.renderFrames("root", 3);
    run("collectgarbage(); collectgarbage('stop'); garbage = setmetatable({ {} }, { __mode = 'v' }); k = 0");
    m_h.renderFrames("root", 4);
    EXPECT_GE(number("k"), 4); // a new item every frame
    EXPECT_EQ(number("garbage[1] and 1 or 0"), 1);
    run("collectgarbage('restart')");
    EXPECT_TRUE(luaui::errors().empty());
}

// Dropped content with a ticking element in it, at any depth, is collected on the next frame by the tick itself: with
// the collector stopped, nothing else collects it. A Loader item, a keyed Repeater's delegate and a ListView's.
TEST_F(SystemTest, ATimerDeepInDroppedContentStopsWithTheCollectorStopped) {
    run(R"(
        hits = { a = 0, b = 0 }
        s = state { source = "a", items = { 1, 2, 3 }, count = 3 }
        local current, currentSource
        local function load(source)
            return Column { Row { Card { Column {
                Timer { interval = 250, onTriggered = function() hits[source] = hits[source] + 1 end } } } } }
        end
        root = Column {
            Loader { item = function()
                if currentSource ~= s.source then currentSource = s.source; current = load(s.source) end
                return current
            end },
            Repeater { model = function() return s.items end, key = function(item) return item end,
                       delegate = function() return Row { Timer { interval = 250 } } end },
            ListView { height = 300, model = function() return s.count end,
                       delegate = function() return Column { Timer { interval = 250 } } end },
        })");
    m_h.renderFrames("root", 2 + 4);
    const auto ticking = Element::tickingElements().size();
    ASSERT_EQ(ticking, 1u + 3u + 3u);
    run("collectgarbage(); collectgarbage('stop')");

    run(R"(s.source = "b")");
    m_h.renderFrames("root", 2); // the Loader drops the old item; the next tick collects it
    EXPECT_EQ(Element::tickingElements().size(), ticking);
    run("hits.a = 0");
    m_h.renderFrames("root", 8);
    EXPECT_EQ(number("hits.a"), 0);
    EXPECT_EQ(number("hits.b"), 2);

    run("s.items = { 1, 3 }");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(Element::tickingElements().size(), ticking - 1);

    run("s.count = 1");
    m_h.renderFrames("root", 2);
    EXPECT_EQ(Element::tickingElements().size(), ticking - 3);
    run("collectgarbage('restart')");
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ Snackbar

// The harness can't draw a visible snackbar (md::snackbar measures text with the theme fonts, which a
// headless context doesn't load), so these cover the props, the defaults and the expiry write-back.
TEST_F(SystemTest, SnackbarPropsComeFromUiSnackbarAndExpiryWritesShownAtBack) {
    run(R"(
        snack = ui.__overlays[1]
        changes = 0
        snack.onShownAtChanged = function(self, v) changes = changes + 1; assert(v == -1) end
        ui.snackbar("Saved", { action = "Undo", duration = 500, closable = true }))");
    auto* s = m_h.instance<Snackbar>("snack");
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->text(), "Saved");
    EXPECT_EQ(s->actionText(), "Undo");
    EXPECT_DOUBLE_EQ(s->duration(), 500.0);
    EXPECT_TRUE(s->closable());
    EXPECT_GE(s->shownAt(), 0.0);

    // Past its duration and the 150 ms fade-out: the snackbar hides itself and writes shownAt = -1 back.
    run("snack.shownAt = -1");
    m_h.renderFrames("snack", 16); // hidden, while the clock moves to 1 s
    run("snack.shownAt = ui.time() - 0.7");
    m_h.renderFrame("snack");
    EXPECT_EQ(number("snack.shownAt"), -1.0);
    EXPECT_EQ(number("changes"), 1);
    EXPECT_DOUBLE_EQ(s->shownAt(), -1.0);
    m_h.renderFrames("snack", 2); // hidden: nothing more happens
    EXPECT_EQ(number("changes"), 1);
    EXPECT_TRUE(luaui::errors().empty());
}

// ui.time() is the app clock, current between frames too: a snackbar shown after an idle period (from a posted
// function) starts now, not at the last frame's time, which would expire it before it's drawn.
TEST_F(SystemTest, SnackbarShownBetweenFramesStartsNow) {
    run("snack = ui.__overlays[1]; root = Column { }");
    m_h.renderFrame("root");
    m_h.advanceTime(10.0);
    run("ui.snackbar('Saved')");
    EXPECT_DOUBLE_EQ(number("snack.shownAt"), m_h.time());
    EXPECT_DOUBLE_EQ(number("ui.time()"), m_h.time());
}

// A duration that isn't a finite number >= 0 is reported once, and the default (4000 ms) is used: the bar still hides.
TEST_F(SystemTest, SnackbarInvalidDurationIsReportedAndTheDefaultUsed) {
    for (const char* duration : {"0/0", "-1", "math.huge"}) {
        SCOPED_TRACE(duration);
        luaui::clearErrors();
        run(std::format("bar = Snackbar {{ duration = {} }}", duration));
        m_h.renderFrames("bar", 2);
        ASSERT_EQ(luaui::errors().size(), 1u);
        EXPECT_NE(luaui::errors()[0].find("Snackbar.duration"), std::string::npos) << luaui::errors()[0];
        m_h.advanceTime(10.0); // the clock past 4.2 s
        // (The harness can't draw a visible bar, see above: only the expiry is looked at.)
        run("bar.shownAt = ui.time() - 4.2");
        m_h.renderFrame("bar");
        EXPECT_EQ(number("bar.shownAt"), -1.0); // past 4 s and the fade
        EXPECT_EQ(luaui::errors().size(), 1u);
    }
    luaui::clearErrors();
}

TEST_F(SystemTest, SnackbarDefaults) {
    run("bar = Snackbar { }");
    auto* s = m_h.instance<Snackbar>("bar");
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->text(), "");
    EXPECT_EQ(s->actionText(), "");
    EXPECT_DOUBLE_EQ(s->shownAt(), -1.0);
    EXPECT_DOUBLE_EQ(s->duration(), 4000.0);
    EXPECT_FALSE(s->closable());
}

// ------------------------------------------------------------------ ImGuiDemo

TEST_F(SystemTest, ImGuiDemoDefaultsAndOpen) {
    run(R"(
        s = state { open = false }
        demo = ImGuiDemo { open = bind(s, "open") }
        root = Column { demo })");
    m_h.renderFrames("root", 2);
    EXPECT_FALSE(m_h.instance<ImGuiDemo>("demo")->open());
    run("s.open = true");
    m_h.renderFrames("root", 2);
    EXPECT_TRUE(m_h.instance<ImGuiDemo>("demo")->open());
    run("plain = ImGuiDemo { }");
    EXPECT_TRUE(m_h.instance<ImGuiDemo>("plain")->open());
    EXPECT_TRUE(luaui::errors().empty());
}

// ------------------------------------------------------------------ Repeater / If / Loader as the root

TEST_F(SystemTest, InlineContainersRenderTheirChildrenAsTheRoot) {
    run(R"(
        s = state { show = true, page = 1 }
        made = {}
        rep = Repeater { model = { "a", "b", "c" },
                         delegate = function(item) local p = Probe { }; made[#made + 1] = p; return p end }
        cond = If { condition = function() return s.show end, Probe { id = "yes" }, otherwise = Probe { id = "no" } }
        pages = { Probe { id = "one" }, Probe { id = "two" } }
        load = Loader { item = function() return pages[s.page] end })");
    m_h.renderFrames("rep", 2);
    run("assert(#made == 3, 'delegates: ' .. #made)");

    m_h.renderFrames("cond", 2);
    EXPECT_EQ(renders("yes"), 2);
    EXPECT_EQ(renders("no"), 0);
    run("s.show = false");
    m_h.renderFrame("cond");
    EXPECT_EQ(renders("yes"), 2);
    EXPECT_EQ(renders("no"), 1);

    m_h.renderFrames("load", 2);
    EXPECT_EQ(renders("one"), 2);
    run("s.page = 2");
    m_h.renderFrame("load");
    EXPECT_EQ(renders("one"), 2);
    EXPECT_EQ(renders("two"), 1);
    EXPECT_TRUE(luaui::errors().empty());
}

TEST_F(SystemTest, RepeaterDelegatesRenderAsTheRoot) {
    run(R"(
        r1 = Probe { }
        r2 = Probe { }
        list = { r1, r2 }
        rep = Repeater { model = { 1, 2 }, delegate = function(item) return list[item] end })");
    m_h.renderFrames("rep", 3);
    EXPECT_EQ(renders("r1"), 3);
    EXPECT_EQ(renders("r2"), 3);
}
