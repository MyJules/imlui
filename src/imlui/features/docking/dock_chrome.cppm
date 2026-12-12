// Dock chrome: the look of the docking areas, drawn by the active skin's dock look (docking::DockLook: its chrome, tab
// and floatingFrame; imlui.features.docking.look) over ImGui's docking, which keeps laying the areas out, moving the
// splitters and handling the tabs.
//
// ImGui draws a dock host (a DockSpace's, or a floating group's own window) in two draw list channels: the areas'
// backgrounds first, then their tab bars and splitters. Its own drawing is made transparent: the host colors below
// while ImGui updates the host (pushHostStyle() around ImGui::DockSpace(); swapped into the style during NewFrame,
// where ImGui updates the floating groups), each docked window's tab colors (the DockStyle ImGui keeps per window and
// applies to its tab, set transparent on the frame before), a docked Window's background (imlui.ui.elements.window).
// Then a pass at the end of each frame (ImGui's EndFramePre context hook) draws, for each visible dock tree: a floating
// group's background (a DockSpace's, when the skin gives one) and each area's pane into the background channel; a
// floating group's frame (its outline or shadow), each tab bar's divider, its tabs (DockLook::tab) and the selected
// tab's indicator, sliding between tabs, and a hovered or dragged splitter's handle into the foreground one. A tab
// whose window's tab colors weren't transparent on this frame (docked on this very frame, or in a group being dragged,
// whose tabs ImGui's docking preview shows) keeps ImGui's look.
export module imlui.features.docking.dock_chrome;

import std;

import imgui;
import imlui.color;
import imlui.features.docking.look;
import imlui.features.docking.neutral;
import imlui.theme.dpi;
import imlui.widgets.common;

export namespace imlui::dock_chrome {

/// Installs the dock look in the current ImGui context, once (later calls do nothing). DockSpace and Window call it.
void install();
/// Whether install() ran in the current context.
[[nodiscard]] bool installed();

/// The colors ImGui draws a dock host's own chrome with, transparent while it draws one: the tab bar row (TitleBg,
/// TitleBgActive, TitleBgCollapsed), the splitters (Border at rest, ResizeGripHovered and ResizeGripActive, WindowBg
/// under them), the tab bar's line (TabSelected, TabDimmedSelected; TabBarBorderSize is 0 too), an empty area
/// (DockingEmptyBg), the nav cursor (a dock tab's focus is the skin's) and a close button's hover (ButtonHovered,
/// ButtonActive).
inline constexpr std::array<ImGuiCol, 13> hostColors{
    ImGuiCol_TitleBg,           ImGuiCol_TitleBgActive,    ImGuiCol_TitleBgCollapsed, ImGuiCol_Border,
    ImGuiCol_ResizeGripHovered, ImGuiCol_ResizeGripActive, ImGuiCol_WindowBg,         ImGuiCol_TabSelected,
    ImGuiCol_TabDimmedSelected, ImGuiCol_DockingEmptyBg,   ImGuiCol_NavCursor,        ImGuiCol_ButtonHovered,
    ImGuiCol_ButtonActive};
/// Pushes hostColors transparent and TabBarBorderSize 0: around ImGui::DockSpace(). popHostStyle() after it.
void pushHostStyle();
void popHostStyle();

/// What the pass draws for an area (a visible leaf dock node) on this frame, pixels.
struct AreaLook {
    ImRect pane;                     ///< its surface
    std::optional<ImRect> divider;   ///< the line along the bottom of its tab bar
    std::optional<ImRect> indicator; ///< under its selected tab (where the drawn one slides to)
    std::vector<docking::DockTab> tabs; ///< its tabs (none while its tab bar is hidden)
};
/// The look of `node` (a leaf) under `chrome`. Its tabs' states are ImGui's on this frame.
[[nodiscard]] AreaLook areaLook(const ImGuiDockNode& node, const docking::DockChrome& chrome);
/// The selected tab's indicator under the tab [min, max]: indicatorSize high along its bottom, indicatorInset inside
/// its sides (at most a quarter of its width).
[[nodiscard]] ImRect indicatorRect(ImVec2 min, ImVec2 max, const docking::DockChrome& chrome);
/// The gap between the two areas of `split` (a node split in two): its splitter.
[[nodiscard]] ImRect splitterRect(const ImGuiDockNode& split);
/// The ImGui ID of `split`'s splitter (an item of its host window).
[[nodiscard]] ImGuiID splitterId(const ImGuiDockNode& split);
/// The handle `split`'s splitter shows, hovered or dragged (`active`): a handleSize thick pill in the middle of the
/// gap.
[[nodiscard]] ImRect handleRect(const ImGuiDockNode& split, bool active, const docking::DockChrome& chrome);
/// Whether the pass drew the tab of the window `window` (its ImGui ID) on the last frame, ImGui's being transparent.
[[nodiscard]] bool drawsTab(ImGuiID window);

} // namespace imlui::dock_chrome

