// gpu_texture_uploads_test.cpp: ImGui's textures on SDL_GPU (imlui.platform.gpu_texture_uploads), a frame's uploads in
// a batch through one staging buffer that is kept: what each status turns into, how many submissions a batch takes, and
// the pixels read back from the GPU (new textures of odd sizes, partial updates, a texture larger than the buffer).
// Then the window's renderer with hundreds of images in a frame, which prints the process's private bytes. Needs a GPU
// SDL_GPU can drive: label `gl`.
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.image.stream_texture;
import imlui.platform.gpu_texture_uploads;
import imlui.platform.memory;
import imlui.platform.sdl_window;
import imlui.test.gpu_device;

using imlui::platform::GpuTextureUploader;
using imlui::platform::GpuTextureUploads;
using imlui::platform::GraphicsApi;
using Window = imlui::platform::SdlWindow;

namespace {

using Rect = decltype(ImTextureData::UpdateRect);

/// A texture with its pixels, `seed` making each one's its own.
std::unique_ptr<ImTextureData> gpuTestTexture(int width, int height, int seed) {
    auto texture = std::make_unique<ImTextureData>();
    texture->Create(ImTextureFormat_RGBA32, width, height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            auto* pixel = static_cast<std::uint8_t*>(texture->GetPixelsAt(x, y));
            pixel[0] = static_cast<std::uint8_t>(x + seed);
            pixel[1] = static_cast<std::uint8_t>(y * 3 + seed);
            pixel[2] = static_cast<std::uint8_t>(seed * 7);
            pixel[3] = static_cast<std::uint8_t>(255 - x - y);
        }
    return texture;
}

std::vector<std::uint8_t> cpuPixels(const ImTextureData& texture) {
    const auto* pixels = static_cast<const std::uint8_t*>(texture.Pixels);
    return {pixels, pixels + texture.GetSizeInBytes()};
}

class GpuTextureUploadsTest : public ::testing::Test {
protected:
    // One device for the suite: making one takes a second or more.
    static void SetUpTestSuite() { m_device = new imlui::test::GpuDevice; }
    static void TearDownTestSuite() {
        delete m_device;
        m_device = nullptr;
    }
    void SetUp() override {
        if (!m_device->get()) GTEST_SKIP() << "no SDL_GPU device: " << m_device->error();
        m_uploader.emplace(m_device->get());
    }
    void TearDown() override {
        // Destroyed as ImGui asks (a frame unused), as the device would at the end anyway.
        for (const auto& texture : m_textures)
            if (texture->Status == ImTextureStatus_OK) {
                texture->WantDestroyNextFrame = true; // so it isn't asked for again, though it has its pixels
                texture->Status = ImTextureStatus_WantDestroy;
                texture->UnusedFrames = 1;
            }
        if (m_uploader) (void)update();
    }

    ImTextureData& add(int width, int height) {
        m_textures.push_back(gpuTestTexture(width, height, static_cast<int>(m_textures.size())));
        return *m_textures.back();
    }
    GpuTextureUploads update() {
        std::vector<ImTextureData*> list;
        for (const auto& texture : m_textures)
            list.push_back(texture.get());
        return m_uploader->update(list);
    }
    /// The GPU's pixels are the texture's.
    void expectOnGpu(const ImTextureData& texture) {
        ASSERT_EQ(texture.Status, ImTextureStatus_OK);
        ASSERT_NE(texture.GetTexID(), imgui::invalidTextureId);
        const std::vector<std::uint8_t> gpu = m_device->read(texture.GetTexID(), texture.Width, texture.Height);
        ASSERT_FALSE(gpu.empty());
        EXPECT_TRUE(gpu == cpuPixels(texture)) << texture.Width << " x " << texture.Height;
    }

    static inline imlui::test::GpuDevice* m_device = nullptr;
    std::optional<GpuTextureUploader> m_uploader;
    std::vector<std::unique_ptr<ImTextureData>> m_textures;
};

} // namespace

