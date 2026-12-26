// Tests for the video feature's queue and presenter (imlui.features.video.queue, .presenter) on a simulated clock: each
// frame at its time, late ones passed over, a seek, the bound, the frames the app is asked to render, and a producer on
// a thread of its own. No codec: the frames are made here.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.features.linked;
import imlui.features.video.frame;
import imlui.features.video.presenter;
import imlui.features.video.queue;
import imlui.image.stream_texture;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;
import imlui.test.post_waiter;
import imlui.testing.headless_frame;
import imlui.testing.rasterizer;

using namespace imlui;
using namespace imlui::video;
using Push = FrameQueue::Push;

namespace {

constexpr int videoWidth = 8;
constexpr int videoHeight = 6;
constexpr double sourceRate = 30.0;
constexpr double noFrame = std::numeric_limits<double>::infinity();

/// A converted frame whose red says which it is.
StoredFrame numbered(int number, double time) {
    StoredFrame frame{.time = time, .width = videoWidth, .height = videoHeight};
    for (int i = 0; i < videoWidth * videoHeight; ++i)
        frame.pixels.append_range(std::array<std::uint8_t, 4>{static_cast<std::uint8_t>(number), 0, 0, 255});
    return frame;
}

StoredFrame numbered(int number) { return numbered(number, number / sourceRate); }

/// A frame still in its producer's memory, gray: `luma` in full range.
Frame grayNv12(std::uint8_t luma, double time) {
    struct Memory {
        std::vector<std::uint8_t> y;
        std::vector<std::uint8_t> uv;
    };
    auto memory = std::make_shared<Memory>(std::vector<std::uint8_t>(videoWidth * videoHeight, luma),
                                           std::vector<std::uint8_t>(videoWidth * videoHeight / 2, 128));
    return {.time = time,
            .width = videoWidth,
            .height = videoHeight,
            .layout = PixelLayout::Nv12,
            .planes = {{{.data = memory->y.data(), .stride = videoWidth},
                        {.data = memory->uv.data(), .stride = videoWidth}}},
            .color = {.fullRange = true},
            .keepAlive = memory};
}

int numberOf(const std::optional<QueuedFrame>& frame) {
    return frame ? int{std::get<StoredFrame>(*frame).pixels[0]} : -1;
}

/// A video's element in short: a presenter drawn at (0, 0) in each frame that renders it, its source's clock the app's
/// from `startedAt`.
struct VideoStage {
    std::shared_ptr<FrameQueue> queue;
    FramePresenter presenter;
    bool rendered = true;
    bool running = true;
    double position = 0;
    int frames = 0;
    int changes = 0;
    imlui::testing::RasterImage shot;
    imlui::testing::HeadlessFrame h{imlui::testing::HeadlessFrame::Options{
        .width = 60,
        .height = 40,
        .textureBackend = true,
        .keepTextures = true,
        .afterTree =
            [this] {
                if (!rendered) return;
                if (presenter.present(position, running)) ++changes;
                if (presenter.texture().width() == 0) return;
                ImGui::GetForegroundDrawList()->AddImage(
                    presenter.texture().texture(), {0, 0},
                    {static_cast<float>(videoWidth), static_cast<float>(videoHeight)});
            },
        .afterRender = [this] { shot = imlui::testing::rasterize(*ImGui::GetDrawData(), h.textures()); }}};

    explicit VideoStage(FrameQueue::Options options = {})
        : queue{std::make_shared<FrameQueue>(options)}, presenter{queue} {
        frame(); // what the harness itself asks for at first
        runPosted();
        clearFrameRequests();
        frames = 0;
    }

    /// A frame like the Engine's: it serves the requests made before it.
    void frame() {
        beginFrameRequests();
        h.renderFrame("nothing");
        ++frames;
    }
    /// The Engine's loop for `seconds`: it sleeps until a frame is asked for, and the video's clock runs on.
    /// `eachFrame` is the decoder's turn after each.
    void loop(double seconds, const std::function<void()>& eachFrame = {}) {
        double left = seconds;
        while (true) {
            runPosted();
            const double wait = std::max(0.0, secondsUntilFrame());
            if (wait >= left) break;
            advance(wait);
            left -= wait;
            frame();
            if (eachFrame) eachFrame();
        }
        advance(left);
    }
    void advance(double seconds) {
        h.advanceTime(seconds);
        if (running) position += seconds;
    }
    [[nodiscard]] int shownRed() const { return shot.rgba[0]; }
};

} // namespace