module :private;

namespace imlui::dock_chrome {

namespace {

constexpr ImGuiID hookOwner = 0x1D0C'C4A0; // marks this module's hooks in ImGuiContext::Hooks
constexpr ImVec4 clear{0, 0, 0, 0};
/// ImGui shows a hovered splitter after this long (WINDOWS_RESIZE_FROM_EDGES_FEEDBACK_TIMER).
constexpr float hoverDelay = 0.04f;

/// A context's state, the hooks' UserData.
struct State {
    std::vector<ImGuiID> custom; ///< the windows whose tabs ImGui draws transparent on this frame (set on the last)
    std::array<ImVec4, hostColors.size()> saved{}; ///< the style's host colors while NewFrame has them transparent
    float savedTabBarBorder = 0;
    bool swapped = false;
};

State* stateOf(ImGuiContext* ctx) {
    if (!ctx) return nullptr;
    for (const ImGuiContextHook& hook : ctx->Hooks)
        if (hook.Owner == hookOwner && hook.Type == ImGuiContextHookType_EndFramePre)
            return static_cast<State*>(hook.UserData);
    return nullptr;
}

ImRect clipped(ImRect r, const ImRect& clip) {
    r.ClipWithFull(clip);
    return r;
}

/// The window being dragged to dock (ImGui's window payload): a lone window, or a floating group's host.
const ImGuiWindow* draggedWindow(const ImGuiContext& g) {
    if (!g.DragDropActive || !g.DragDropPayload.IsDataType(imgui::windowPayloadType) || !g.DragDropPayload.Data)
        return nullptr;
    return *static_cast<ImGuiWindow* const*>(g.DragDropPayload.Data);
}

bool isCustom(const State& st, ImGuiID window) { return std::ranges::find(st.custom, window) != st.custom.end(); }

/// Makes the tab colors ImGui keeps for `window` (its DockStyle, applied to its tab on the next frame) transparent.
void hideImGuiTab(ImGuiWindow& window) {
    for (int i = 0; i < ImGuiWindowDockStyleCol_UnsavedMarker; ++i)
        window.DockStyle.Colors[i] = 0;
}

/// The x of `bar`'s left edge in dp from its tab bar, for the sliding indicator: a zoom moves it with the tabs.
float slide(ImGuiID key, float px) {
    const float scale = dpiScale();
    return dp(motion::animate(key, px / scale, 16.0f, motion::pixelEpsilon / scale));
}

struct Pass {
    ImGuiContext& g;
    const docking::DockLook& dockLook;
    const docking::DockChrome& chrome;
    const State& last;
    ImDrawList* dl = nullptr;
    ImRect clip;

    void backgrounds(ImGuiDockNode& node) {
        if (!node.IsVisible) return;
        if (node.IsLeafNode()) {
            if (!(node.IsEmpty() && (node.MergedFlags & ImGuiDockNodeFlags_PassthruCentralNode)))
                draw::fillRoundRect(dl, node.Pos, {node.Pos.x + node.Size.x, node.Pos.y + node.Size.y},
                                    chrome.paneRounding, chrome.pane);
            node.IsBgDrawnThisFrame = true; // ImGui draws no background of its own for it at the end of the frame
            return;
        }
        for (ImGuiDockNode* child : node.ChildNodes)
            if (child) backgrounds(*child);
    }

    void foregrounds(ImGuiDockNode& node) {
        if (!node.IsVisible) return;
        if (node.IsLeafNode()) {
            tabBar(node);
            return;
        }
        handle(node);
        for (ImGuiDockNode* child : node.ChildNodes)
            if (child) foregrounds(*child);
    }

