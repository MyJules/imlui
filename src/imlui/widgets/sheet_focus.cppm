// The keyboard focus of a modal sheet (a bottom sheet, a modal drawer): a window over the app's that isn't an ImGui
// popup, with its controls in a scrolling child. ImGui gives the focus to the window, where that child is one item to
// go into with Enter, so Tab and the arrows would reach none of them.
export module imlui.widgets.sheet_focus;

import std;

import imgui;

export namespace imlui::widgets {

/// The sheet's window `name` is about to begin, open: it takes the focus when it just opened (or opened again on its
/// way out). `key`, in the current window's state storage, keeps where the focus was.
void sheetOpen(ImGuiID key, const char* name);
/// The sheet is closed, or on its way out: on the first such frame the focus goes back to where it was, unless it has
/// left the sheet already. Before the sheet's window begins.
void sheetClosed(ImGuiID key, const char* name);
/// The sheet's scrolling child just began: it has the focus instead of the sheet's window, on its first control
/// (without any, the arrows scroll it).
void focusSheetContent();

} // namespace imlui::widgets

module :private;

namespace imlui::widgets {

namespace {

/// `key` of an open sheet when nothing had the focus before; 0: not open.
constexpr int noWindow = 1;

/// The focused window, when it is the sheet's window or one in it.
bool hasFocus(const ImGuiWindow* sheet) {
    const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
    return sheet && focused && focused->RootWindow == sheet;
}

} // namespace

void sheetOpen(ImGuiID key, const char* name) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    if (st->GetInt(key) != 0) return;
    const ImGuiWindow* before = ImGui::GetCurrentContext()->NavWindow;
    st->SetInt(key, before && !hasFocus(ImGui::FindWindowByName(name)) ? static_cast<int>(before->ID) : noWindow);
    ImGui::SetNextWindowFocus();
}

void sheetClosed(ImGuiID key, const char* name) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    const int opener = st->GetInt(key);
    if (opener == 0) return;
    st->SetInt(key, 0);
    ImGuiWindow* sheet = ImGui::FindWindowByName(name);
    if (!hasFocus(sheet)) return;
    if (ImGuiWindow* before = ImGui::FindWindowByID(static_cast<ImGuiID>(opener)); before && before->WasActive)
        ImGui::FocusWindow(before);
    else
        ImGui::FocusTopMostWindowUnderOne(sheet, nullptr, nullptr, ImGuiFocusRequestFlags_RestoreFocusedChild);
    // The sheet slides out above what has the focus now (the ApplicationWindow never comes to the front).
    const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
    if (focused && (focused->RootWindow->Flags & ImGuiWindowFlags_NoBringToFrontOnFocus) == 0)
        ImGui::BringWindowToDisplayBehind(focused->RootWindow, sheet);
}

void focusSheetContent() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    ImGuiWindow* content = g.CurrentWindow;
    if (g.NavWindow == content->ParentWindow)
        ImGui::FocusWindow(content);
    else if (g.NavWindow != content || g.NavId != 0 || g.NavAnyRequest)
        return;
    // Again on each frame without one: a sheet starting below the window's edge shows no control yet.
    ImGui::NavInitWindow(content, true);
}

} // namespace imlui::widgets
