// Material modal bottom sheet: a sheet that slides up from the bottom edge over a scrim, above the app content.
//
// The sheet is as tall as its content (measured on the frame before), at most up to topMarginDp below the safe area's
// top, and maxWidth dp wide at most, centered (a phone narrower than that has it edge to edge). Its background reaches
// the window's bottom edge, under a phone's navigation bar and the on-screen keyboard, while its content keeps above
// them: the main viewport's work rect, which the keyboard shortens (imlui.runtime.safe_area), so the sheet grows by the
// keyboard and its content stays above it.
//
// The content is a scrolling region the sheet offers to touch as a pullable view (imlui.runtime.touch_scroll): a
// finger drags it as a ScrollView's, and pulling it down past its top (the handle, or the content scrolled to the top)
// drags the sheet down with the finger. Let go past half the sheet's height, or moving down fast, it closes; else it
// goes back up. The mouse (or a pen) drags the sheet by its handle strip the same way. A click on the scrim, Escape and
// Back close it too. Main thread only.
export module imlui.widgets.bottom_sheet;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.runtime.back_press;
import imlui.runtime.owned_windows;
import imlui.runtime.touch_scroll;
import imlui.color;
import imlui.theme.dpi;
import imlui.theme.scheme;
import imlui.runtime.animation;
import imlui.runtime.frame_request;
import imlui.widgets.common;
import imlui.widgets.navigation_drawer;
import imlui.widgets.surface;

export namespace imlui::md {

/// A bottom sheet's layout options.
struct BottomSheetOptions {
    float maxWidth = 640.0f; ///< dp; the sheet is centered when the window is wider
    float padding = 16.0f;   ///< dp, around the content (below the handle strip when it has one)
    bool dragHandle = true;  ///< draws the handle in a 48dp strip at the sheet's top
};

/// The gap the tallest sheet leaves above it, below the safe area's top (dp).
inline constexpr float sheetTopMarginDp = 72.0f;
/// The drag handle's strip at the sheet's top (dp): the handle (32 x 4dp) is centered in it.
inline constexpr float sheetHandleStripDp = 48.0f;
/// A release moving down at least this fast (dp per second) closes a dragged sheet.
inline constexpr float sheetFlingDp = 1000.0f;

/// Modal bottom sheet driven by `*open`: a 32% scrim over the main viewport, a surfaceContainerLow sheet with
/// extraLarge top corners at elevation 1 and Material's drag handle (onSurfaceVariant at 40%), sliding up. Clicking the
/// scrim, Escape, Back or dragging it down sets `*open` to false; the sheet then slides out. Returns true while its
/// contents should be rendered (a scrolling region); then call endBottomSheet().
bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o = {});
void endBottomSheet();

/// Where a bottom sheet is, from beginBottomSheetWindow().
struct BottomSheetFrame {
    float t = 0.0f;                  ///< how far it is open, 0..1 (animated, eased), less the drag
    ImVec2 viewportMin, viewportMax; ///< the main viewport, which the window covers
    ImVec2 sheetMin, sheetMax;       ///< the sheet, down to the viewport's bottom edge
    ImVec2 contentMin, contentMax;   ///< the scrolling region: below the handle strip, above the work rect's bottom
    ImVec2 handleCenter;             ///< the drag handle's center (when it has one)
    ImGuiID key = 0;                 ///< the sheet's ID (its state's key)
    ImGuiStorage* storage = nullptr; ///< the storage of the window it was begun from, which keeps its state
};
/// beginBottomSheet()'s behaviour, shared with the other skins' sheets: slides the sheet by `*open` (along `motion`;
/// without one, Material's), follows a drag, and begins the window over the viewport, focused when it appears. A
/// click on the scrim, a drag let go past half the sheet (or fast), Escape or Back (unless a popup over the sheet takes
/// it) set `*open` to false, unless it is inert (beginInert: an exiting element). nullopt when it is closed (nothing
/// begun). The caller draws the scrim, the sheet and the handle, then calls beginBottomSheetContent().
[[nodiscard]] std::optional<BottomSheetFrame> beginBottomSheetWindow(const char* id, bool* open,
                                                                     const BottomSheetOptions& o,
                                                                     const DrawerMotion* motion = nullptr);
/// Begins the sheet's scrolling region, the options' padding inside it, over `surface` (pushSurface());
/// endBottomSheet() ends it (and measures the content for the next frame's height).
void beginBottomSheetContent(const BottomSheetFrame& f, const BottomSheetOptions& o, Color surface);

} // namespace imlui::md