    void tabBar(const ImGuiDockNode& node) {
        const AreaLook look = areaLook(node, chrome);
        if (look.tabs.empty()) return;
        const ImGuiTabBar& bar = *node.TabBar;
        const ImRect row{bar.ScrollingRectMinX, bar.BarRect.Min.y, bar.ScrollingRectMaxX, bar.BarRect.Max.y};
        if (look.divider) draw::fillRoundRect(dl, look.divider->Min, look.divider->Max, 0.0f, chrome.divider);
        const ImRect tabsClip = clipped(row, clip);
        dl->PushClipRect(tabsClip.Min, tabsClip.Max, false);
        const docking::DockTab* selected = nullptr;
        for (const docking::DockTab& tab : look.tabs) {
            const ImGuiTabItem* item = nullptr;
            for (const ImGuiTabItem& t : bar.Tabs)
                if (t.ID == tab.id) item = &t;
            if (!item || !item->Window || !isCustom(last, item->Window->ID)) continue; // ImGui drew it visibly
            dockLook.tab(dl, tab);
            if (tab.selected) selected = &tab;
        }
        if (selected && look.indicator) {
            // It slides to the selected tab, its ends relative to the tab bar (no lag when the area moves).
            const ImGuiID key = ImHashStr("##imlui_dock_indicator", 0, node.ID);
            const float left = bar.BarRect.Min.x;
            const float x0 = left + slide(key, look.indicator->Min.x - left);
            const float x1 = left + slide(key + 1, look.indicator->Max.x - left);
            if (x1 > x0)
                draw::fillRoundRect(dl, {x0, look.indicator->Min.y}, {x1, look.indicator->Max.y},
                                    chrome.indicatorRounding, chrome.indicator);
        }
        dl->PopClipRect();
    }

    void handle(const ImGuiDockNode& split) {
        const ImGuiDockNode* a = split.ChildNodes[0];
        const ImGuiDockNode* b = split.ChildNodes[1];
        if (!a || !b || !a->IsVisible || !b->IsVisible) return;
        const ImGuiDockNodeFlags flags = a->MergedFlags | b->MergedFlags;
        const ImGuiDockNodeFlags axisFlag =
            split.SplitAxis == ImGuiAxis_X ? ImGuiDockNodeFlags_NoResizeX : ImGuiDockNodeFlags_NoResizeY;
        if (flags & (ImGuiDockNodeFlags_NoResize | axisFlag)) return;
        const ImGuiID id = splitterId(split);
        const bool active = g.ActiveId == id;
        const bool hovered = g.HoveredId == id && g.HoveredIdTimer >= hoverDelay;
        if (!active && !hovered) return;
        const ImRect r = handleRect(split, active, chrome);
        const float radius = std::min(r.GetWidth(), r.GetHeight()) * 0.5f;
        draw::fillRoundRect(dl, r.Min, r.Max, radius, active ? chrome.handleActive : chrome.handle);
    }

