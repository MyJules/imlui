// Fluent 2's shadows (imlui.skin.fluent.shadow): the two layers of each token in pixels, nothing drawn for a shadow
// without layers, an empty rect or one out of view, one mesh of a fixed size per shadow, all of it outside the element
// (no fill under an opaque card), denser near the edge and faded out at its reach, the key layer below the element,
// darker in dark, the meshes kept per size until unused for a while; and the containers that draw them (an elevated
// card, not an outlined one).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.color;
import imlui.lua.errors;
import imlui.skin.fluent.colors;
import imlui.skin;
import imlui.skin.fluent;
import imlui.skin.fluent.card;
import imlui.skin.fluent.common;
import imlui.theme.dpi;
import imlui.theme.theme;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;
import imlui.test.headless_frame;
import imlui.controls;

using namespace imlui;

namespace {

/// What InFrame runs when it renders: the calls that draw into a window's draw list.
std::function<void()> inFrameCall;

class InFrame final : public Element {
public:
    static void declare(TypeBuilder<InFrame>&) {}
    void render(Frame&) override {
        if (inFrameCall) inFrameCall();
    }
};

class FluentShadowTest : public ::testing::Test {
protected:
    FluentShadowTest() { m_h.registerType<InFrame>("InFrame"); }
    ~FluentShadowTest() override {
        inFrameCall = {};
        setTheme(Theme{});
        applyPendingTheme();
    }
    void SetUp() override { applyTheme(R"(theme { design = "fluent" })"); }
    void run(std::string_view code) { ASSERT_EQ(m_h.run(code), ""); }
    void applyTheme(std::string_view code) {
        run(code);
        ASSERT_TRUE(applyPendingTheme());
    }
    void inFrame(std::function<void()> f) {
        inFrameCall = std::move(f);
        run("root = InFrame {}");
        m_h.renderFrame("root");
        inFrameCall = {};
    }
    [[nodiscard]] static fluent::Look look() { return dynamic_cast<const FluentSkin&>(skin()).look(); }

    test::HeadlessFrame m_h{test::HeadlessFrame::Options{.builtins = true}};
};

/// The vertices `draw` adds to the current window's draw list.
std::vector<ImDrawVert> drawn(const std::function<void(ImDrawList*)>& draw) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const int from = dl->VtxBuffer.Size;
    draw(dl);
    return {dl->VtxBuffer.Data + from, dl->VtxBuffer.Data + dl->VtxBuffer.Size};
}

float alphaOf(const ImDrawVert& v) { return static_cast<float>((v.col >> imgui::colAlphaShift) & 0xFF) / 255.0f; }

/// The signed distance from `p` to the rounded rect [a, b] with radius `r` (negative inside).
float distance(ImVec2 p, ImVec2 a, ImVec2 b, float r) {
    const ImVec2 c{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f}, h{(b.x - a.x) * 0.5f, (b.y - a.y) * 0.5f};
    const float qx = std::fabs(p.x - c.x) - (h.x - r), qy = std::fabs(p.y - c.y) - (h.y - r);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}

} // namespace

