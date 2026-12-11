// imlui.testing.draw_signature (imlui_testing): what the skin test kit's token checks hash of a draw list. It follows
// the drawing (indices, positions, colors, clip rects) but not the font atlas's history: texture coordinates, and where
// a texture change split a command. ImGui repacks a full atlas into a new texture mid-frame, so the same frame came out
// split differently from one run to the next, and the kit's TokenDefaults check failed for a design whose type ramp
// filled the atlas's first texture (tests/designs/compact_type.lua).
#include <gtest/gtest.h>

import std;

import imgui;
import imlui.test.headless_frame;
import imlui.testing.draw_signature;

using namespace imlui::testing;

namespace {

/// A draw list filled by hand (no ImGui context needed): quads in commands.
class SignatureList {
public:
    SignatureList() : m_list{nullptr} {}

    void command(ImVec4 clip, ImTextureID texture) {
        ImDrawCmd cmd;
        cmd.ClipRect = clip;
        cmd.TexRef = ImTextureRef{texture};
        cmd.IdxOffset = static_cast<unsigned>(m_list.IdxBuffer.Size);
        m_list.CmdBuffer.push_back(cmd);
    }

    void quad(float x, float y, ImU32 color = 0xFFFFFFFFu, float u = 0.0f) {
        const auto base = static_cast<unsigned>(m_list.VtxBuffer.Size);
        for (const auto& [dx, dy] : std::array<std::array<float, 2>, 4>{{{0, 0}, {10, 0}, {10, 10}, {0, 10}}})
            m_list.VtxBuffer.push_back(ImDrawVert{.pos = {x + dx, y + dy}, .uv = {u, 0.0f}, .col = color});
        for (const unsigned i : {0U, 1U, 2U, 0U, 2U, 3U})
            m_list.IdxBuffer.push_back(static_cast<Index>(base + i));
        m_list.CmdBuffer.back().ElemCount += 6;
    }

    [[nodiscard]] std::uint64_t signature() const { return drawListSignature(m_list); }

private:
    using Index = decltype(ImDrawList::IdxBuffer)::value_type;
    ImDrawList m_list;
};

constexpr ImVec4 signatureScreen{0, 0, 100, 100};
constexpr ImVec4 signatureCorner{0, 0, 50, 50};

/// Two quads: in one command, or split in two at a texture change (`split`), the second with a clip rect of `clip`.
std::uint64_t signatureQuads(bool split, ImVec4 clip = signatureScreen, float u = 0.0f) {
    SignatureList l;
    l.command(signatureScreen, 1);
    l.quad(0, 0, 0xFFFFFFFFu, u);
    if (split) l.command(clip, 2);
    l.quad(20, 0, 0xFFFFFFFFu, u);
    return l.signature();
}

} // namespace

TEST(DrawSignatureTest, ATextureChangeThatSplitsACommandChangesNothing) {
    EXPECT_EQ(signatureQuads(false), signatureQuads(true));
    EXPECT_EQ(signatureQuads(false), signatureQuads(false, signatureScreen, 0.5f)); // nor texture coordinates
}

TEST(DrawSignatureTest, TheDrawingStillCounts) {
    const std::uint64_t one = signatureQuads(false);
    EXPECT_NE(one, signatureQuads(true, signatureCorner)); // a clip rect
    SignatureList moved, recolored;
    moved.command(signatureScreen, 1);
    moved.quad(0, 0);
    moved.quad(21, 0);
    recolored.command(signatureScreen, 1);
    recolored.quad(0, 0);
    recolored.quad(20, 0, 0xFF0000FFu);
    EXPECT_NE(one, moved.signature());
    EXPECT_NE(one, recolored.signature());
}

// The real thing: a frame whose atlas is repacked into a new texture between two texts (as ImGui does when the atlas
// is full, here forced by compacting it after a size the frame before baked) draws two commands where the same frame
// without the repack draws one, and hashes the same.
TEST(DrawSignatureTest, TheAtlasRepackedMidFrameChangesNothing) {
    const imlui::test::HeadlessFrame h; // the ImGui context, with the default design's fonts
    const auto frame = [](bool repack, bool otherSize) {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0.0f, 0.0f});
        ImGui::SetNextWindowSize({400.0f, 300.0f});
        ImGui::Begin("draw signature");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImGui::TextUnformatted("Hello");
        if (otherSize) {
            ImGui::PushFont(nullptr, 31.0f);
            ImGui::TextUnformatted("Elsewhere");
            ImGui::PopFont();
        }
        const ImTextureData* before = ImGui::GetIO().Fonts->TexData;
        // Drops what this frame hasn't drawn yet (the other size the frame before baked) and packs the rest anew.
        if (repack) imgui::compactFontAtlas();
        const bool newTexture = ImGui::GetIO().Fonts->TexData != before;
        ImGui::TextUnformatted("World");
        ImGui::End();
        ImGui::Render();
        return std::tuple{dl->CmdBuffer.Size, drawListSignature(*dl), newTexture};
    };
    static_cast<void>(frame(false, true));
    const auto [repackedCommands, repacked, newTexture] = frame(true, false);
    ASSERT_TRUE(newTexture) << "the atlas wasn't repacked";
    static_cast<void>(frame(false, true));
    const auto [commands, plain, unchanged] = frame(false, false);
    EXPECT_FALSE(unchanged);
    EXPECT_GT(repackedCommands, commands); // the repack split a command
    EXPECT_EQ(repacked, plain);
}