    void tree(ImGuiDockNode& root) {
        ImGuiWindow* host = root.HostWindow;
        dl = host->DrawList;
        if (dl->_Splitter._Count <= imgui::dockHostChannelForeground) return; // not a host drawing this frame
        // A DockSpace's host as its parents clip it; a floating group's whole viewport (its shadow lies outside it).
        const ImGuiViewport* vp = host->Viewport;
        clip = root.IsDockSpace() || !vp ? host->OuterRectClipped
                                         : ImRect{vp->Pos, {vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y}};

        dl->ChannelsSetCurrent(imgui::dockHostChannelBackground);
        dl->PushClipRect(clip.Min, clip.Max, false);
        // A floating group: the background its gaps show (an OS window of its own: all of it, square).
        const bool floating = !root.IsDockSpace();
        const ImRect r = host->Rect();
        const float rounding = host->ViewportOwned ? 0.0f : chrome.paneRounding;
        if (floating) draw::fillRoundRect(dl, r.Min, r.Max, rounding, chrome.background);
        // A DockSpace: its own background when the skin gives one (square: the DockSpace's rect).
        else if (chrome.dockSpace)
            draw::fillRoundRect(dl, root.Pos, {root.Pos.x + root.Size.x, root.Pos.y + root.Size.y}, 0.0f,
                                *chrome.dockSpace);
        backgrounds(root);
        dl->PopClipRect();

        dl->ChannelsSetCurrent(imgui::dockHostChannelForeground);
        dl->PushClipRect(clip.Min, clip.Max, false);
        // What sets it apart from what is under it, as a floating Window (its outline, its shadow).
        if (floating && !host->ViewportOwned) dockLook.floatingFrame(dl, r.Min, r.Max, rounding);
        foregrounds(root);
        dl->PopClipRect();
    }
};

void onEndFrame(ImGuiContext* ctx, ImGuiContextHook* hook) {
    State& st = *static_cast<State*>(hook->UserData);
    ImGuiContext& g = *ctx;
    std::vector<ImGuiID> next;
    if ((g.IO.ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0) {
        const docking::DockLook& look = docking::dockLook();
        const docking::DockChrome chrome = look.chrome();
        Pass pass{g, look, chrome, st, nullptr, {}};
        for (const ImGuiStoragePair& pair : g.DockContext.Nodes.Data) {
            auto* node = static_cast<ImGuiDockNode*>(pair.val_p);
            if (!node || !node->IsRootNode() || node->LastFrameActive != g.FrameCount || !node->IsVisible) continue;
            const ImGuiWindow* host = node->HostWindow;
            if (!host || !host->Active || host->Hidden) continue;
            pass.tree(*node);
        }
        // Every docked window's ImGui tab is transparent on the next frame, unless its group is being dragged: ImGui's
        // docking preview draws its tabs in their colors.
        const ImGuiWindow* dragged = draggedWindow(g);
        for (ImGuiWindow* w : g.Windows) {
            if (!w || !w->DockNode) continue;
            const ImGuiDockNode* root = w->DockNode;
            while (root->ParentNode)
                root = root->ParentNode;
            if (dragged && root->HostWindow == dragged) continue;
            hideImGuiTab(*w);
            next.push_back(w->ID);
        }
    }
    st.custom = std::move(next);
}

void onNewFramePre(ImGuiContext* ctx, ImGuiContextHook* hook) {
    State& st = *static_cast<State*>(hook->UserData);
    ImGuiStyle& style = ctx->Style;
    for (std::size_t i = 0; i < hostColors.size(); ++i) {
        st.saved[i] = style.Colors[hostColors[i]];
        style.Colors[hostColors[i]] = clear;
    }
    st.savedTabBarBorder = style.TabBarBorderSize;
    style.TabBarBorderSize = 0.0f;
    st.swapped = true;
}

void onNewFramePost(ImGuiContext* ctx, ImGuiContextHook* hook) {
    State* st = stateOf(ctx);
    (void)hook;
    if (!st || !st->swapped) return;
    ImGuiStyle& style = ctx->Style;
    for (std::size_t i = 0; i < hostColors.size(); ++i)
        style.Colors[hostColors[i]] = st->saved[i];
    style.TabBarBorderSize = st->savedTabBarBorder;
    st->swapped = false;
}

void onShutdown(ImGuiContext*, ImGuiContextHook* hook) {
    delete static_cast<State*>(hook->UserData);
    hook->UserData = nullptr;
}

void addHook(ImGuiContext* ctx, ImGuiContextHookType type, ImGuiContextHookCallback callback, State* st) {
    ImGuiContextHook hook;
    hook.Type = type;
    hook.Owner = hookOwner;
    hook.Callback = callback;
    hook.UserData = st;
    ImGui::AddContextHook(ctx, &hook);
}

} // namespace

void install() {
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || stateOf(ctx)) return;
    auto* st = new State{};
    addHook(ctx, ImGuiContextHookType_NewFramePre, onNewFramePre, st);
    addHook(ctx, ImGuiContextHookType_NewFramePost, onNewFramePost, st);
    addHook(ctx, ImGuiContextHookType_EndFramePre, onEndFrame, st);
    addHook(ctx, ImGuiContextHookType_Shutdown, onShutdown, st);
}

bool installed() { return stateOf(ImGui::GetCurrentContext()) != nullptr; }

void pushHostStyle() {
    for (const ImGuiCol c : hostColors)
        ImGui::PushStyleColor(c, clear);
    ImGui::PushStyleVar(ImGuiStyleVar_TabBarBorderSize, 0.0f);
}

void popHostStyle() {
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(static_cast<int>(hostColors.size()));
}

ImRect indicatorRect(ImVec2 min, ImVec2 max, const docking::DockChrome& chrome) {
    const float inset = std::min(chrome.indicatorInset, (max.x - min.x) * 0.25f);
    return {{min.x + inset, max.y - chrome.indicatorSize}, {max.x - inset, max.y}};
}

AreaLook areaLook(const ImGuiDockNode& node, const docking::DockChrome& chrome) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    AreaLook look;
    look.pane = {node.Pos, {node.Pos.x + node.Size.x, node.Pos.y + node.Size.y}};
    const ImGuiTabBar* bar = node.TabBar;
    if (!node.IsLeafNode() || !bar || bar->CurrFrameVisible != g.FrameCount || node.IsHiddenTabBar() ||
        node.IsNoTabBar() || node.Windows.Size == 0)
        return look;
    const ImRect& r = bar->BarRect;
    if (chrome.dividerSize > 0.0f)
        look.divider = ImRect{{look.pane.Min.x, r.Max.y - chrome.dividerSize}, {look.pane.Max.x, r.Max.y}};
    const ImVec2 pad = bar->FramePadding;
    const float button = r.GetHeight() - 2.0f * pad.y; // the font size: a close button's side
    const ImGuiStyle& style = g.Style;
    for (const ImGuiTabItem& item : bar->Tabs) {
        const ImGuiWindow* window = item.Window;
        if ((item.Flags & ImGuiTabItemFlags_Button) || !window) continue;
        docking::DockTab tab;
        tab.id = item.ID;
        tab.min = {r.Min.x + std::trunc(item.Offset - bar->ScrollingAnim), r.Min.y};
        tab.max = {tab.min.x + item.Width, r.Max.y};
        std::string_view label = window->Name;
        if (const auto hidden = label.find("##"); hidden != std::string_view::npos) label = label.substr(0, hidden);
        tab.label = label;
        tab.selected = bar->VisibleTabContentsId == item.ID;
        // ImGui's close button: its ID, and when it shows (TabItemLabelAndCloseButton).
        const ImGuiID close = window->HasCloseButton ? ImHashStr("#CLOSE", 0, window->ID) : 0;
        const bool closeHovered = close != 0 && g.HoveredId == close;
        const bool closePressed = close != 0 && g.ActiveId == close;
        tab.hovered = g.HoveredId == item.ID || closeHovered;
        tab.pressed = g.ActiveId == item.ID;
        tab.focused = g.NavCursorVisible && g.NavId == item.ID;
        const bool interacted = tab.hovered || tab.pressed || closePressed;
        const float minWidth =
            tab.selected ? style.TabCloseButtonMinWidthSelected : style.TabCloseButtonMinWidthUnselected;
        tab.closeButton =
            close != 0 && (minWidth < 0.0f || (interacted && tab.max.x - tab.min.x >= std::max(button, minWidth)));
        tab.closeHovered = closeHovered;
        tab.closePressed = closePressed;
        tab.closeMin = {std::max(tab.min.x, tab.max.x - pad.x - button), tab.min.y + pad.y};
        tab.closeMax = {tab.closeMin.x + button, tab.closeMin.y + button};
        // ImGui sizes a closable window's tab with the close button's room (TabItemCalcSize), shown or not.
        tab.labelMin = tab.min.x + pad.x;
        tab.labelMax = std::max(tab.labelMin, tab.max.x - pad.x -
                                                  (window->HasCloseButton ? style.ItemInnerSpacing.x + button : 0.0f));
        if (tab.selected) look.indicator = indicatorRect(tab.min, tab.max, chrome);
        look.tabs.push_back(tab);
    }
    return look;
}

