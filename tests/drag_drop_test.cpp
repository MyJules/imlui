// Drag and drop (imlui.ui.drag_drop, imlui.input.drop_input) in the headless harness: drags between elements with the
// mouse and a finger, and drops from another program, injected. Positions are window pixels, at a scale of 1 unless a
// test says otherwise; the harness's root window has ImGui's padding, so positions come from rectOf.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.input.drop_input;
import imlui.lua.errors;
import imlui.runtime.frame_request;
import imlui.test.headless_frame;
import imlui.theme.dpi;

using namespace imlui;

namespace {

/// Two sources and three targets: `outer` holds `inner`; every target logs what it gets.
constexpr std::string_view scene = R"(
    log = {}
    function say(...) log[#log + 1] = table.concat({...}, " ") end
    function logged() local s = table.concat(log, "; "); log = {}; return s end
    value = { name = "card" }
    root = Column { spacing = 10,
        Box { id = "source", width = 100, height = 40, dragValue = value, dragging = false,
            onDraggingChanged = function(self, on) say("dragging", tostring(on)) end,
            onClicked = function() say("clicked") end },
        Box { id = "outer", width = 300, height = 200, dropHovered = false,
            onDropped = function(self, drop) last = drop; say("outer") end,
            onDropHoveredChanged = function(self, on) say("outer hover", tostring(on)) end,
            Box { id = "inner", width = 100, height = 80, dropHovered = false,
                onDragOver = function(self, drop) seen = drop; return refuse ~= true end,
                onDropped = function(self, drop) last = drop; say("inner") end } },
    }
)";

class DragDropTest : public ::testing::Test {
protected:
    void TearDown() override {
        EXPECT_TRUE(luaui::errors().empty()) << luaui::errors().front();
        setZoom(1.0f);
    }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), "") << code; }
    void check(std::string_view condition) {
        EXPECT_EQ(m_h.run(std::format("assert({0}, [[failed: {0}]])", condition)), "") << condition;
    }
    void logged(std::string_view expected) {
        EXPECT_EQ(m_h.run(std::format("local s = logged(); assert(s == [[{}]], 'logged: ' .. s)", expected)), "");
    }
    void frames(int n = 1) { m_h.renderFrames("root", n); }
    void build(std::string_view code = scene) {
        if (!code.empty()) run(code);
        // The middle of an element (or a point of it, dp) in window pixels.
        run(R"(function at(id, dx, dy)
            local r, s = assert(ui.rectOf(id), id .. " isn't on screen"), native.dpiScale()
            return (r.x + (dx or r.width / 2)) * s, (r.y + (dy or r.height / 2)) * s
        end)");
        frames(3);
    }
    /// The mouse to a point (`at` arguments), pressed (1), released (0) or as it is.
    void mouse(std::string_view point, int down = -1) {
        run(std::format("local x, y = at({}); native.injectMouse(x, y{})", point,
                        down < 0    ? ""
                        : down != 0 ? ", true"
                                    : ", false"));
        frames(2);
    }
    void finger(std::string_view phase, std::string_view point) {
        run(std::format("local x, y = at({}); native.injectTouch(1, '{}', x, y)", point, phase));
        frames(2);
    }
    void press(std::string_view point) {
        mouse(point);
        mouse(point, 1);
    }
    void outside(std::string_view phase, std::string_view point, std::string_view content = "nil") {
        run(std::format("local x, y = at({}); native.injectDrop('{}', x, y, {})", point, phase, content));
        frames();
    }
    void key(std::string_view name) {
        run(std::format("native.injectKey('{}', true)", name));
        frames();
        run(std::format("native.injectKey('{}', false)", name));
        frames();
    }
    [[nodiscard]] static bool previewShown() {
        for (const ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (std::string_view{w->Name} == "##imlui.dragPreview") return w->Active;
        return false;
    }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

} // namespace