TEST(VideoFeature, IsLinkedWithAudio) {
    EXPECT_NE(linkedFeature("video"), nullptr);
    EXPECT_NE(linkedFeature("audio"), nullptr) << "video DEPENDS audio";
}

TEST(VideoQueue, GivesTheFrameOfItsTime) {
    FrameQueue queue;
    const std::uint64_t g = queue.generation();
    for (int i = 1; i <= 4; ++i)
        EXPECT_EQ(queue.push(numbered(i), g), Push::Queued);

    EXPECT_FALSE(queue.take(0).has_value());
    EXPECT_NEAR(queue.secondsUntilNext(0), 1 / sourceRate, 1e-9);
    EXPECT_EQ(numberOf(queue.take(1 / sourceRate)), 1);
    EXPECT_FALSE(queue.take(1 / sourceRate).has_value()) << "a frame is given once";
    // A rounding error early is on time.
    EXPECT_EQ(numberOf(queue.take(2 / sourceRate - 0.0005)), 2);
    EXPECT_EQ(queue.dropped(), 0U);
    // Late: the newest due one, the one before it passed over.
    EXPECT_EQ(queue.secondsUntilNext(10), 0);
    EXPECT_EQ(numberOf(queue.take(10)), 4);
    EXPECT_EQ(queue.dropped(), 1U);
    EXPECT_EQ(queue.size(), 0U);
    EXPECT_EQ(queue.secondsUntilNext(10), noFrame);
    runPosted();
}

TEST(VideoQueue, IsBounded) {
    FrameQueue file{{.capacity = 2}};
    EXPECT_EQ(file.push(numbered(1), 1), Push::Queued);
    EXPECT_EQ(file.push(numbered(2), 1), Push::Queued);
    EXPECT_EQ(file.push(numbered(3), 1), Push::Full);
    EXPECT_EQ(file.pushConverted(grayNv12(3, 1), 1), Push::Full);
    EXPECT_EQ(numberOf(file.take(10)), 2);

    // A camera's: the newest frames stay.
    FrameQueue live{{.capacity = 2, .dropOldest = true}};
    for (int i = 1; i <= 5; ++i)
        EXPECT_EQ(live.push(numbered(i), 1), Push::Queued);
    EXPECT_EQ(live.size(), 2U);
    EXPECT_EQ(live.dropped(), 3U);
    EXPECT_EQ(numberOf(live.take(4 / sourceRate)), 4);
    EXPECT_EQ(numberOf(live.take(5 / sourceRate)), 5);

    EXPECT_EQ(FrameQueue{{.capacity = 0}}.capacity(), 1U);
    runPosted();
}

TEST(VideoQueue, ASeekStartsOver) {
    FrameQueue queue;
    const std::uint64_t before = queue.generation();
    const Frame raw = grayNv12(50, 0.1);
    const std::weak_ptr<void> memory = raw.keepAlive;
    ASSERT_EQ(queue.push(Frame{raw}, before), Push::Queued);
    ASSERT_EQ(queue.push(numbered(2, 0.2), before), Push::Queued);
    EXPECT_EQ(memory.use_count(), 2);

    const std::uint64_t after = queue.newGeneration();
    EXPECT_EQ(after, queue.generation());
    EXPECT_EQ(queue.size(), 0U);
    EXPECT_EQ(memory.use_count(), 1) << "the producer's memory is let go";
    // The decoder's last frame of the old place, still on its way.
    EXPECT_EQ(queue.push(numbered(3, 0.3), before), Push::Stale);
    EXPECT_EQ(queue.pushConverted(raw, before), Push::Stale);
    EXPECT_FALSE(queue.waitForRoom(before));
    // Back to an earlier time: its frames are taken as they come due.
    EXPECT_EQ(queue.push(numbered(9, 0.05), after), Push::Queued);
    EXPECT_EQ(numberOf(queue.take(0.05)), 9);
    runPosted();
}