// A few icons in a frame: one command buffer, from a staging buffer their size (a power of two).
TEST_F(GpuTextureUploadsTest, AFewNewTexturesGoInOneSubmission) {
    for (int i = 0; i < 10; ++i)
        add(96, 96);
    const GpuTextureUploads done = update();
    EXPECT_FALSE(done.failed);
    EXPECT_EQ(done.created, 10);
    EXPECT_EQ(done.copies, 10);
    EXPECT_EQ(done.submissions, 1);
    // Rows of 384 bytes padded to 256-byte multiples, for Direct3D 12.
    EXPECT_EQ(done.bytes, std::size_t{10} * 512 * 96);
    EXPECT_EQ(m_uploader->stagingBytes(), std::bit_ceil(std::size_t{10} * 512 * 96));
    for (const auto& texture : m_textures)
        expectOnGpu(*texture);
    // Nothing more to do.
    const GpuTextureUploads again = update();
    EXPECT_EQ(again.submissions, 0);
    EXPECT_EQ(again.created + again.updated + again.destroyed, 0);
}

// Hundreds of icons in a frame (a launcher's): as many submissions as the largest staging buffer takes, one after the
// other, and no larger buffer.
TEST_F(GpuTextureUploadsTest, HundredsOfNewTexturesShareTheStagingBuffer) {
    constexpr int count = 331;
    for (int i = 0; i < count; ++i)
        add(96, 96);
    const GpuTextureUploads done = update();
    EXPECT_FALSE(done.failed);
    EXPECT_EQ(done.created, count);
    EXPECT_EQ(done.copies, count);
    constexpr int perBuffer = static_cast<int>(GpuTextureUploader::maxStagingBytes / (512 * 96));
    EXPECT_EQ(done.submissions, (count + perBuffer - 1) / perBuffer);
    EXPECT_EQ(m_uploader->stagingBytes(), GpuTextureUploader::maxStagingBytes);
    for (const auto& texture : m_textures)
        expectOnGpu(*texture);
}

// Widths whose rows need padding, and a 1 x 1.
TEST_F(GpuTextureUploadsTest, OddSizesArriveAsTheyAre) {
    constexpr std::array<std::pair<int, int>, 6> sizes{{{1, 1}, {3, 5}, {65, 2}, {200, 77}, {64, 64}, {1023, 3}}};
    for (const auto [width, height] : sizes)
        add(width, height);
    EXPECT_EQ(update().created, 6);
    for (const auto& texture : m_textures)
        expectOnGpu(*texture);
}

// New images frame after frame, more each time, so the staging buffer is replaced while the GPU copies from the one
// before. Its fence is waited for first: SDL hands a released one to the next submission, whose wait then ends with the
// earlier copy, and the frame after writes over what is still being copied. A race, so many rounds; Vulkan lost it.
TEST(GpuTextureUploadsGrowthTest, ABufferThatGrowsLosesNoPixels) {
    for (const char* driver : {"vulkan", "direct3d12"}) {
        const imlui::test::GpuDevice device{driver};
        if (!device.get()) continue;
        int wrong = 0;
        for (int round = 0; round < 40; ++round) {
            GpuTextureUploader uploader{device.get()};
            std::vector<std::unique_ptr<ImTextureData>> textures;
            for (const int side : {200, 500, 500, 500, 500}) {
                textures.push_back(gpuTestTexture(side, side, round + static_cast<int>(textures.size()) * 31));
                std::array<ImTextureData*, 1> list{textures.back().get()};
                ASSERT_FALSE(uploader.update(list).failed) << driver;
            }
            for (const auto& texture : textures) {
                wrong += device.read(texture->GetTexID(), texture->Width, texture->Height) != cpuPixels(*texture);
                texture->WantDestroyNextFrame = true;
                texture->Status = ImTextureStatus_WantDestroy;
                texture->UnusedFrames = 1;
                std::array<ImTextureData*, 1> list{texture.get()};
                (void)uploader.update(list);
            }
        }
        EXPECT_EQ(wrong, 0) << driver;
    }
}

