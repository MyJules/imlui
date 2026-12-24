// The areas of a dock tree, for the keyboard: which one has the focus, which one lies beside it, the border between
// them, and a window moved from one to another. What DockSpace's focusArea(), selectTab(), resizeArea() and
// moveWindow() do, on the dock space's ImGui ID.
export module imlui.features.docking.areas;

import std;

import imgui;
import imlui.features.docking.dock_chrome;

export namespace imlui::docking {

/// The area (a leaf node) of the dock space `space` that has the keyboard focus, or had it last; null before any did.
[[nodiscard]] ImGuiDockNode* focusedArea(ImGuiID space);
/// Whether the focus is in an area of `space` now, on a tab or in a window.
[[nodiscard]] bool hasFocus(ImGuiID space);
/// The window an area shows; null in an empty one.
[[nodiscard]] ImGuiWindow* shownWindow(const ImGuiDockNode& area);

/// The nearest area on `side` of `area`, that shares most of that edge; with `windows`, only areas that hold one.
[[nodiscard]] ImGuiDockNode* neighbour(ImGuiID space, const ImGuiDockNode& area, ImGuiDir side, bool windows);
/// The area `step` places after `area` in the order of the tree, of those that hold windows, round the end.
[[nodiscard]] ImGuiDockNode* following(ImGuiID space, const ImGuiDockNode& area, int step);
/// The tab `step` places after the selected one, round the end: its window. Null with fewer than two.
[[nodiscard]] ImGuiWindow* followingTab(const ImGuiDockNode& area, int step);

/// Moves the border of `area` on `side` outwards by `by` pixels; without one there, its border on the other side the
/// same way. As far as the areas along it can shrink. False when nothing moved.
bool moveBorder(ImGuiDockNode& area, ImGuiDir side, float by);

} // namespace imlui::docking

module :private;

namespace imlui::docking {

namespace {

float along(const ImVec2& v, int axis) { return axis == 0 ? v.x : v.y; }
int axisOf(ImGuiDir side) { return side == ImGuiDir_Left || side == ImGuiDir_Right ? 0 : 1; }
/// Whether `side` is the one towards the end: right, down.
bool towardsEnd(ImGuiDir side) { return side == ImGuiDir_Right || side == ImGuiDir_Down; }
int axisOf(const ImGuiDockNode& split) { return split.SplitAxis == ImGuiAxis_X ? 0 : 1; }

void leaves(ImGuiDockNode* node, std::vector<ImGuiDockNode*>& out) {
    if (!node || !node->IsVisible) return;
    if (node->IsLeafNode()) {
        out.push_back(node);
        return;
    }
    for (ImGuiDockNode* child : node->ChildNodes)
        leaves(child, out);
}

std::vector<ImGuiDockNode*> areasOf(ImGuiID space) {
    std::vector<ImGuiDockNode*> out;
    leaves(ImGui::DockBuilderGetNode(space), out);
    return out;
}

const ImGuiDockNode* rootOf(const ImGuiDockNode* node) {
    while (node && node->ParentNode)
        node = node->ParentNode;
    return node;
}

/// How much the side of `node` at a border can give: what its areas along it have over the smallest. `end`: the
/// border is at the node's end (right, bottom).
float slack(const ImGuiDockNode& node, int axis, bool end) {
    if (node.IsLeafNode()) return std::max(0.0f, along(node.Size, axis) - along(ImGui::GetStyle().WindowMinSize, axis));
    const ImGuiDockNode *a = node.ChildNodes[0], *b = node.ChildNodes[1];
    if (!a->IsVisible) return slack(*b, axis, end);
    if (!b->IsVisible) return slack(*a, axis, end);
    if (axisOf(node) == axis) return slack(end ? *b : *a, axis, end);
    return std::min(slack(*a, axis, end), slack(*b, axis, end));
}

/// Keeps the areas of `node` that don't lie at the border as large as they are (what ImGui does when one is dragged).
void keepOthers(ImGuiDockNode& node, int axis, bool end) {
    if (node.IsLeafNode()) return;
    ImGuiDockNode *a = node.ChildNodes[0], *b = node.ChildNodes[1];
    const bool both = a->IsVisible && b->IsVisible;
    if (both && axisOf(node) == axis) {
        (end ? a : b)->WantLockSizeOnce = true;
        keepOthers(end ? *b : *a, axis, end);
        return;
    }
    if (a->IsVisible) keepOthers(*a, axis, end);
    if (b->IsVisible) keepOthers(*b, axis, end);
}

/// The split whose border is `area`'s on `side`; null at the edge of the dock space.
ImGuiDockNode* splitAt(ImGuiDockNode& area, ImGuiDir side) {
    for (ImGuiDockNode *child = &area, *node = area.ParentNode; node; child = node, node = node->ParentNode)
        if (axisOf(*node) == axisOf(side) && node->ChildNodes[0]->IsVisible && node->ChildNodes[1]->IsVisible &&
            node->ChildNodes[towardsEnd(side) ? 0 : 1] == child)
            return node;
    return nullptr;
}

} // namespace

bool hasFocus(ImGuiID space) {
    const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow;
    if (!focused) return false;
    if (const ImGuiDockNode* node = focused->RootWindow->DockNode) return rootOf(node)->ID == space;
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space); // a tab: an item of the window around the areas
    return root && root->HostWindow && focused == root->HostWindow;
}