ImRect splitterRect(const ImGuiDockNode& split) {
    const ImGuiDockNode* a = split.ChildNodes[0];
    const ImGuiDockNode* b = split.ChildNodes[1];
    if (!a || !b) return {};
    // As ImGui's DockNodeTreeUpdateSplitter: from the first area's end to the second's start, the second's breadth.
    const int axis = split.SplitAxis == ImGuiAxis_X ? 0 : 1;
    ImRect r{a->Pos, b->Pos};
    (axis == 0 ? r.Min.x : r.Min.y) += axis == 0 ? a->Size.x : a->Size.y;
    (axis == 0 ? r.Max.y : r.Max.x) += axis == 0 ? b->Size.y : b->Size.x;
    return r;
}

ImGuiID splitterId(const ImGuiDockNode& split) {
    // ImGui's PushID(node->ID) + GetID("##Splitter") in its host window, whose ID stack is the window's ID alone.
    if (!split.HostWindow) return 0;
    const int n = static_cast<int>(split.ID);
    const ImGuiID scope = ImHashData(&n, sizeof(n), split.HostWindow->ID);
    return ImHashStr("##Splitter", 0, scope);
}

ImRect handleRect(const ImGuiDockNode& split, bool active, const docking::DockChrome& chrome) {
    const ImRect gap = splitterRect(split);
    const ImVec2 c = gap.GetCenter();
    const float size = chrome.handleSize * 0.5f;
    const bool across = split.SplitAxis == ImGuiAxis_X; // side by side: a vertical gap
    const float along =
        std::min(active ? chrome.handleActiveLength : chrome.handleLength, across ? gap.GetHeight() : gap.GetWidth()) *
        0.5f;
    return across ? ImRect{{c.x - size, c.y - along}, {c.x + size, c.y + along}}
                  : ImRect{{c.x - along, c.y - size}, {c.x + along, c.y + size}};
}

bool drawsTab(ImGuiID window) {
    const State* st = stateOf(ImGui::GetCurrentContext());
    return st && isCustom(*st, window);
}

} // namespace imlui::dock_chrome