// A texture larger than the largest staging buffer (a photo) goes in bands of rows, one submission each.
TEST_F(GpuTextureUploadsTest, ATextureLargerThanTheBufferGoesInBands) {
    ImTextureData& photo = add(3000, 1500); // 12000-byte rows padded to 12032: 18 MB
    const GpuTextureUploads done = update();
    EXPECT_FALSE(done.failed);
    EXPECT_EQ(done.created, 1);
    const std::size_t rows = GpuTextureUploader::maxStagingBytes / 12032;
    const auto bands = static_cast<int>((1500 + rows - 1) / rows);
    EXPECT_EQ(done.copies, bands);
    EXPECT_EQ(done.submissions, bands);
    EXPECT_EQ(m_uploader->stagingBytes(), GpuTextureUploader::maxStagingBytes);
    expectOnGpu(photo);
}

// The font atlas's way: new glyphs in rectangles of a texture already drawn; only they are copied.
TEST_F(GpuTextureUploadsTest, UpdatesCopyTheirRectangles) {
    ImTextureData& atlas = add(130, 70);
    ImTextureData& other = add(20, 20);
    ASSERT_EQ(update().created, 2);
    const auto paint = [](ImTextureData& texture, Rect rect, std::uint8_t value) {
        for (int y = rect.y; y < rect.y + rect.h; ++y)
            for (int x = rect.x; x < rect.x + rect.w; ++x)
                std::memset(texture.GetPixelsAt(x, y), value, 4);
    };
    const Rect first{3, 4, 17, 9};
    const Rect second{100, 50, 30, 20};
    paint(atlas, first, 0x11);
    paint(atlas, second, 0x22);
    atlas.Updates.push_back(first);
    atlas.Updates.push_back(second);
    atlas.UpdateRect = {3, 4, 127, 66};
    atlas.SetStatus(ImTextureStatus_WantUpdates);
    // Only UpdateRect (no list): the backend's way.
    const Rect third{5, 6, 7, 8};
    paint(other, third, 0x33);
    other.UpdateRect = third;
    other.SetStatus(ImTextureStatus_WantUpdates);
    const ImTextureID atlasId = atlas.GetTexID();

    const GpuTextureUploads done = update();
    EXPECT_EQ(done.updated, 2);
    EXPECT_EQ(done.created, 0);
    EXPECT_EQ(done.copies, 3);
    EXPECT_EQ(done.submissions, 1);
    EXPECT_EQ(atlas.GetTexID(), atlasId);
    expectOnGpu(atlas);
    expectOnGpu(other);
}

// A video's frames: the texture is made in bands as a photo is, then each update of the whole goes in one submission
// through a buffer of its own, reused, which goes with the texture.
TEST_F(GpuTextureUploadsTest, AVideoFrameIsOneSubmission) {
    ImTextureData& video = add(1920, 1080);
    EXPECT_GT(update().submissions, 1);
    EXPECT_EQ(m_uploader->largeStagingBytes(), 0u);
    expectOnGpu(video);
    const ImTextureID id = video.GetTexID();
    constexpr std::size_t frameBytes = std::size_t{1920} * 1080 * 4; // rows of 7680 bytes need no padding
    std::size_t staging = 0;
    for (int frame = 1; frame <= 5; ++frame) {
        video.DestroyPixels();
        const auto next = gpuTestTexture(1920, 1080, frame * 31);
        video.Pixels = std::exchange(next->Pixels, nullptr);
        ImTextureDataQueueUpload(&video, 0, 0, 1920, 1080);
        const GpuTextureUploads done = update();
        EXPECT_FALSE(done.failed);
        EXPECT_EQ(done.updated, 1);
        EXPECT_EQ(done.copies, 1);
        EXPECT_EQ(done.submissions, 1);
        EXPECT_EQ(done.bytes, frameBytes);
        if (frame == 1) staging = m_uploader->largeStagingBytes();
        EXPECT_GE(m_uploader->largeStagingBytes(), frameBytes);
        EXPECT_LT(m_uploader->largeStagingBytes(), frameBytes + GpuTextureUploader::minStagingBytes);
        EXPECT_EQ(m_uploader->largeStagingBytes(), staging);
        expectOnGpu(video);
        video.Updates.resize(0); // as ImGui's next frame does
    }
    EXPECT_EQ(video.GetTexID(), id);
    EXPECT_LE(m_uploader->stagingBytes(), GpuTextureUploader::maxStagingBytes);

    video.WantDestroyNextFrame = true;
    video.Status = ImTextureStatus_WantDestroy;
    video.UnusedFrames = 1;
    EXPECT_EQ(update().destroyed, 1);
    EXPECT_EQ(m_uploader->largeStagingBytes(), 0u);
}

