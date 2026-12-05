// renderer() / native.renderer(): the renderer the window runs on, as NativeHooks::renderer gives it (the Engine:
// platform::Window::rendererInfo()), and nil without a window (the test harness).
#include <gtest/gtest.h>

import std;
import lua;
import imlui.lua.errors;
import imlui.lua.native;
import imlui.platform.graphics_api;
import imlui.testing.headless_frame;

using namespace imlui;
using platform::GraphicsApi;

namespace {

/// A RendererInfo with these fields.
platform::RendererInfo info(GraphicsApi api, GraphicsApi requested, bool fallback, bool gles, std::string driver,
                            std::string version, std::string device) {
    platform::RendererInfo r;
    r.api = api;
    r.requested = requested;
    r.fallback = fallback;
    r.gles = gles;
    r.driver = std::move(driver);
    r.version = std::move(version);
    r.device = std::move(device);
    return r;
}

class RendererInfoTest : public ::testing::Test {
protected:
    RendererInfoTest() {
        m_state = lua::newstate();
        lua::openlibs(m_state);
        luaui::registerNative(m_state, &m_hooks);
    }
    ~RendererInfoTest() override { lua::close(m_state); }
    RendererInfoTest(const RendererInfoTest&) = delete;
    RendererInfoTest& operator=(const RendererInfoTest&) = delete;

    /// native.renderer()'s table as "key=value" pairs in key order, "nil" for nil; an error's message when it raised.
    std::string describe() {
        constexpr std::string_view code = R"(
            local r = require("imlui.native").renderer()
            if r == nil then return "nil" end
            local keys = {}
            for k in pairs(r) do keys[#keys + 1] = k end
            table.sort(keys)
            for i, k in ipairs(keys) do keys[i] = k .. "=" .. tostring(r[k]) end
            return table.concat(keys, " "))";
        if (lua::loadbuffer(m_state, code, "=test") != lua::ok || lua::pcall(m_state, 0, 1, 0) != lua::ok) {
            std::string error = lua::toStringAny(m_state, -1);
            lua::pop(m_state);
            return error;
        }
        std::string result{lua::tostring(m_state, -1)};
        lua::pop(m_state);
        return result;
    }

    luaui::NativeHooks m_hooks;
    lua::State* m_state = nullptr;
};

TEST_F(RendererInfoTest, NilWithoutAHookOrBeforeTheWindowOpens) {
    EXPECT_EQ(describe(), "nil");
    m_hooks.renderer = [] { return std::optional<platform::RendererInfo>{}; };
    EXPECT_EQ(describe(), "nil");
}

TEST_F(RendererInfoTest, DesktopOpenGL) {
    m_hooks.renderer = [] {
        return std::optional{info(GraphicsApi::OpenGL, GraphicsApi::Auto, false, false, "", "3.3.0 NVIDIA 566.36",
                                  "NVIDIA GeForce RTX 4070/PCIe/SSE2")};
    };
    EXPECT_EQ(describe(), "api=opengl backend=opengl device=NVIDIA GeForce RTX 4070/PCIe/SSE2 fallback=false "
                          "requested=auto version=3.3.0 NVIDIA 566.36");
}

TEST_F(RendererInfoTest, OpenGLESAfterVulkanDidNotStart) {
    // Android's "auto": SDL_GPU on Vulkan first, OpenGL ES when the device can't run it. No device name: no field.
    m_hooks.renderer = [] {
        return std::optional{info(GraphicsApi::OpenGL, GraphicsApi::Auto, true, true, "", "OpenGL ES 3.2", "")};
    };
    EXPECT_EQ(describe(), "api=opengl backend=opengles fallback=true requested=auto version=OpenGL ES 3.2");
}

TEST_F(RendererInfoTest, SdlGpuByItsDriverName) {
    m_hooks.renderer = [] {
        return std::optional{
            info(GraphicsApi::Direct3D12, GraphicsApi::Gpu, false, false, "direct3d12", "", "AMD Radeon")};
    };
    EXPECT_EQ(describe(), "api=gpu backend=direct3d12 device=AMD Radeon fallback=false requested=gpu");
    // A driver imlui has no name for (one SDL added later): SDL's name for it.
    m_hooks.renderer = [] {
        return std::optional{info(GraphicsApi::Gpu, GraphicsApi::Vulkan, false, false, "webgpu", "", "")};
    };
    EXPECT_EQ(describe(), "api=gpu backend=webgpu fallback=false requested=vulkan");
}

TEST(RendererInfoHarnessTest, NilInTheHeadlessHarness) {
    luaui::clearErrors();
    imlui::testing::HeadlessFrame h;
    ASSERT_EQ(h.run("assert(renderer() == nil, 'renderer() without a window')\n"
                    "assert(ui.renderer == renderer)"),
              "");
}

} // namespace
