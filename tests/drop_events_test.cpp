// SDL's drop events turned into what imlui.input.drop_input holds (imlui.platform.drop_events), with events made here:
// no window, nothing is dropped on the desktop. DropEventsWindowTest opens a hidden window with a renderer: label `gl`
// (tests/CMakeLists.txt's window_suite).
#include <gtest/gtest.h>

#include <SDL3/SDL_events.h>

import std;

import imlui.input.drop_input;
import imlui.platform.drop_events;
import imlui.platform.leak_report;
import imlui.platform.sdl_window;

using namespace imlui;

namespace {

bool send(SDL_EventType type, float x = 0.0f, float y = 0.0f, const char* data = nullptr, SDL_WindowID window = 1) {
    SDL_Event e{};
    e.type = type;
    e.drop.windowID = window;
    e.drop.x = x;
    e.drop.y = y;
    e.drop.data = data;
    return platform::forwardDropEvent(e);
}

class DropEventsTest : public ::testing::Test {
protected:
    void SetUp() override { drop::reset(); }
    void TearDown() override { drop::reset(); }
};

} // namespace

TEST_F(DropEventsTest, FilesComeTogether) {
    send(SDL_EVENT_DROP_BEGIN);
    EXPECT_FALSE(drop::waiting());
    EXPECT_TRUE(send(SDL_EVENT_DROP_POSITION, 10.0f, 20.0f));
    const drop::Frame over = drop::take();
    EXPECT_TRUE(over.over);
    EXPECT_EQ(over.at.x, 10.0f);
    EXPECT_FALSE(over.content);
    EXPECT_FALSE(send(SDL_EVENT_DROP_FILE, 10.0f, 20.0f, "a"));
    EXPECT_FALSE(send(SDL_EVENT_DROP_FILE, 10.0f, 20.0f, "b"));
    EXPECT_TRUE(send(SDL_EVENT_DROP_COMPLETE, 12.0f, 22.0f));
    const drop::Frame dropped = drop::take();
    ASSERT_TRUE(dropped.content);
    EXPECT_EQ(dropped.content->files, (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(dropped.at.y, 22.0f);
    EXPECT_FALSE(drop::waiting());
}

TEST_F(DropEventsTest, TextLinesAreJoined) {
    send(SDL_EVENT_DROP_BEGIN);
    for (const char* line : {"one", "", "three"})
        send(SDL_EVENT_DROP_TEXT, 0.0f, 0.0f, line);
    send(SDL_EVENT_DROP_COMPLETE);
    const drop::Frame dropped = drop::take();
    ASSERT_TRUE(dropped.content);
    EXPECT_EQ(dropped.content->text, "one\n\nthree");
    EXPECT_TRUE(dropped.content->files.empty());
}

TEST_F(DropEventsTest, WindowsLineEndsInTheTextBecomeNewlines) {
    send(SDL_EVENT_DROP_BEGIN);
    send(SDL_EVENT_DROP_TEXT, 0.0f, 0.0f, "one\r\n\r\nthree\nfour");
    send(SDL_EVENT_DROP_COMPLETE);
    const drop::Frame dropped = drop::take();
    ASSERT_TRUE(dropped.content);
    EXPECT_EQ(dropped.content->text, "one\n\nthree\nfour");
}

TEST_F(DropEventsTest, TwoDropsBeforeAFrameAreBothSeen) {
    for (const char* file : {"a", "b"}) {
        send(SDL_EVENT_DROP_BEGIN);
        send(SDL_EVENT_DROP_FILE, 0.0f, 0.0f, file);
        send(SDL_EVENT_DROP_COMPLETE);
    }
    for (const char* file : {"a", "b"}) {
        const drop::Frame dropped = drop::take();
        ASSERT_TRUE(dropped.content);
        EXPECT_EQ(dropped.content->files, std::vector<std::string>{file});
    }
    EXPECT_FALSE(drop::waiting());
}

TEST_F(DropEventsTest, ADragThatLeftAndAFileOpenedWithTheAppDropNothing) {
    send(SDL_EVENT_DROP_BEGIN);
    send(SDL_EVENT_DROP_POSITION, 10.0f, 20.0f);
    EXPECT_TRUE(send(SDL_EVENT_DROP_COMPLETE));
    EXPECT_FALSE(drop::waiting());
    send(SDL_EVENT_DROP_BEGIN, 0.0f, 0.0f, nullptr, 0);
    send(SDL_EVENT_DROP_FILE, 0.0f, 0.0f, "a", 0);
    send(SDL_EVENT_DROP_COMPLETE, 0.0f, 0.0f, nullptr, 0);
    EXPECT_FALSE(drop::waiting());
}

// A window passes what the app wants to SDL (followWantedDrops()) until it is destroyed: after SDL_Quit() an element
// that wants drops, or stops wanting them, leaves SDL alone. Telling SDL to disable its drop events then made a block
// SDL keeps for disabled events, which nothing frees once SDL quit: the exit leak report found it when a drop target's
// test ran after a window's in one process.
TEST(DropEventsWindowTest, AfterTheWindowIsDestroyedWantingDropsLeavesSdlAlone) {
    drop::reset();
    {
        platform::SdlWindow window;
        ASSERT_TRUE(window.create({.title = "imlui drop events test", .width = 200, .height = 100, .visible = false}));
        ASSERT_TRUE(window.open(platform::GraphicsApi::OpenGL));
        drop::wantDrops();
        EXPECT_TRUE(SDL_EventEnabled(SDL_EVENT_DROP_FILE));
        drop::unwantDrops();
        EXPECT_FALSE(SDL_EventEnabled(SDL_EVENT_DROP_FILE));
        window.destroy();
    }
    const platform::HeapCheckpoint since = platform::heapCheckpoint();
    drop::wantDrops();
    drop::unwantDrops();
    EXPECT_EQ(platform::leaksSince(since).blocks, 0u);
    EXPECT_TRUE(SDL_EventEnabled(SDL_EVENT_DROP_FILE)); // SDL_Quit() enabled every event again, and nothing disabled it
    EXPECT_TRUE(SDL_EventEnabled(SDL_EVENT_DROP_TEXT));
    drop::reset();
}