// Two videos of odd widths (padded rows) and a glyph in a frame: the videos in one submission, the glyph in another.
// Paused, they keep the buffer for a while only.
TEST_F(GpuTextureUploadsTest, LargeUpdatesShareASubmission) {
    ImTextureData& one = add(1281, 719);
    ImTextureData& two = add(853, 480);
    ImTextureData& atlas = add(64, 64);
    ASSERT_EQ(update().created, 3);
    for (ImTextureData* texture : {&one, &two}) {
        std::memset(texture->Pixels, 0x5A, static_cast<std::size_t>(texture->GetSizeInBytes()));
        std::memset(texture->GetPixelsAt(texture->Width - 1, texture->Height - 1), 0x11, 4);
        ImTextureDataQueueUpload(texture, 0, 0, texture->Width, texture->Height);
    }
    std::memset(atlas.GetPixelsAt(5, 5), 0x77, 4);
    ImTextureDataQueueUpload(&atlas, 5, 5, 1, 1);
    const GpuTextureUploads done = update();
    EXPECT_EQ(done.updated, 3);
    EXPECT_EQ(done.copies, 3);
    EXPECT_EQ(done.submissions, 2);
    for (const auto& texture : m_textures)
        expectOnGpu(*texture);
    for (int i = 1; i < GpuTextureUploader::largeStagingIdleUpdates; ++i)
        (void)update();
    EXPECT_GT(m_uploader->largeStagingBytes(), 0u);
    (void)update();
    EXPECT_EQ(m_uploader->largeStagingBytes(), 0u);
}

// More than the large buffer may hold: several submissions, the buffer at its bound.
TEST_F(GpuTextureUploadsTest, TheLargeBufferIsBounded) {
    ImTextureData& huge = add(8192, 2300); // 75 MB
    ASSERT_EQ(update().created, 1);
    std::memset(huge.Pixels, 0x3C, static_cast<std::size_t>(huge.GetSizeInBytes()));
    ImTextureDataQueueUpload(&huge, 0, 0, huge.Width, huge.Height);
    const GpuTextureUploads done = update();
    EXPECT_FALSE(done.failed);
    EXPECT_EQ(done.submissions, 2);
    EXPECT_EQ(m_uploader->largeStagingBytes(), GpuTextureUploader::maxLargeStagingBytes);
    expectOnGpu(huge);
}

// WantDestroy once a frame went by unused: destroyed, its id gone; not before.
TEST_F(GpuTextureUploadsTest, WantDestroyAfterAnUnusedFrame) {
    ImTextureData& texture = add(8, 8);
    ASSERT_EQ(update().created, 1);
    texture.WantDestroyNextFrame = true;
    texture.Status = ImTextureStatus_WantDestroy;
    texture.UnusedFrames = 0;
    EXPECT_EQ(update().destroyed, 0);
    EXPECT_NE(texture.GetTexID(), imgui::invalidTextureId);
    texture.UnusedFrames = 1;
    EXPECT_EQ(update().destroyed, 1);
    EXPECT_EQ(texture.GetTexID(), imgui::invalidTextureId);
    EXPECT_EQ(texture.Status, ImTextureStatus_Destroyed);
}