TEST_F(DragDropTest, MouseDragsAValueToTheInnermostTarget) {
    build();
    press("'source'");
    mouse("'source', 52, 21"); // not far enough
    check("not ids.source.dragging");
    EXPECT_FALSE(previewShown());
    mouse("'source', 60, 30");
    check("ids.source.dragging");
    EXPECT_TRUE(previewShown());
    mouse("'inner', 20, 30");
    check("ids.inner.dropHovered and not ids.outer.dropHovered");
    check("seen.value == value and seen.source == ids.source and not seen.external");
    mouse("'outer', 250, 150");
    check("ids.outer.dropHovered and not ids.inner.dropHovered");
    mouse("'inner', 20, 30");
    mouse("'inner', 20, 30", 0);
    check("not ids.inner.dropHovered and not ids.outer.dropHovered and not ids.source.dragging");
    check("last.value == value and last.x == 20 and last.y == 30 and last.source == ids.source");
    logged("dragging true; outer hover true; outer hover false; inner; dragging false"); // and no click
    EXPECT_FALSE(previewShown());
    frames(2);
    logged("");
}

TEST_F(DragDropTest, APressWithoutAMoveIsAClick) {
    build();
    press("'source'");
    mouse("'source'", 0);
    logged("clicked");
}

TEST_F(DragDropTest, ARefusedDragGoesToTheTargetAroundOrNowhere) {
    build();
    run("refuse = true");
    press("'source'");
    mouse("'inner'");
    check("ids.outer.dropHovered and not ids.inner.dropHovered");
    mouse("'inner'", 0);
    logged("dragging true; outer hover true; outer hover false; outer; dragging false");
    run("ids.outer.onDragOver = function() return false end; last = nil");
    press("'source'");
    mouse("'inner'");
    mouse("'inner'", 0);
    logged("dragging true; dragging false");
    check("last == nil");
}

TEST_F(DragDropTest, AnErrorInOnDragOverRefuses) {
    build();
    run("ids.outer.onDragOver = function() error('broken') end");
    press("'source'");
    mouse("'outer', 250, 150");
    check("not ids.outer.dropHovered");
    mouse("'outer', 250, 150", 0);
    logged("dragging true; dragging false");
    EXPECT_FALSE(luaui::errors().empty());
    luaui::clearErrors();
}

TEST_F(DragDropTest, EscapeCancelsAndReachesNothingElse) {
    build(std::string{scene} +
          R"(root = Column { root, Shortcut { "Escape", onActivated = function() say("shortcut") end } })");
    press("'source'");
    mouse("'inner'");
    key("Escape");
    check("not ids.source.dragging and not ids.inner.dropHovered");
    EXPECT_FALSE(previewShown());
    mouse("'inner'", 0);
    logged("dragging true; dragging false"); // no drop, and the shortcut didn't run
    key("Escape");
    logged("shortcut");
}

TEST_F(DragDropTest, EscapeLeavesADialogOpen) {
    build(R"(
        shown = state { open = true }
        dropped = 0
        root = Column { Dialog { title = "D", open = bind(shown, "open"),
            Box { id = "source", width = 60, height = 40, dragValue = "v" },
            Box { id = "target", width = 60, height = 40, onDropped = function() dropped = dropped + 1 end } } }
    )");
    frames(30);
    press("'source'");
    mouse("'target'");
    key("Escape");
    check("shown.open");
    mouse("'target'", 0);
    check("dropped == 0");
    press("'source'");
    mouse("'target'");
    mouse("'target'", 0);
    check("dropped == 1 and shown.open");
    key("Escape");
    check("not shown.open");
}

TEST_F(DragDropTest, WhatIsBehindADialogIsNoTarget) {
    build(R"(
        shown = state { open = true }
        got = 0
        root = Box { id = "page", width = 700, height = 500, onDropped = function() got = got + 1 end,
            Dialog { title = "D", open = bind(shown, "open"), Box { id = "source", width = 60, height = 40, dragValue = 1 } } }
    )");
    frames(30);
    press("'source'");
    mouse("'page', 5, 5");
    mouse("'page', 5, 5", 0);
    outside("over", "'page', 5, 5");
    outside("drop", "'page', 5, 5", "{ text = 'x' }");
    check("got == 0");
    run("shown.open = false");
    frames(60);
    outside("drop", "'page', 5, 5", "{ text = 'x' }");
    check("got == 1");
}