// Each token is an ambient layer (no offset) and a key layer (offset down), Fluent's values in dp: shadow2 .. shadow16
// a 2dp ambient blur, shadow28 and shadow64 8dp; the key's offset half its blur. Dark doubles the alphas.
TEST_F(FluentShadowTest, EachTokenHasAnAmbientAndAKeyLayer) {
    struct Expect {
        fluent::Shadow fluent::Colors::* token;
        float ambientBlur, keyY, keyBlur;
    };
    const std::array<Expect, 6> tokens{{{&fluent::Colors::shadow2, 2, 1, 2},
                                        {&fluent::Colors::shadow4, 2, 2, 4},
                                        {&fluent::Colors::shadow8, 2, 4, 8},
                                        {&fluent::Colors::shadow16, 2, 8, 16},
                                        {&fluent::Colors::shadow28, 8, 14, 28},
                                        {&fluent::Colors::shadow64, 8, 32, 64}}};
    const fluent::Colors light = fluent::colorsFor(fluent::webBrandRamp(), false);
    const fluent::Colors dark = fluent::colorsFor(fluent::webBrandRamp(), true);
    for (const Expect& e : tokens) {
        const fluent::ShadowLayers l = fluent::shadowLayers(light.*e.token);
        ASSERT_EQ(l.count, 2);
        EXPECT_FLOAT_EQ(l.layer[0].offsetY, 0.0f);
        EXPECT_FLOAT_EQ(l.layer[0].blur, dp(e.ambientBlur));
        EXPECT_FLOAT_EQ(l.layer[0].color.a, 0.12f);
        EXPECT_FLOAT_EQ(l.layer[1].offsetY, dp(e.keyY));
        EXPECT_FLOAT_EQ(l.layer[1].blur, dp(e.keyBlur));
        EXPECT_FLOAT_EQ(l.layer[1].color.a, 0.14f);
        const fluent::ShadowLayers d = fluent::shadowLayers(dark.*e.token);
        ASSERT_EQ(d.count, 2);
        EXPECT_FLOAT_EQ(d.layer[0].color.a, 0.24f);
        EXPECT_FLOAT_EQ(d.layer[1].color.a, 0.28f);
        // It reaches 3 sigma past the key layer's offset below the element, less above it.
        const fluent::ShadowReach r = fluent::shadowReach(light.*e.token);
        EXPECT_FLOAT_EQ(r.bottom, dp(e.keyY) + 1.5f * dp(e.keyBlur));
        EXPECT_FLOAT_EQ(r.sides, std::max(1.5f * dp(e.ambientBlur), 1.5f * dp(e.keyBlur)));
        EXPECT_LT(r.top, r.bottom);
    }
}

// No layer shows: a transparent one, or one without blur or offset (it lies under the element). Nothing is drawn for
// such a shadow, for an empty rect, or out of the clip rect.
TEST_F(FluentShadowTest, NothingIsDrawnForAShadowWithoutLayers) {
    EXPECT_EQ(fluent::shadowLayers(fluent::Shadow{}).count, 0);
    const Color black{0, 0, 0, 0.5f};
    EXPECT_EQ(fluent::shadowLayers({black, 0, black, 0, 0}).count, 0);              // no blur, no offset
    EXPECT_EQ(fluent::shadowLayers({black.withAlpha(0), 4, black, 2, 0}).count, 1); // the key, offset
    const fluent::ShadowReach none = fluent::shadowReach(fluent::Shadow{});
    EXPECT_FLOAT_EQ(none.sides + none.top + none.bottom, 0.0f);

    const fluent::Shadow shadow4 = look().colors.shadow4;
    inFrame([&] {
        EXPECT_TRUE(
            drawn([](ImDrawList* dl) { fluent::drawShadow(dl, {10, 10}, {110, 60}, 4, fluent::Shadow{}); }).empty());
        EXPECT_TRUE(drawn([&](ImDrawList* dl) { fluent::drawShadow(dl, {10, 10}, {10, 60}, 4, shadow4); }).empty());
        EXPECT_TRUE(drawn([&](ImDrawList* dl) { fluent::drawShadow(dl, {50, 50}, {20, 60}, 4, shadow4); }).empty());
        EXPECT_TRUE(
            drawn([&](ImDrawList* dl) { fluent::drawShadow(dl, {-5000, -5000}, {-4000, -4900}, 4, shadow4); }).empty());
    });
    EXPECT_TRUE(luaui::errors().empty());
}