// A texture ImGui destroyed while it keeps its pixels (WantDestroyNextFrame not set: the device went) wants creating
// again, as ImTextureData::SetStatus has it, and gets a new texture.
TEST_F(GpuTextureUploadsTest, DestroyedWithItsPixelsIsCreatedAgain) {
    ImTextureData& texture = add(16, 16);
    ASSERT_EQ(update().created, 1);
    texture.Status = ImTextureStatus_WantDestroy;
    texture.UnusedFrames = 1;
    EXPECT_EQ(update().destroyed, 1);
    EXPECT_EQ(texture.Status, ImTextureStatus_WantCreate);
    EXPECT_EQ(update().created, 1);
    expectOnGpu(texture);
}

// A texture the device can't make (wider than any GPU's textures): the batch says it failed, so the renderer doesn't
// draw the frame, and the texture still wants creating, without an id; the others are made.
TEST_F(GpuTextureUploadsTest, ATextureTheDeviceCantMakeFailsTheBatch) {
    ImTextureData& tooWide = add(40000, 1);
    ImTextureData& fine = add(8, 8);
    const GpuTextureUploads done = update();
    EXPECT_TRUE(done.failed);
    EXPECT_EQ(done.created, 1);
    EXPECT_EQ(tooWide.Status, ImTextureStatus_WantCreate);
    EXPECT_EQ(tooWide.GetTexID(), imgui::invalidTextureId);
    expectOnGpu(fine);
    EXPECT_TRUE(update().failed); // tried again, each frame
}

// The window's renderer (GpuBackend::draw) with 331 new 96 x 96 images drawn in one frame, as a launcher's icons, then
// let go as the image cache does. Prints the process's private bytes before, with them and after (what SDL and the
// driver keep); checks only that every image is uploaded and destroyed.
TEST(GpuTextureUploadsWindowTest, HundredsOfImagesInAFrame) {
    // Translucent layers over the whole window each frame keep the GPU busy, as an app's frames do: the uploads then
    // wait behind them, which is when per-texture submissions piled up (+54 MB kept with ImGui's backend, +24 MB
    // batched; without the load +24 MB for both, about the textures themselves).
    constexpr int gpuLoad = 1500;
    Window window;
    ASSERT_TRUE(window.create({.title = "imlui gpu uploads test", .width = 1920, .height = 1080, .visible = false}));
    ASSERT_TRUE(window.open(GraphicsApi::Gpu));
    if (window.rendererInfo()->api == GraphicsApi::OpenGL) GTEST_SKIP() << "no SDL_GPU here";
    std::vector<std::unique_ptr<ImTextureData>> images;
    bool drawImages = true;
    const auto frame = [&] {
        window.pollEvents();
        window.beginFrame();
        ImDrawList* list = ImGui::GetBackgroundDrawList();
        for (int k = 0; k < gpuLoad; ++k)
            list->AddRectFilled(ImVec2{0, 0}, ImVec2{1920, 1080}, 0x10FFFFFFu);
        for (std::size_t i = 0; drawImages && i < images.size(); ++i) {
            const float x = static_cast<float>(i % 20) * 20.0f;
            const float y = static_cast<float>(i / 20) * 20.0f;
            list->AddImage(images[i]->GetTexRef(), ImVec2{x, y}, ImVec2{x + 20.0f, y + 20.0f});
        }
        window.endFrame(0.0f, 0.0f, 0.0f);
    };
    for (int i = 0; i < 30; ++i)
        frame();
    const std::size_t before = imlui::platform::privateBytes().value_or(0);
    for (int i = 0; i < 331; ++i) {
        images.push_back(gpuTestTexture(96, 96, i));
        ImGui::RegisterUserTexture(images.back().get());
    }
    for (int i = 0; i < 60; ++i)
        frame();
    const std::size_t after = imlui::platform::privateBytes().value_or(0);
    for (const auto& image : images) {
        EXPECT_EQ(image->Status, ImTextureStatus_OK);
        EXPECT_NE(image->GetTexID(), imgui::invalidTextureId);
    }
    // As the image cache lets them go: destroyed by the renderer after a frame without them, then out of ImGui's
    // lists before they are deleted.
    drawImages = false;
    for (const auto& image : images)
        image->WantDestroyNextFrame = true;
    for (int i = 0; i < 3; ++i)
        frame();
    for (const auto& image : images)
        image->DestroyPixels();
    for (int i = 0; i < 30; ++i)
        frame();
    const std::size_t released = imlui::platform::privateBytes().value_or(0);
    const auto megabytes = [](std::size_t bytes) { return static_cast<double>(bytes) / 1e6; };
    std::cout << std::format("{}: private bytes {:.1f} MB, with the images {:.1f} MB, after they went {:.1f} MB "
                             "(+{:.1f} MB kept)\n",
                             window.rendererInfo()->driver, megabytes(before), megabytes(after), megabytes(released),
                             megabytes(released) - megabytes(before));
    for (const auto& image : images) {
        EXPECT_EQ(image->Status, ImTextureStatus_Destroyed);
        ImGui::UnregisterUserTexture(image.get());
        ImGui::GetPlatformIO().Textures.find_erase(image.get());
    }
    window.destroy();
}