TEST_F(DragDropTest, AControlInsideKeepsItsPress) {
    build(R"(
        clicks = 0
        root = Column {
            Row { id = "row", dragValue = "row", dragging = false, spacing = 8,
                Text { id = "label", text = "Row" }, Button { id = "button", text = "B", onClicked = function() clicks = clicks + 1 end } },
            Button { id = "own", text = "Own", dragValue = 7, dragging = false, onClicked = function() clicks = clicks + 1 end },
        }
    )");
    press("'button'");
    mouse("'button', 20, 5");
    check("not ids.row.dragging");
    mouse("'button'", 0);
    check("clicks == 1");
    press("'label'");
    mouse("'label', 30, 30");
    check("ids.row.dragging");
    mouse("'label'", 0);
    // A button is dragged itself, and isn't clicked then.
    press("'own'");
    mouse("'own', 5, 5");
    check("ids.own.dragging");
    mouse("'own'", 0);
    check("clicks == 1 and not ids.own.dragging");
    press("'own'");
    mouse("'own'", 0);
    check("clicks == 2");
}

TEST_F(DragDropTest, NilOrFalseIsNotDraggable) {
    build(R"(
        offer = state { value = false }
        root = Box { id = "source", width = 60, height = 40, dragging = false, dragValue = bind(offer, "value") }
    )");
    press("'source'");
    mouse("'source', 5, 5");
    check("not ids.source.dragging");
    mouse("'source'", 0);
    run("offer.value = 'now'");
    press("'source'");
    mouse("'source', 5, 5");
    check("ids.source.dragging");
}

TEST_F(DragDropTest, DisabledElementsTakeNoPart) {
    build();
    run("ids.inner.enabled = false");
    press("'source'");
    mouse("'inner'");
    check("ids.outer.dropHovered and not ids.inner.dropHovered");
    mouse("'inner'", 0);
    logged("dragging true; outer hover true; outer hover false; outer; dragging false");
    run("ids.source.enabled = false");
    press("'source'");
    mouse("'outer'");
    mouse("'outer'", 0);
    logged("");
}

TEST_F(DragDropTest, TheSourceMayGoMidDrag) {
    build();
    press("'source'");
    mouse("'inner'");
    run("ids.source.visible = false; gone = ids.source");
    frames(3);
    check("gone.dragging and last == nil");
    EXPECT_TRUE(previewShown());
    mouse("'inner'");
    mouse("'inner'", 0);
    check("last.value == value and gone.dragging == false");
    logged("dragging true; outer hover true; outer hover false; inner; dragging false");
}

TEST_F(DragDropTest, ATargetMayGoMidDrag) {
    build();
    press("'source'");
    mouse("'outer', 250, 150");
    run("ids.outer.visible = false");
    frames(2);
    run("native.injectMouse(250, 200, false)");
    frames(2);
    check("last == nil and not ids.source.dragging");
}

TEST_F(DragDropTest, TheAppLosingTheFocusCancels) {
    build();
    press("'source'");
    mouse("'inner'");
    ImGui::GetIO().AddFocusEvent(false);
    frames(2);
    check("not ids.source.dragging and last == nil");
}

TEST_F(DragDropTest, BackCancels) {
    build();
    run("onBack(function() say('back'); return true end)");
    press("'source'");
    mouse("'inner'");
    key("AppBack");
    logged("dragging true; dragging false");
    mouse("'inner'", 0);
    check("last == nil");
}

TEST_F(DragDropTest, PreviewShowsAnElement) {
    build(R"(
        made = 0
        root = Box { id = "source", width = 120, height = 40, dragValue = "v",
            dragPreview = function(self) made = made + 1; return Row { id = "preview", Text { text = "Moving" } } end }
    )");
    check("made == 0");
    press("'source'");
    mouse("'source', 100, 30");
    mouse("'source', 110, 35");
    check("made == 1 and ui.rectOf('preview') ~= nil");
    mouse("'source'", 0);
    EXPECT_FALSE(previewShown());
}