TEST(VideoQueue, ConvertsIntoTheBuffersGivenBack) {
    FrameQueue queue{{.capacity = 2}};
    std::vector<std::uint8_t> shown(videoWidth * videoHeight * 4);
    const std::uint8_t* const memory = shown.data();
    queue.recycle(std::move(shown));
    ASSERT_EQ(queue.pushConverted(grayNv12(77, 0), 1), Push::Queued);
    auto taken = queue.take(0);
    ASSERT_TRUE(taken.has_value());
    const auto& frame = std::get<StoredFrame>(*taken);
    EXPECT_EQ(frame.pixels.data(), memory);
    EXPECT_EQ(frame.pixels[0], 77);
    EXPECT_EQ(frame.pixels[3], 255);

    // At most one more than the frames that wait, however many come back.
    for (int i = 0; i < 10; ++i)
        queue.recycle(std::vector<std::uint8_t>(100));
    EXPECT_EQ(queue.bytes(), 300U);
    // A video of another size: the old ones go.
    EXPECT_EQ(queue.buffer(200).size(), 200U);
    EXPECT_EQ(queue.bytes(), 0U);

    Frame broken = grayNv12(1, 1);
    broken.planes[0].data = nullptr;
    EXPECT_EQ(queue.pushConverted(broken, 1), Push::Invalid);
    EXPECT_EQ(queue.size(), 0U);
    runPosted();
}

// The main loop is woken once, by the frame that finds the queue empty.
TEST(VideoQueue, WakesTheLoopOnceWhenItFills) {
    runPosted();
    clearFrameRequests();
    FrameQueue queue;
    for (int i = 1; i <= 3; ++i)
        ASSERT_EQ(queue.push(numbered(i), 1), Push::Queued);
    EXPECT_EQ(postedCount(), 1U);
    EXPECT_FALSE(frameRequested());
    runPosted();
    EXPECT_TRUE(frameRequested());
    EXPECT_EQ(numberOf(queue.take(1 / sourceRate)), 1);
    ASSERT_EQ(queue.push(numbered(4), 1), Push::Queued);
    EXPECT_EQ(postedCount(), 0U) << "it wasn't empty";
    EXPECT_EQ(numberOf(queue.take(10)), 4);
    ASSERT_EQ(queue.push(numbered(5), 1), Push::Queued);
    EXPECT_EQ(postedCount(), 1U);
    runPosted();
    clearFrameRequests();
}

// A decoder on its own thread, a slow consumer: every frame comes, in order, never more than the bound at once; then a
// seek and the close each let a waiting decoder go.
TEST(VideoQueue, ADecoderWaitsForRoom) {
    FrameQueue queue{{.capacity = 3}};
    constexpr int frames = 100;
    std::atomic<bool> seekSeen = false;
    std::jthread decoder{[&] {
        const std::uint64_t first = queue.generation();
        for (int i = 1; i <= frames; ++i) {
            if (!queue.waitForRoom(first)) return;
            if (queue.push(numbered(i, i), first) != Push::Queued) return;
        }
        // Goes on until the seek.
        for (int i = frames + 1; queue.waitForRoom(first); ++i)
            (void)queue.push(numbered(0, i), first);
        const std::uint64_t second = queue.generation();
        seekSeen = second != first;
        // And after it until the close.
        for (int i = 1; queue.waitForRoom(second); ++i)
            (void)queue.push(numbered(200, i), second);
    }};
    test::PostWaiter posts;
    int next = 1;
    EXPECT_TRUE(posts.runUntil([&] {
        while (next <= frames) {
            EXPECT_LE(queue.size(), 3U);
            const auto frame = queue.take(next);
            if (!frame) return false; // the next post says there is one
            EXPECT_EQ(numberOf(frame), next);
            ++next;
        }
        return true;
    }));
    queue.newGeneration();
    EXPECT_TRUE(posts.runUntil([&] { return queue.size() > 0; }));
    EXPECT_EQ(numberOf(queue.take(1)), 200);
    queue.close();
    decoder.join();
    EXPECT_TRUE(seekSeen);
    EXPECT_TRUE(queue.closed());
    EXPECT_EQ(queue.push(numbered(1), queue.generation()), Push::Closed);
    runPosted();
    clearFrameRequests();
}

// Each frame on screen at its time, the app rendering at the video's rate; when no frame waits, not at all.
TEST(VideoPresenter, PlaysAtTheSourcesRate) {
    VideoStage s;
    int next = 0;
    const auto decode = [&] {
        while (next < 30 && s.queue->push(numbered(next + 1, next / sourceRate), 1) == Push::Queued)
            ++next;
    };
    decode();
    s.loop(0.0005, decode); // the wake's frame
    EXPECT_EQ(s.shownRed(), 1);
    s.loop(0.5, decode);
    EXPECT_EQ(s.shownRed(), 16);
    EXPECT_NEAR(s.presenter.shownTime().value_or(-1), 0.5, 1e-6);
    s.loop(2.5, decode); // the 30 frames last one second: the rest is quiet
    EXPECT_EQ(s.shownRed(), 30) << "the last frame stays";
    EXPECT_EQ(s.changes, 30);
    EXPECT_EQ(s.frames, 30);
    EXPECT_EQ(s.queue->dropped(), 0U);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
}

