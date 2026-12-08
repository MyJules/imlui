// SDL's drop events turned into what imlui.input.drop_input holds (imlui.platform.drop_events), with events made here:
// no window, nothing is dropped on the desktop.
#include <gtest/gtest.h>

#include <SDL3/SDL_events.h>

import std;

import imlui.input.drop_input;
import imlui.platform.drop_events;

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
