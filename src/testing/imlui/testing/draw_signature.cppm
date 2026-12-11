// What a draw list draws, as one number: the skin test kit's token checks (imlui.testing.skin_tests) hash each frame's
// draw lists with it and compare runs of one scenario under different themes.
//
// It hashes what reaches the screen, not how ImGui happened to batch it. The clip rects count (a token may change only
// a clip rect: Fluent's focus underline is a clipped band). Two things move with the font atlas's history
// rather than with the drawing: where a glyph lies in the atlas (its texture coordinates: the order glyphs were first
// baked in), and where a command ends because the atlas changed texture. ImGui repacks the atlas when it runs out of
// room (ImFontAtlasTextureMakeSpace: it drops the sizes not drawn for two frames and packs the rest into a new
// texture), in the middle of a frame, and the draw list starts a new command for the new texture there. When that
// happens depends on every size baked before, so the same frame drawn twice can come out split at different places (a
// design whose type ramp bakes a few more sizes than Material's fills the atlas's first texture: one run split a
// command and the next didn't). So texture coordinates are left out, and the commands are hashed as runs of one clip
// rect: commands that follow each other with the same clip rect and vertex offset, and no callback, count as one,
// whatever their textures.
export module imlui.testing.draw_signature;

import std;

import imgui;

export namespace imlui::testing {

/// `list`'s drawing as one number: its commands as runs of one clip rect (each run's clip rect and index count; a
/// callback command by itself), its indices and its vertices (position and color), not their texture coordinates nor
/// where a texture change split a command.
[[nodiscard]] std::uint64_t drawListSignature(const ImDrawList& list);

} // namespace imlui::testing

module :private;

namespace imlui::testing {

std::uint64_t drawListSignature(const ImDrawList& list) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    const auto mix = [&](std::uint32_t v) {
        h ^= v;
        h *= 0x100000001b3ull;
    };
    const auto mixClip = [&](const ImVec4& clip) {
        for (const float v : {clip.x, clip.y, clip.z, clip.w})
            mix(std::bit_cast<std::uint32_t>(v));
    };
    mix(static_cast<std::uint32_t>(list.IdxBuffer.Size));
    // The run being summed: its clip rect, vertex offset and index count.
    std::optional<ImVec4> runClip;
    unsigned int runVtxOffset = 0, runElems = 0;
    const auto flush = [&] {
        if (!runClip) return;
        mix(runElems);
        mixClip(*runClip);
        runClip.reset();
    };
    const auto sameClip = [](const ImVec4& a, const ImVec4& b) {
        return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
    };
    for (const ImDrawCmd& cmd : list.CmdBuffer) {
        if (cmd.UserCallback) {
            flush();
            mix(0xCA11BAC4u);
            mixClip(cmd.ClipRect);
            continue;
        }
        if (cmd.ElemCount == 0) continue; // draws nothing (ImGui leaves one at the end of a list)
        if (!runClip || !sameClip(*runClip, cmd.ClipRect) || runVtxOffset != cmd.VtxOffset) {
            flush();
            runClip = cmd.ClipRect;
            runVtxOffset = cmd.VtxOffset;
            runElems = 0;
        }
        runElems += cmd.ElemCount;
    }
    flush();
    for (const auto i : list.IdxBuffer)
        mix(static_cast<std::uint32_t>(i));
    for (const ImDrawVert& v : list.VtxBuffer) {
        mix(std::bit_cast<std::uint32_t>(v.pos.x));
        mix(std::bit_cast<std::uint32_t>(v.pos.y));
        mix(v.col);
    }
    return h;
}

} // namespace imlui::testing