// An element that isn't rendered takes nothing and asks for nothing; shown again, it is at the clock's frame.
TEST(VideoPresenter, HiddenItAsksForNothing) {
    VideoStage s;
    for (int i = 0; i < 4; ++i)
        ASSERT_EQ(s.queue->push(numbered(i + 1, i / sourceRate), 1), Push::Queued);
    s.rendered = false;
    s.loop(1.0);
    EXPECT_EQ(s.frames, 1) << "the wake's frame alone";
    EXPECT_EQ(s.queue->size(), 4U);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
    s.rendered = true;
    s.frame();
    EXPECT_EQ(s.shownRed(), 4);
    EXPECT_EQ(s.changes, 1);
    EXPECT_EQ(s.queue->dropped(), 3U);
}

TEST(VideoPresenter, PausedItAsksForNothing) {
    VideoStage s;
    s.running = false;
    for (int i = 0; i < 3; ++i)
        ASSERT_EQ(s.queue->push(numbered(i + 1, i / sourceRate), 1), Push::Queued);
    s.loop(1.0);
    EXPECT_EQ(s.shownRed(), 1);
    EXPECT_EQ(s.frames, 1);
    EXPECT_EQ(secondsUntilFrame(), noFrame);
}

// A seek: the picture stays until the new place's first frame.
TEST(VideoPresenter, SeeksToTheNewPlace) {
    VideoStage s;
    ASSERT_EQ(s.queue->push(numbered(1, 0), 1), Push::Queued);
    ASSERT_EQ(s.queue->push(numbered(2, 0.5), 1), Push::Queued);
    s.loop(0.1);
    EXPECT_EQ(s.shownRed(), 1);
    const std::uint64_t generation = s.queue->newGeneration();
    s.position = 60;
    s.loop(0.2);
    EXPECT_EQ(s.shownRed(), 1);
    EXPECT_EQ(s.queue->push(numbered(3, 0.6), 1), Push::Stale);
    ASSERT_EQ(s.queue->push(numbered(70, 60.25), generation), Push::Queued);
    s.loop(0.1);
    EXPECT_EQ(s.shownRed(), 70);
}

// A frame nobody converted is converted here, and the shown buffers go round.
TEST(VideoPresenter, TakesFramesAsTheyAre) {
    VideoStage s;
    Frame raw = grayNv12(90, 0);
    raw.rotation = Rotation::Clockwise90;
    const std::weak_ptr<void> memory = raw.keepAlive;
    ASSERT_EQ(s.queue->push(std::move(raw), 1), Push::Queued);
    s.loop(0.01);
    EXPECT_EQ(s.shownRed(), 90);
    EXPECT_EQ(s.presenter.rotation(), Rotation::Clockwise90);
    EXPECT_TRUE(memory.expired());
    ASSERT_EQ(s.queue->pushConverted(grayNv12(120, 0.02), 1), Push::Queued);
    s.loop(0.05);
    EXPECT_EQ(s.shownRed(), 120);
    EXPECT_EQ(s.queue->bytes(), rgbaBytes(videoWidth, videoHeight)) << "the first one's buffer, for the next";
}

TEST(VideoPresenter, SaysWhyAFrameDoesntShow) {
    VideoStage s;
    s.presenter.texture().setMaxTextureSize([] { return 16; });
    ASSERT_EQ(s.queue->push(numbered(5, 0), 1), Push::Queued);
    s.loop(0.01);
    constexpr int tooWide = StreamTexture::guaranteedTextureSize + 1;
    StoredFrame wide{.time = 0.02, .width = tooWide, .height = 1};
    wide.pixels.resize(rgbaBytes(tooWide, 1));
    ASSERT_EQ(s.queue->push(std::move(wide), 1), Push::Queued);
    s.loop(0.05);
    EXPECT_NE(s.presenter.error(), "");
    EXPECT_EQ(s.shownRed(), 5) << "the frame before stays";
    ASSERT_EQ(s.queue->push(numbered(6, 0.1), 1), Push::Queued);
    s.loop(0.1);
    EXPECT_EQ(s.presenter.error(), "");
    EXPECT_EQ(s.shownRed(), 6);
}
