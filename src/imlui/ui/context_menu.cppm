// Which element opens a context menu: a right click, a long press or the Menu key opens the menu of the innermost
// element under it that has one (the common `contextMenu`, selectable text's own). Elements end their groups inner
// first, so the first one that takes the request claims it for the frame, and the ones around it leave it.
export module imlui.ui.context_menu;

import std;
import imlui.runtime.context_key;

export namespace imlui::context_menu {

/// How long a finger rests (seconds) before its long press opens a context menu: as selectable text's.
inline constexpr float longPressSeconds = 0.5f;

/// Takes this frame's context-menu request (of the current ImGui context): claimed() is true for the rest of it.
void claim(int frame);
/// Whether an element took this frame's request already.
[[nodiscard]] bool claimed(int frame);

} // namespace imlui::context_menu

module :private;

namespace imlui::context_menu {

namespace {
struct Claim {
    std::uint64_t context = 0;
    int frame = -1;
};
Claim last;
} // namespace

void claim(int frame) { last = {contextKey(), frame}; }
bool claimed(int frame) { return last.frame == frame && last.context == contextKey(); }

} // namespace imlui::context_menu