// A shadow is one mesh of shadowVertices (both layers): every vertex outside the element but its outermost pixel,
// the darkest at the edge, faded out at the reach; the key layer makes the bottom darker than the top; dark shadows
// are darker; one mesh is kept per size.
TEST_F(FluentShadowTest, AShadowIsOneMeshAroundTheElement) {
    const ImVec2 a{100, 100}, b{300, 180};
    const float radius = dp(4);
    for (const bool dark : {false, true}) {
        applyTheme(dark ? R"(theme { design = "fluent", dark = true })"
                        : R"(theme { design = "fluent", dark = false })");
        const fluent::Shadow s = look().colors.shadow16;
        const fluent::ShadowReach reach = fluent::shadowReach(s);
        std::vector<ImDrawVert> v;
        int indices = 0;
        std::size_t cached = 0;
        inFrame([&] {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const int idx = dl->IdxBuffer.Size;
            v = drawn([&](ImDrawList* d) { fluent::drawShadow(d, a, b, radius, s); });
            indices = dl->IdxBuffer.Size - idx;
            cached = fluent::shadowCacheSize();
            // The same size elsewhere: the same mesh, moved.
            const std::vector<ImDrawVert> moved =
                drawn([&](ImDrawList* d) { fluent::drawShadow(d, {a.x + 7, a.y + 3}, {b.x + 7, b.y + 3}, radius, s); });
            EXPECT_EQ(fluent::shadowCacheSize(), cached);
            ASSERT_EQ(moved.size(), v.size());
            for (std::size_t i = 0; i < v.size(); ++i) {
                EXPECT_NEAR(moved[i].pos.x, v[i].pos.x + 7, 1e-3f);
                EXPECT_NEAR(moved[i].pos.y, v[i].pos.y + 3, 1e-3f);
                EXPECT_EQ(moved[i].col, v[i].col);
            }
            // Another size: another mesh.
            (void)drawn([&](ImDrawList* d) { fluent::drawShadow(d, a, {b.x + 20, b.y}, radius, s); });
            EXPECT_EQ(fluent::shadowCacheSize(), cached + 1);
        });
        ASSERT_EQ(v.size(), static_cast<std::size_t>(fluent::shadowVertices));
        EXPECT_EQ(indices, fluent::shadowIndices);
        EXPECT_LE(fluent::shadowVertices, 320); // ten soft rings, not dozens of rects

        float edgeAlpha = 0, outerAlpha = 0, top = 0, bottom = 0;
        for (const ImDrawVert& p : v) {
            // Outside the rect, but for the pixel under its anti-aliased edge.
            EXPECT_GE(distance(p.pos, a, b, radius), -1.01f) << p.pos.x << ", " << p.pos.y;
            // Within the reach (the rings go as far out on every side).
            const float out = std::max({reach.sides, reach.top, reach.bottom}) + 0.01f;
            EXPECT_GE(p.pos.x, a.x - out);
            EXPECT_LE(p.pos.x, b.x + out);
            EXPECT_GE(p.pos.y, a.y - out);
            EXPECT_LE(p.pos.y, b.y + out);
        }
        // The first ring is at the edge, the last at the reach (faded out); the middle of the top and bottom edges.
        constexpr int perRing = 4 * (fluent::shadowCornerSegments + 1);
        for (int i = 0; i < perRing; ++i) {
            edgeAlpha = std::max(edgeAlpha, alphaOf(v[static_cast<std::size_t>(i)]));
            outerAlpha = std::max(outerAlpha, alphaOf(v[v.size() - 1 - static_cast<std::size_t>(i)]));
        }
        // Ring 1's first points: the top-left corner's last (top edge) and the bottom-right corner's last (bottom).
        const ImDrawVert& topEdge = v[static_cast<std::size_t>(perRing * 2 + fluent::shadowCornerSegments)];
        const ImDrawVert& bottomEdge =
            v[static_cast<std::size_t>(perRing * 2 + 3 * (fluent::shadowCornerSegments + 1) - 1)];
        EXPECT_LT(topEdge.pos.y, a.y);
        EXPECT_GT(bottomEdge.pos.y, b.y);
        top = alphaOf(topEdge);
        bottom = alphaOf(bottomEdge);
        EXPECT_GT(edgeAlpha, dark ? 0.3f : 0.15f) << dark;
        EXPECT_LT(edgeAlpha, dark ? 0.5f : 0.3f) << dark;
        EXPECT_LE(outerAlpha, 1.0f / 255.0f) << dark;
        EXPECT_GT(bottom, top) << dark;
    }
    EXPECT_TRUE(luaui::errors().empty());
}

