// Spacer: empty layout space, as a typed element.
export module imlui.ui.elements.spacer;

import std;

import imgui;
import imlui.types.element;
import imlui.types.frame;
import imlui.types.type_builder;

export namespace imlui {

/// Empty space.
///
/// Raw:     width, height (sizes: fixed or "fill"; unset 1px; in a Row, fill spacers share the remaining width)
class Spacer final : public Element {
public:
    static void declare(TypeBuilder<Spacer>& type);

    void render(Frame& frame) override;
    [[nodiscard]] std::optional<ImVec2> intrinsicSize(const Frame& frame, float maxWidth) override;
};

} // namespace imlui

module :private;

namespace imlui {

void Spacer::declare(TypeBuilder<Spacer>& type) {
    type.doc("Empty space: `width` and `height` (fixed or \"fill\", like every size; unset: 1px).\n"
             "`Row { Text { \"Left\" }, Spacer { width = \"fill\" }, Text { \"Right\" } }` pushes the texts "
             "apart: in a `Row`, a fill takes a share of the remaining width.");
}

void Spacer::render(Frame& frame) {
    // width/height follow the common size rule (resolveSize): fixed or fill (in a Row, the spacer's share); unset
    // is 1px.
    ImGui::Dummy({frame.resolvedWidth(1.0f), frame.resolvedHeight(1.0f)});
}

std::optional<ImVec2> Spacer::intrinsicSize(const Frame& frame, float maxWidth) {
    // Fixed, unset (1px) or a fill of `maxWidth`; a fill height depends on where it renders.
    const float h = frame.size("height");
    if (h < 0.0f) return std::nullopt;
    return ImVec2{frame.widthIn(maxWidth, 1.0f), h > 0.0f ? h : 1.0f};
}

} // namespace imlui