ImGuiDockNode* focusedArea(ImGuiID space) {
    if (const ImGuiWindow* focused = ImGui::GetCurrentContext()->NavWindow)
        if (ImGuiDockNode* node = focused->RootWindow->DockNode; node && rootOf(node)->ID == space) return node;
    const ImGuiDockNode* root = ImGui::DockBuilderGetNode(space);
    ImGuiDockNode* last = root ? ImGui::DockBuilderGetNode(root->LastFocusedNodeId) : nullptr;
    // Its ID may be another tree's area by now: ImGui gives a deleted node's to a new one.
    if (last && rootOf(last) == root && last->IsLeafNode() && last->IsVisible && last->Windows.Size > 0) return last;
    for (ImGuiDockNode* area : areasOf(space))
        if (area->Windows.Size > 0) return area;
    return nullptr;
}

ImGuiWindow* shownWindow(const ImGuiDockNode& area) {
    if (area.VisibleWindow) return area.VisibleWindow;
    for (ImGuiWindow* window : area.Windows)
        if (window->TabId == area.SelectedTabId) return window;
    return area.Windows.Size > 0 ? area.Windows[0] : nullptr;
}

ImGuiDockNode* neighbour(ImGuiID space, const ImGuiDockNode& area, ImGuiDir side, bool windows) {
    const int axis = axisOf(side), across = 1 - axis;
    ImGuiDockNode* best = nullptr;
    float bestDistance = 0, bestShared = 0;
    for (ImGuiDockNode* other : areasOf(space)) {
        if (other == &area || (windows && other->Windows.Size == 0)) continue;
        const float distance = towardsEnd(side)
                                   ? along(other->Pos, axis) - (along(area.Pos, axis) + along(area.Size, axis))
                                   : along(area.Pos, axis) - (along(other->Pos, axis) + along(other->Size, axis));
        const float shared = std::min(along(area.Pos, across) + along(area.Size, across),
                                      along(other->Pos, across) + along(other->Size, across)) -
                             std::max(along(area.Pos, across), along(other->Pos, across));
        if (distance < 0.0f || shared <= 0.0f) continue;
        if (best && (distance > bestDistance || (distance == bestDistance && shared <= bestShared))) continue;
        best = other;
        bestDistance = distance;
        bestShared = shared;
    }
    return best;
}

ImGuiDockNode* following(ImGuiID space, const ImGuiDockNode& area, int step) {
    std::vector<ImGuiDockNode*> areas = areasOf(space);
    std::erase_if(areas, [&](const ImGuiDockNode* a) { return a != &area && a->Windows.Size == 0; });
    const auto at = std::ranges::find(areas, &area);
    if (at == areas.end() || areas.size() < 2) return nullptr;
    const auto count = std::ssize(areas);
    return areas[static_cast<std::size_t>(((at - areas.begin() + step) % count + count) % count)];
}

ImGuiWindow* followingTab(const ImGuiDockNode& area, int step) {
    const ImGuiTabBar* bar = area.TabBar;
    if (!bar) return nullptr;
    std::vector<ImGuiWindow*> tabs;
    for (const ImGuiTabItem& tab : bar->Tabs)
        if (tab.Window) tabs.push_back(tab.Window);
    const auto at = std::ranges::find(tabs, bar->SelectedTabId, &ImGuiWindow::TabId);
    if (at == tabs.end() || tabs.size() < 2) return nullptr;
    const auto count = std::ssize(tabs);
    return tabs[static_cast<std::size_t>(((at - tabs.begin() + step) % count + count) % count)];
}

bool moveBorder(ImGuiDockNode& area, ImGuiDir side, float by) {
    constexpr auto opposite = [](ImGuiDir s) {
        return s == ImGuiDir_Left    ? ImGuiDir_Right
               : s == ImGuiDir_Right ? ImGuiDir_Left
               : s == ImGuiDir_Up    ? ImGuiDir_Down
                                     : ImGuiDir_Up;
    };
    ImGuiDockNode* split = splitAt(area, side);
    if (!split) split = splitAt(area, opposite(side));
    if (!split) return false;
    const int axis = axisOf(*split);
    ImGuiDockNode &first = *split->ChildNodes[0], &second = *split->ChildNodes[1];
    const float most = towardsEnd(side) ? slack(second, axis, false) : slack(first, axis, true);
    const float moved = std::trunc(std::min(by, most));
    if (!(moved >= 1.0f)) return false; // less than a pixel, or not a number (0/0 from a script)
    const float delta = towardsEnd(side) ? moved : -moved;
    (axis == 0 ? first.SizeRef.x : first.SizeRef.y) = along(first.Size, axis) + delta;
    (axis == 0 ? second.SizeRef.x : second.SizeRef.y) = along(second.Size, axis) - delta;
    keepOthers(first, axis, true);
    keepOthers(second, axis, false);
    return true;
}

} // namespace imlui::docking