// The window's renderer playing 1920 x 1080 frames (StreamTexture), then without them, four times. Prints the process's
// private bytes before, while one plays and after it (what SDL and the driver keep); checks only that the textures go.
TEST(GpuTextureUploadsWindowTest, AVideoPlaysAndGoes) {
    Window window;
    ASSERT_TRUE(window.create({.title = "imlui video upload test", .width = 640, .height = 360, .visible = false}));
    ASSERT_TRUE(window.open(GraphicsApi::Gpu));
    if (window.rendererInfo()->api == GraphicsApi::OpenGL) GTEST_SKIP() << "no SDL_GPU here";
    imlui::StreamTexture stream;
    const auto frame = [&] {
        window.pollEvents();
        window.beginFrame();
        if (stream.width() > 0)
            ImGui::GetBackgroundDrawList()->AddImage(stream.texture(), ImVec2{0, 0}, ImVec2{640, 360});
        window.endFrame(0.0f, 0.0f, 0.0f);
    };
    const auto megabytes = [] { return static_cast<double>(imlui::platform::privateBytes().value_or(0)) / 1e6; };
    for (int i = 0; i < 30; ++i)
        frame();
    std::string report = std::format("{}: private bytes {:.1f} MB", window.rendererInfo()->driver, megabytes());
    for (int video = 0; video < 4; ++video) {
        std::vector<std::uint8_t> buffer;
        for (int i = 0; i < 60; ++i) {
            buffer.assign(std::size_t{1920} * 1080 * 4, static_cast<std::uint8_t>(i));
            auto back = stream.setFrame(std::move(buffer), 1920, 1080);
            ASSERT_TRUE(back.has_value()) << back.error();
            buffer = std::move(*back);
            frame();
            EXPECT_EQ(stream.texture()._TexData->Status, ImTextureStatus_OK);
        }
        report += std::format(", playing {:.1f}", megabytes());
        buffer = {};
        stream.clear();
        for (int i = 0; i < 30; ++i)
            frame();
        EXPECT_EQ(imlui::StreamTexture::retiredCount(), 0u);
        report += std::format(", after it {:.1f}", megabytes());
    }
    std::cout << report << '\n';
    window.destroy();
}