// A shadow drawn over its window (a popup's, a dialog's) starts at the window's edge, outside it, and puts the clip
// rect back.
TEST_F(FluentShadowTest, AWindowShadowLiesOutsideItsWindow) {
    const fluent::Shadow s = look().colors.shadow8;
    inFrame([&] {
        const ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        const ImVec2 end{pos.x + size.x, pos.y + size.y};
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec4 clip = dl->_ClipRectStack.back();
        const std::vector<ImDrawVert> v = drawn([&](ImDrawList*) { fluent::drawWindowShadow(s, dp(4)); });
        EXPECT_EQ(v.size(), static_cast<std::size_t>(fluent::shadowVertices));
        for (const ImDrawVert& p : v)
            EXPECT_GE(distance(p.pos, pos, end, dp(4)), -0.01f) << p.pos.x << ", " << p.pos.y;
        const ImVec4 after = dl->_ClipRectStack.back();
        EXPECT_EQ(after.x, clip.x);
        EXPECT_EQ(after.y, clip.y);
        EXPECT_EQ(after.z, clip.z);
        EXPECT_EQ(after.w, clip.w);
    });
    EXPECT_TRUE(luaui::errors().empty());
}

// An elevated or filled card draws its shadow4 under it (in its parent's draw list), an outlined one doesn't; the
// card's corners are the control radius (borderRadiusMedium).
// A mesh not drawn for a while goes: the sizes a card went through (a width transition, a resize) don't stay cached.
// Found by the randomized leak suite (the heap grew with the sizes the churn's windows and cards took).
TEST_F(FluentShadowTest, MeshesNotDrawnForAWhileAreDropped) {
    const fluent::Shadow s = look().colors.shadow16;
    inFrame([&] {
        for (int i = 0; i < 20; ++i)
            (void)drawn([&](ImDrawList* d) { fluent::drawShadow(d, {100, 100}, {200.0f + float(i), 180}, dp(4), s); });
    });
    EXPECT_GE(fluent::shadowCacheSize(), 20u);
    // Frames that draw one size only: the others go after shadowKeepFrames (and a sweep).
    for (int frame = 0; frame < fluent::shadowKeepFrames + fluent::shadowSweepFrames + 2; ++frame)
        inFrame([&] { (void)drawn([&](ImDrawList* d) { fluent::drawShadow(d, {100, 100}, {200, 180}, dp(4), s); }); });
    EXPECT_EQ(fluent::shadowCacheSize(), 1u);
}

TEST_F(FluentShadowTest, CardsDrawShadow4UnderThem) {
    const fluent::Look l = look();
    EXPECT_TRUE(fluent::cardColors(l, CardVariant::Elevated).shadow);
    EXPECT_TRUE(fluent::cardColors(l, CardVariant::Filled).shadow);
    EXPECT_FALSE(fluent::cardColors(l, CardVariant::Outlined).shadow);
    const auto vertices = [&](std::string_view variant) {
        run(std::format(
            R"(root = Column {{ padding = 40, Card {{ width = 200, variant = "{}", Text {{ "Body" }} }} }})", variant));
        m_h.renderFrames("root", 3); // the shadow takes the card's height from the frame before
        return ImGui::GetDrawData()->TotalVtxCount;
    };
    const int outlined = vertices("outlined");
    EXPECT_GE(vertices("elevated") - outlined, fluent::shadowVertices - 64);
    EXPECT_GE(vertices("filled") - outlined, fluent::shadowVertices - 64);
    EXPECT_TRUE(luaui::errors().empty());
}