TEST_F(DragDropTest, ABrokenPreviewIsReportedAndTheDragGoesOn) {
    build();
    run("ids.source.dragPreview = { __type = 'Nothing' }");
    press("'source'");
    mouse("'inner'");
    mouse("'inner'", 0);
    check("last.value == value");
    EXPECT_FALSE(luaui::errors().empty());
    luaui::clearErrors();
}

TEST_F(DragDropTest, ZoomAndScaleKeepPositionsInDp) {
    build();
    setZoom(1.5f);
    setContentScale(1.25f);
    frames(5);
    press("'source'");
    mouse("'inner', 20, 30");
    mouse("'inner', 20, 30", 0);
    check("math.abs(last.x - 20) < 1 and math.abs(last.y - 30) < 1");
    outside("drop", "'outer', 200, 150", "{ files = { 'a' } }");
    check("math.abs(last.x - 200) < 1 and math.abs(last.y - 150) < 1");
    setContentScale(1.0f);
}

namespace {

constexpr std::string_view list = R"(
    got = {}
    rows = {}
    for i = 1, 60 do
        rows[i] = Box { width = 280, height = 40, dragValue = i,
            onDropped = function(self, drop) got[#got + 1] = drop.value .. ">" .. i end }
    end
    root = Column { spacing = 8,
        ScrollView { id = "view", width = 300, height = 300, contentY = 0, spacing = 0, table.unpack(rows) },
        Box { id = "target", width = 300, height = 60, onDropped = function(self, drop) got[#got + 1] = drop.value end },
    }
)";

} // namespace

TEST_F(DragDropTest, AFingerScrollsTheViewAndDragsOnceHeld) {
    build(list);
    // Moved at once: the view scrolls, nothing is dragged.
    finger("down", "'view', 100, 200");
    for (const int y : {180, 150, 120, 90})
        finger("move", std::format("'view', 100, {}", y));
    check("ids.view.contentY > 50");
    EXPECT_FALSE(previewShown());
    finger("up", "'view', 100, 90");
    frames(120);
    check("#got == 0");
    // Held first: the row is dragged and the view stays.
    run("ids.view.contentY = 0");
    frames(3);
    finger("down", "'view', 100, 100");
    m_h.renderFrames("root", 30); // 0.5 s
    EXPECT_TRUE(previewShown());
    finger("move", "'view', 100, 150");
    check("ids.view.contentY == 0");
    finger("move", "'target'");
    finger("up", "'target'");
    check("#got == 1 and got[1] == 3");
    EXPECT_FALSE(previewShown());
}

TEST_F(DragDropTest, AFingerDragsAtOnceWhereNoViewScrolls) {
    build(list);
    finger("down", "'view', 50, 100");
    finger("move", "'view', 70, 100");
    finger("move", "'view', 100, 100"); // sideways: the view only scrolls up and down
    EXPECT_TRUE(previewShown());
    finger("move", "'target'");
    finger("up", "'target'");
    check("#got == 1 and got[1] == 3");
}

TEST_F(DragDropTest, AHeldFingerThatLiftsDropsNothing) {
    build(list);
    finger("down", "'view', 100, 100");
    frames(30);
    EXPECT_TRUE(previewShown());
    finger("up", "'view', 100, 100");
    check("#got == 0");
    EXPECT_FALSE(previewShown());
}

TEST_F(DragDropTest, AHeldFingerAsksForTheFrameThatPicksItUp) {
    build(list);
    finger("down", "'view', 100, 100");
    EXPECT_LT(secondsUntilFrame(), 0.5);
}

TEST_F(DragDropTest, NearAnEdgeTheViewScrollsAndTheSourceMayBeCulled) {
    build(list);
    press("'view', 100, 20");
    mouse("'view', 100, 60");
    check("ids.view.contentY == 0");
    mouse("'view', 100, 290");
    frames(120);
    check("ids.view.contentY > 400"); // the first row is far out of view, culled
    EXPECT_TRUE(previewShown());
    mouse("'view', 100, 150");
    run("before = ids.view.contentY");
    frames(10);
    check("ids.view.contentY == before"); // and stops away from the edge
    mouse("'view', 100, 150", 0);
    check("#got == 1 and got[1]:match('^1>') and tonumber(got[1]:match('>(%d+)')) > 10");
}

TEST_F(DragDropTest, AListViewsItemsAreDraggedByAFingerAndScrolledAway) {
    build(R"(
        got = {}
        root = Column { spacing = 8,
            ListView { id = "view", width = 300, height = 300, itemHeight = 40, contentY = 0, model = 500,
                delegate = function(i) return Box { width = 280, height = 40, dragValue = i } end },
            Box { id = "target", width = 300, height = 60, onDropped = function(self, drop) got[#got + 1] = drop.value end },
        }
    )");
    finger("down", "'view', 100, 250");
    for (const int y : {230, 190, 150})
        finger("move", std::format("'view', 100, {}", y));
    check("ids.view.contentY > 50");
    finger("up", "'view', 100, 150");
    frames(120);
    check("#got == 0");
    run("ids.view.contentY = 0");
    frames(3);
    finger("down", "'view', 100, 100");
    frames(30);
    finger("move", "'view', 100, 295");
    frames(120); // the item is gone, its element too
    run("collectgarbage()");
    check("ids.view.contentY > 400");
    finger("move", "'target'");
    finger("up", "'target'");
    check("#got == 1 and got[1] == 3");
}

TEST_F(DragDropTest, TheWheelStillScrolls) {
    build(list);
    press("'view', 100, 100");
    mouse("'view', 100, 150");
    run("local x, y = at('view', 100, 150); native.injectMouse(x, y, nil, -2)");
    frames(20);
    check("ids.view.contentY > 0");
    EXPECT_TRUE(previewShown());
}

TEST_F(DragDropTest, FilesAndTextFromAnotherProgram) {
    build();
    EXPECT_TRUE(drop::dropsWanted());
    outside("over", "'inner', 10, 12");
    check("ids.inner.dropHovered and seen.external and seen.files == nil and seen.value == nil and seen.x == 10");
    EXPECT_FALSE(previewShown());
    outside("over", "'outer', 250, 150");
    check("ids.outer.dropHovered and not ids.inner.dropHovered");
    outside("leave", "'outer'");
    check("not ids.outer.dropHovered");
    logged("outer hover true; outer hover false");
    outside("over", "'inner', 10, 12");
    outside("drop", "'inner', 10, 12", "{ files = { 'C:/a.txt', 'C:/ä b.png' } }");
    check("last.external and #last.files == 2 and last.files[2] == 'C:/ä b.png' and last.text == nil and last.y == 12");
    check("seen.files ~= nil and not ids.inner.dropHovered"); // asked again, with what it is
    outside("drop", "'outer', 250, 150", "{ text = 'two\\nlines' }");
    check("last.text == 'two\\nlines' and last.files == nil");
    logged("inner; outer");
    frames(3);
    logged("");
}

TEST_F(DragDropTest, ARefusedDropFromAnotherProgram) {
    build();
    run("ids.outer.onDragOver = function(self, drop) return drop.files == nil end; refuse = true");
    outside("over", "'inner'");
    check("ids.outer.dropHovered"); // not known yet what it is
    outside("drop", "'inner'", "{ files = { 'a' } }");
    logged("outer hover true; outer hover false");
    check("last == nil");
}

TEST_F(DragDropTest, ADropAndTheNextDragInOneFrame) {
    build();
    drop::dropped({60.0f, 100.0f}, {.files = {}, .text = "first"});
    drop::over({60.0f, 100.0f});
    frames(2);
    check("last.text == 'first' and ids.inner.dropHovered");
}

TEST_F(DragDropTest, DropsAreWantedOnlyOnceSomethingTakesThem) {
    static int calls = 0;
    calls = 0;
    drop::setWantHandler([](bool) { ++calls; });
    build("root = Column { Text { text = 'x' }, Box { width = 20, height = 20, dragValue = 1 } }");
    EXPECT_FALSE(drop::dropsWanted());
    build();
    EXPECT_TRUE(drop::dropsWanted());
    EXPECT_EQ(calls, 1);
    drop::setWantHandler(nullptr);
}

TEST_F(DragDropTest, AReloadMidDragForgetsIt) {
    build();
    press("'source'");
    mouse("'inner'");
    EXPECT_EQ(m_h.reload(scene), "");
    build("");
    EXPECT_FALSE(previewShown());
    mouse("'inner'", 0);
    check("last == nil and not ids.source.dragging");
    logged("");
    press("'source'");
    mouse("'inner'");
    mouse("'inner'", 0);
    check("last.value == value");
}

TEST_F(DragDropTest, AFunctionBindingIsToldOnce) {
    build(R"(
        calls = 0
        root = Column { Box { id = "source", width = 60, height = 40, dragValue = 1 },
            Box { id = "target", width = 60, height = 40, dropHovered = function() return false end,
                onDropHoveredChanged = function() calls = calls + 1 end, onDropped = function() end } }
    )");
    press("'source'");
    mouse("'target'");
    frames(5);
    check("calls == 1");
    mouse("'target'", 0);
    check("calls == 2");
}

// One target table in two places is one target, drop-hovered while a drag is over either copy: the copy it isn't over
// doesn't undo it, whichever copy comes first. (It did: `dropHovered` flipped twice a frame during the drag, and
// onDropHoveredChanged ran on each flip.) Its fall comes at the end of the frame, after a drop's onDropped.
TEST_F(DragDropTest, AnElementInTwoPlacesIsDropHoveredWhileEitherCopyIs) {
    build(R"(
        log = {}
        function say(...) log[#log + 1] = table.concat({...}, " ") end
        function logged() local s = table.concat(log, "; "); log = {}; return s end
        target = Box { width = 200, height = 40, dropHovered = false,
            onDropHoveredChanged = function(self, on) say("hover", tostring(on)) end,
            onDropped = function() say("dropped") end }
        root = Column { spacing = 10,
            Box { id = "source", width = 100, height = 40, dragValue = 1 },
            Column { id = "first", target },
            Column { id = "second", target },
            Box { id = "away", width = 200, height = 40 } }
    )");
    for (const std::string_view name : {"'first'", "'second'"}) {
        SCOPED_TRACE(name);
        const std::string copy = std::format("{}, 30, 20", name); // on the target, in the copy's column
        press("'source'");
        mouse(copy);
        check("target.dropHovered");
        logged("hover true");
        for (int i = 0; i < 10; ++i) {
            frames();
            check("target.dropHovered");
        }
        mouse(std::format("{}, 150, 10", name)); // on over the same copy
        check("target.dropHovered");
        logged("");
        mouse("'away'");
        check("not target.dropHovered");
        logged("hover false");
        mouse(copy);
        check("target.dropHovered");
        mouse(copy, 0);
        check("not target.dropHovered");
        logged("hover true; dropped; hover false");
        frames(3);
        logged("");
    }
}

TEST_F(DragDropTest, SelectableTextInsideASourceDragsIt) {
    build(R"(
        draggable = true
        root = Column { spacing = 10,
            Box { id = "source", width = 300, height = 40, dragging = false,
                dragValue = function() return draggable and "x" end,
                Text { "The quick brown fox", id = "text", selectable = true } },
            Box { id = "target", width = 300, height = 100, onDropped = function(self, drop) got = drop.value end } }
    )");
    // Whether the pointer moves by little steps or at once past the distance the text selects from.
    for (const std::string_view first : {"'text', 15, 8", "'text', 60, 8"}) {
        SCOPED_TRACE(first);
        run("got = nil");
        press("'text', 10, 8");
        mouse(first);
        mouse("'text', 70, 8");
        check("ids.source.dragging and ids.text:selectedText() == ''");
        mouse("'target'");
        mouse("'target'", 0);
        check("got == 'x' and not ids.source.dragging and ids.text:selectedText() == ''");
        m_h.renderFrames("root", 60); // not a double click
    }
    // Not draggable now: the text selects.
    run("draggable = false");
    press("'text', 1, 8");
    mouse("'text', 70, 8");
    mouse("'text', 70, 8", 0);
    check("not ids.source.dragging and ids.text:selectedText() ~= ''");
}
