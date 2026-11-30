// Owned windows: the ImGui child windows an element opens (a Card, a ScrollView, a Box's layers), deleted once the
// element is gone. ImGui never deletes a window, and an element's IDs are made from its instance's id, which is never
// reused (Renderer::elementImGuiId): a window an element opened is never submitted again once the element died, yet it
// would keep its ImGuiWindow, its draw list buffers and its state for the rest of the run, and every NewFrame would
// walk it. A view that builds its elements again (a ListView whose rows are regrouped as the window is resized, a
// Repeater over a changing model) would grow without bound: a grid of 36 cards resized back and forth left ~330 windows
// per sweep, a few KB each.
//
// An element records the windows it opens (Owner::note, right after BeginChild: the current window is the child), and
// its Owner, destroyed with it, hands them over. collect(), between frames, deletes them with the child windows under
// them (imgui::discardChildWindows), once none of them is in use (drawn in the current or the previous frame, focused,
// hovered, ...: an element may die in the middle of the frame that drew it), retrying on later frames until then.
// The window of an element that lives on is never touched: a hidden page, a branch an If switched off, a collapsed
// section keep theirs (their scroll position, their auto-fitted size) for when they come back.
export module imlui.ui.owned_windows;

import std;

import imgui;

export namespace imlui::windows {

/// The windows of one element. A member of the element: notes the windows it opens, and releases them when destroyed.
class Owner {
public:
    Owner() = default;
    ~Owner();
    Owner(const Owner&) = delete;
    Owner& operator=(const Owner&) = delete;
    Owner(Owner&&) = delete;
    Owner& operator=(Owner&&) = delete;

    /// Records the current window (the child window just begun) as one of the element's. Cheap when it is the window
    /// noted last (the common case: one window per element).
    void note();
    /// The windows noted (for tests).
    [[nodiscard]] const std::vector<ImGuiID>& ids() const;

private:
    std::vector<ImGuiID> m_ids;
};

/// Deletes the windows of the elements destroyed so far that aren't in use any more (see the module comment). Call
/// between frames, with the context the windows are in current; the engine does it after presenting each frame.
/// Returns how many windows were deleted (child windows under them included).
std::size_t collect();
/// Windows released by destroyed elements and not deleted yet (in use, or collect() hasn't run).
[[nodiscard]] std::size_t pendingCount();
/// Forgets the released windows without deleting them (their context is going away).
void clear();

} // namespace imlui::windows

module :private;

namespace imlui::windows {

namespace {

/// Released windows waiting for collect(), main thread only (like all ImGui code). Allocated once and never destroyed:
/// an element's Owner may be destroyed during static destruction (a host whose Engine is static closes its Lua state
/// then), maybe after this file's statics.
std::vector<ImGuiID>& released() {
    static auto* const ids = new std::vector<ImGuiID>; // never deleted
    return *ids;
}

} // namespace

Owner::~Owner() {
    if (m_ids.empty()) return;
    try {
        std::vector<ImGuiID>& out = released();
        out.insert(out.end(), m_ids.begin(), m_ids.end());
    } catch (
        ...) { // NOLINT(bugprone-empty-catch): out of memory in a destructor: the windows stay, as ImGui keeps them
    }
}

void Owner::note() {
    const ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (!ctx || !ctx->CurrentWindow) return;
    const ImGuiID id = ctx->CurrentWindow->ID;
    if (!m_ids.empty() && m_ids.back() == id) return;
    if (const auto it = std::ranges::find(m_ids, id); it != m_ids.end()) {
        std::iter_swap(it, m_ids.end() - 1); // the next note() of it is the cheap one
        return;
    }
    m_ids.push_back(id);
}

const std::vector<ImGuiID>& Owner::ids() const { return m_ids; }

std::size_t collect() {
    std::vector<ImGuiID>& ids = released();
    if (ids.empty() || !ImGui::GetCurrentContext()) return 0;
    int count = static_cast<int>(std::min<std::size_t>(ids.size(), std::numeric_limits<int>::max()));
    const std::size_t rest = ids.size() - static_cast<std::size_t>(count);
    const int deleted = imgui::discardChildWindows(ids.data(), &count);
    // The ones still in use moved to the front; any beyond what one call takes follow them.
    ids.erase(ids.begin() + count, ids.end() - static_cast<std::ptrdiff_t>(rest));
    return static_cast<std::size_t>(deleted);
}

std::size_t pendingCount() { return released().size(); }

void clear() { released().clear(); }

} // namespace imlui::windows