module :private;

namespace imlui::md {

namespace {

/// The sheet being rendered, from beginBottomSheetContent() to endBottomSheet() (a sheet opened from a sheet's content
/// nests).
struct OpenSheet {
    ImGuiStorage* storage; ///< the window the sheet was begun from: its storage keeps the sheet's state
    ImGuiID key;
    float padding;
    int frame; ///< the ImGui frame it began in
};
std::vector<OpenSheet> openSheets; // main thread only

/// The sheet's state in the caller's storage, by its key.
ImGuiID contentHeightKey(ImGuiID key) { return key + 1; } ///< float: the content's height last frame, pixels
ImGuiID shownKey(ImGuiID key) { return key + 2; } ///< bool: shown and open last frame (focus it when it (re)opens)
ImGuiID dragKey(ImGuiID key) { return key + 3; }          ///< animation: how far it is dragged down, pixels
ImGuiID scrollKey(ImGuiID key) { return key + 4; }        ///< float: the content's scroll last frame
ImGuiID scrollMaxKey(ImGuiID key) { return key + 5; }     ///< float: its range last frame
ImGuiID viewKey(ImGuiID key) { return key + 6; }          ///< the content's ID for touch scrolling
ImGuiID handleKey(ImGuiID key) { return key + 7; }        ///< int: the handle strip's item ID last frame

/// Material's ease for the slide (the drawer's): fast at first, settling into place; and back.
float easeOut(float t) { return 1.0f - (1.0f - t) * (1.0f - t); }
float uneaseOut(float e) { return 1.0f - std::sqrt(std::max(0.0f, 1.0f - e)); }

} // namespace

std::optional<BottomSheetFrame> beginBottomSheetWindow(const char* id, bool* open, const BottomSheetOptions& o,
                                                       const DrawerMotion* motion) {
    const ImGuiID key = ImGui::GetID(id);
    ImGuiStorage* st = ImGui::GetStateStorage();
    windows::noteStorage(contentHeightKey(key));
    windows::noteStorage(shownKey(key));
    windows::noteStorage(scrollKey(key));
    windows::noteStorage(scrollMaxKey(key));
    windows::noteStorage(handleKey(key));
    // animate() and tween() request frames while the sheet slides, so on-demand rendering keeps up.
    const float t = motion ? tween(key, *open ? 1.0f : 0.0f, *open ? motion->enterSeconds : motion->exitSeconds,
                                   *open ? motion->enterCurve : motion->exitCurve)
                           : animate(key, *open ? 1.0f : 0.0f, 16.0f);
    if (t <= 0.0f) {
        st->SetBool(shownKey(key), false);
        forget(dragKey(key));
        return std::nullopt;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 vpMax{vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y};
    const float workBottom = vp->WorkPos.y + vp->WorkSize.y;
    // Below the work rect: a phone's navigation bar, and the on-screen keyboard while it is up.
    const float bottomInset = std::max(0.0f, vpMax.y - workBottom);
    const float handleH = o.dragHandle ? dp(sheetHandleStripDp) : 0.0f;
    const float pad = std::floor(dp(o.padding));
    // With a handle, the content's top padding overlaps the strip's lower part (below the handle itself): the content
    // region starts `lead` below the sheet's top.
    const float lead = std::max(0.0f, handleH - pad);
    const float contentH = st->GetFloat(contentHeightKey(key), 0.0f);
    const float maxH = std::max(handleH, vpMax.y - (vp->WorkPos.y + dp(sheetTopMarginDp)));
    // Not measured yet (its first frame, mostly below the edge still): as tall as it may be, so the content lays out
    // in sight and is measured; sized on the next frame.
    const float h = contentH > 0.0f ? std::min(maxH, lead + contentH + bottomInset) : maxH;
    if (contentH <= 0.0f) requestFrame();

    // Edge to edge on a window no wider than the sheet's maximum, else that wide and centered in the work rect.
    const float maxW = dp(o.maxWidth);
    float x0 = vp->Pos.x, x1 = vpMax.x;
    if (vp->Size.x > maxW) {
        const float cx = vp->WorkPos.x + vp->WorkSize.x * 0.5f;
        x0 = std::floor(cx - maxW * 0.5f);
        x1 = x0 + maxW;
    }

    // The drag: a finger pulling the content down past its top (touch_scroll's pull of the content's view), or the
    // mouse on the handle strip. Let go, the sheet closes past half its height (or flung down), else goes back up.
    const auto view = static_cast<ImGuiID>(viewKey(key));
    const touch::Pull pull = touch::pull(view);
    const auto handleId = static_cast<ImGuiID>(st->GetInt(handleKey(key), 0));
    const bool mouseDrag = handleId != 0 && ImGui::GetActiveID() == handleId &&
                           ImGui::GetIO().MouseSource != ImGuiMouseSource_TouchScreen;
    float drag = valueOf(dragKey(key)).value_or(0.0f);
    bool letGo = false;
    float letGoSpeed = 0.0f;
    if (*open && pull.held) {
        drag = pull.distance;
    } else if (*open && pull.released) {
        letGo = true;
        letGoSpeed = pull.velocity;
    } else if (*open && mouseDrag) {
        drag = std::max(0.0f, drag + ImGui::GetIO().MouseDelta.y);
        if (!ImGui::GetIO().MouseDown[0]) {
            letGo = true;
            letGoSpeed = ImGui::GetIO().DeltaTime > 0.0f ? ImGui::GetIO().MouseDelta.y / ImGui::GetIO().DeltaTime : 0.0f;
        }
    }
    const bool held = *open && (pull.held || (mouseDrag && !letGo));
    drag = std::clamp(drag, 0.0f, h);
    float e = motion ? t : easeOut(t);
    if (letGo && inertDepth() == 0 && (drag > h * 0.5f || letGoSpeed >= dp(sheetFlingDp))) {
        // Closed by the drag: it slides out from where the finger left it (the slide takes the drag over).
        *open = false;
        const float left = h > 0.0f ? std::clamp(e - drag / h, 0.0f, 1.0f) : 0.0f;
        jumpTo(key, motion ? left : uneaseOut(left));
        e = left;
        drag = 0.0f;
        forget(dragKey(key));
    } else if (held) {
        jumpTo(dragKey(key), drag);
    } else if (drag > 0.0f) {
        drag = animate(dragKey(key), 0.0f, 16.0f, pixelEpsilon); // back up
    }

    // A top-level window over the whole viewport, as the modal drawer's: above the app content, focused as it appears
    // or opens again (on its way out it may have lost the focus Escape and Back need).
    if (*open && !st->GetBool(shownKey(key), false)) ImGui::SetNextWindowFocus();
    st->SetBool(shownKey(key), *open);
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const auto name = scopedWindowId("bottomSheet");
    ImGui::Begin(name.data(), nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking);
    windows::note(); // the sheet's window, the element's
    ImGui::PopStyleVar(3);

    BottomSheetFrame f;
    f.viewportMin = vp->Pos;
    f.viewportMax = vpMax;
    const float top = std::round(vpMax.y - h * e + drag);
    f.t = h > 0.0f ? std::clamp(e - drag / h, 0.0f, 1.0f) : e;
    f.sheetMin = {x0, top};
    f.sheetMax = {x1, std::max(vpMax.y, top + h)};
    f.contentMin = {std::max(x0, vp->WorkPos.x), top + lead};
    f.contentMax = {std::min(x1, vp->WorkPos.x + vp->WorkSize.x), std::max(top + lead + 1.0f, top + h - bottomInset)};
    f.handleCenter = {std::floor((x0 + x1) * 0.5f), top + handleH * 0.5f};
    f.key = key;
    f.storage = st;

    // The scrim around the sheet closes it when clicked: above it, and beside it when it is narrower than the window.
    const auto scrim = [&](const char* sid, ImVec2 a, ImVec2 b) {
        if (b.x - a.x < 1.0f || b.y - a.y < 1.0f) return;
        ImGui::SetCursorScreenPos(a);
        if (ImGui::InvisibleButton(sid, {b.x - a.x, b.y - a.y})) *open = false;
    };
    scrim("##scrimAbove", vp->Pos, {vpMax.x, top});
    scrim("##scrimLeft", {vp->Pos.x, top}, {x0, vpMax.y});
    scrim("##scrimRight", {x1, top}, vpMax);
    // The handle strip: the mouse drags the sheet by it (a finger drags it through touch_scroll's pull).
    if (handleH > 0.0f) {
        ImGui::SetCursorScreenPos({x0, top});
        ImGui::InvisibleButton("##sheetHandle", {std::max(1.0f, x1 - x0), handleH});
        st->SetInt(handleKey(key), static_cast<int>(ImGui::GetItemID()));
    }
    // Escape or Back closes it too, unless a menu or popup opened from the sheet takes the key first, or it is inert.
    // Back is taken last: only when it closes the sheet (back::dismissPressed).
    if (*open && inertDepth() == 0 && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
        !popupOver(ImGuiPopupFlags_AnyPopup) && back::dismissPressed(false))
        *open = false;
    return f;
}

void beginBottomSheetContent(const BottomSheetFrame& f, const BottomSheetOptions& o, Color surface) {
    const float pad = std::floor(dp(o.padding));
    ImGuiStorage* st = f.storage;
    const auto view = static_cast<ImGuiID>(viewKey(f.key));
    // A touch drag or fling of the content: its new scroll, applied as the region begins (ImGui clamps it).
    if (const ImVec2 d = touch::scrollDelta(view); d.y != 0.0f)
        ImGui::SetNextWindowScroll({-1.0f, std::max(0.0f, st->GetFloat(scrollKey(f.key), 0.0f) + d.y)});
    ImGui::SetCursorScreenPos(f.contentMin);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4{0, 0, 0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    ImGui::BeginChild("##sheet", {f.contentMax.x - f.contentMin.x, std::max(1.0f, f.contentMax.y - f.contentMin.y)},
                      ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const ImGuiWindow* window = ImGui::GetCurrentWindow();
    const float scroll = ImGui::GetScrollY(), scrollMax = ImGui::GetScrollMaxY();
    st->SetFloat(scrollKey(f.key), scroll);
    st->SetFloat(scrollMaxKey(f.key), scrollMax);
    // Touch: the content scrolls with a finger, and is pullable: pulled down past its top, it drags the sheet
    // (beginBottomSheetWindow()). A press anywhere on the sheet (its handle strip too) offers it.
    touch::scrolled(view, {0.0f, scroll}, {0.0f, scrollMax}, window->InnerRect.GetSize());
    const bool hovered = ImGui::IsMouseHoveringRect(f.sheetMin, f.sheetMax, false) &&
                         ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows |
                                                ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    touch::offer(view, hovered, false, scrollMax > 0.0f, false, true);
    touch::holdActive(view);
    pushSurface(surface);
    // Every frame ends with no sheet open, unless a render pass threw past an endBottomSheet(): drop what it left.
    const int frame = ImGui::GetFrameCount();
    if (!openSheets.empty() && openSheets.front().frame != frame) openSheets.clear();
    openSheets.push_back({st, f.key, pad, frame});
}

void endBottomSheet() {
    popSurface();
    if (!openSheets.empty()) {
        // The content's height on this frame (with the padding): the sheet's height on the next.
        const OpenSheet sheet = openSheets.back();
        openSheets.pop_back();
        const ImGuiWindow* window = ImGui::GetCurrentWindow();
        const float h = std::max(1.0f, window->DC.CursorMaxPos.y - window->DC.CursorStartPos.y + 2.0f * sheet.padding);
        const float was = sheet.storage->GetFloat(contentHeightKey(sheet.key), 0.0f);
        // Not while ImGui skips the region's items (clipped away below the edge): nothing was laid out.
        if (!window->SkipItems && std::abs(h - was) >= 0.5f) {
            sheet.storage->SetFloat(contentHeightKey(sheet.key), h);
            requestFrame();
        }
    }
    ImGui::EndChild();
    notePopupOver(ImGuiPopupFlags_AnyPopup);
    ImGui::End();
}

bool beginBottomSheet(const char* id, bool* open, const BottomSheetOptions& o) {
    const Scheme& s = scheme();
    const std::optional<BottomSheetFrame> f = beginBottomSheetWindow(id, open, o);
    if (!f) return false;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    fillRoundRect(dl, f->viewportMin, f->viewportMax, 0.0f, s.scrim.withAlpha(0.32f * f->t));
    const float radius = dp(shape().extraLarge);
    drawShadow(dl, f->sheetMin, f->sheetMax, radius, 1.0f);
    fillRoundRect(dl, f->sheetMin, f->sheetMax, radius, s.surfaceContainerLow, ImDrawFlags_RoundTop);
    if (o.dragHandle)
        fillRoundRect(dl, {f->handleCenter.x - dp(16), f->handleCenter.y - dp(2)},
                      {f->handleCenter.x + dp(16), f->handleCenter.y + dp(2)}, dp(2), s.onSurfaceVariant.withAlpha(0.4f));
    beginBottomSheetContent(*f, o, s.surfaceContainerLow);
    return true;
}

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredOpenSheets =
    diag::registerCache("bottomSheet.open", diag::Bound::drained(),
                        [](const diag::CacheContext&) { return diag::CacheSize{.entries = openSheets.size()}; });

} // namespace

} // namespace imlui::md
