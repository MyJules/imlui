// Material basic dialog (modal popup centered in the main viewport).
export module imlui.widgets.dialog;

import std;

import imgui;
import imlui.runtime.back_press;
import imlui.runtime.owned_windows;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.theme.typography;
import imlui.theme.icons;
import imlui.widgets.common;
import imlui.widgets.surface;
import imlui.widgets.text;
import imlui.runtime.layout_box;

export namespace imlui::md {

/// Opens/closes a Material dialog driven by `*open`. Returns true while the
/// contents should be rendered; then call endDialog().
///
/// The dialog takes its content's width, 280-560dp (or `width`). The content is in a shrink-to-fit layout box
/// (layout::shrinkToFitBox): a fill is as wide as the minimum width or the title, whichever is wider, never the
/// dialog's current width, so the dialog shrinks back when its content does; text wraps at the maximum width.
bool beginDialog(const char* title, bool* open, float width = 0.0f, std::string_view heroIcon = {});
void endDialog();

/// beginDialog()'s behaviour, shared with the other skins' dialogs: opens the modal popup `title` while `*open`
/// (centered in the main viewport's work area, `minW`..`maxW` wide, at most modalMaxHeight() tall, fitting its
/// content) and begins it. The modal itself never scrolls (no scrollbar, no wheel): content taller than that is
/// clipped, unless the caller scrolls it in a region of its own (the Dialog element does, between its title and its
/// actions). The caller pushes its style before and pops it after. Returns whether it is shown; when it isn't,
/// `*open` is false.
bool beginModal(const char* title, bool* open, float minW, float maxW);
/// The tallest a modal begun by beginModal() is, pixels: 90% of the main viewport's work area (the safe area, above
/// the on-screen keyboard while it is up), padding included.
[[nodiscard]] float modalMaxHeight();
/// After beginModal() returned true: closes and ends the modal when `*open` turned false, or on Escape or Back
/// (back::dismissPressed: not while a text field is being typed in) unless a popup over it takes the key (a nested
/// dialog, a menu opened from it, or one that the press closed: ImGui's nav did, in NewFrame) or it is inert
/// (beginInert: an exiting element). Returns true when it closed (`*open` false): the caller draws nothing then.
/// modalCloseRequested() then closeModal(), for a skin whose dialog closes at once.
bool closeModalOnRequest(bool* open);
/// closeModalOnRequest()'s test alone, for a skin whose dialog plays an exit before it goes: sets `*open` to false on
/// Escape or Back (as above) and returns whether `*open` is false, the modal still begun.
bool modalCloseRequested(bool* open);
/// Closes and ends the current modal (begun by beginModal()): the end of a dialog's exit.
void closeModal();

/// How a skin's dialog draws its header, for beginDialogContent().
struct DialogHeader {
    Color surface;            ///< the dialog's fill, pushed as the surface (pushSurface)
    float minW = 0, maxW = 0; ///< the dialog's width limits, pixels (beginModal()'s)
    float padding = 0;        ///< the dialog's padding on each side, pixels
    TextStyle titleStyle = TextStyle::HeadlineSmall;
    Color titleColor;
    Color heroColor;    ///< the hero icon's
    float titleGap = 0; ///< below the title, pixels
};
/// beginDialog()'s content, shared with the other skins' dialogs, after closeModalOnRequest() returned false: pushes
/// the surface and the shrink-to-fit layout box (at least as wide as the title; endDialog() pops both), then draws the
/// hero icon (24dp, centered) and the title (centered under a hero icon), in the skin's styles.
void beginDialogContent(const char* title, std::string_view heroIcon, const DialogHeader& h);

} // namespace imlui::md

module :private;

namespace imlui::md {

bool beginModal(const char* title, bool* open, float minW, float maxW) {
    if (*open && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
    // Centered in the work area: the safe area, clear of a phone's system bars (the whole window on a desktop).
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.5f},
                            ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSizeConstraints({minW, 0}, {maxW, modalMaxHeight()});
    // It doesn't scroll itself: content that doesn't fit scrolls in a region of the caller's (see above), and a frame
    // on which it doesn't yet (the content just grew past the limit) shows no ImGui scrollbar.
    ImGui::SetNextWindowScroll({0.0f, 0.0f}); // nor by a scroll asked for it (the keyboard's reveal, keyboard nav)
    const bool shown = ImGui::BeginPopupModal(title, nullptr,
                                              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (!shown) *open = false;
    else windows::note(); // the dialog's window, the element's
    return shown;
}

float modalMaxHeight() { return ImGui::GetMainViewport()->WorkSize.y * 0.9f; }

bool closeModalOnRequest(bool* open) {
    if (!modalCloseRequested(open)) return false;
    closeModal();
    return true;
}

bool modalCloseRequested(bool* open) {
    // Not inside an inert scope (an exiting element, an exiting dialog): it takes no input, and ImGui's keys don't
    // read the item flag.
    // Back is taken last: only by the dialog that closes on it.
    const bool dismiss =
        *open && inertDepth() == 0 && !popupOver(ImGuiPopupFlags_AnyPopupId) && back::dismissPressed();
    if (*open && !dismiss) return false;
    *open = false;
    return true;
}

void closeModal() {
    ImGui::CloseCurrentPopup();
    notePopupOver(ImGuiPopupFlags_AnyPopupId); // nothing is over it now: no stale record when it opens again
    ImGui::EndPopup();
}

bool beginDialog(const char* title, bool* open, float width, std::string_view heroIcon) {
    const Scheme& s = scheme();
    ImGui::PushStyleColor(ImGuiCol_PopupBg, s.surfaceContainerHigh.vec4());
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, s.scrim.withAlpha(0.32f).vec4());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, overlayRadius());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {dp(24), dp(24)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
    const float minW = width > 0 ? width : dp(280), maxW = width > 0 ? width : dp(560);
    const bool shown = beginModal(title, open, minW, maxW);
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
    if (!shown || closeModalOnRequest(open)) return false;
    beginDialogContent(title, heroIcon,
                       {.surface = s.surfaceContainerHigh,
                        .minW = minW,
                        .maxW = maxW,
                        .padding = dp(24),
                        .titleStyle = TextStyle::HeadlineSmall,
                        .titleColor = s.onSurface,
                        .heroColor = s.secondary,
                        .titleGap = dp(8)});
    return true;
}

void beginDialogContent(const char* title, std::string_view heroIcon, const DialogHeader& h) {
    pushSurface(h.surface);
    const float pad = 2.0f * h.padding;
    layout::pushBox(layout::shrinkToFitBox(h.minW - pad, h.maxW - pad));
    const bool hero = showsIcon(heroIcon);
    const std::string_view t = visibleLabel(title);
    // A fill is at least as wide as the title, which the hero icon and the title center over.
    if (!t.empty()) layout::claimWidth(measure(h.titleStyle, t).x);
    if (hero) {
        const float avail = layout::availableWidth();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, avail - dp(24)) * 0.5f);
        icon(heroIcon, 24.0f, h.heroColor);
        ImGui::Dummy({0, dp(4)});
    }
    if (!t.empty()) {
        text(t, h.titleStyle, h.titleColor, false, hero ? 0.5f : 0.0f);
        ImGui::Dummy({0, h.titleGap});
    }
}

void endDialog() {
    layout::popBox();
    popSurface();
    notePopupOver(ImGuiPopupFlags_AnyPopupId);
    ImGui::EndPopup();
}

} // namespace imlui::md
