// The layout cache: sizes come up. Immediate-mode layouts place a child before it renders, so a layout that needs a
// child's size (a Row's widths and heights, a stack's `align`, the TopAppBar's right-aligned actions, the
// NavigationRail's destinations, a Card's shadow, the widest claim of an auto-sized window) uses the size measured on
// the last frame, recorded here by ImGui ID. The Renderer records every visual element it renders (its group's size,
// under the ID Frame::Child::id() gives it in its parent's scope); a layout records its own aggregates.
//
// Convergence: a layout that placed something by a size says so (assumeWidth / assumeHeight, or through
// Frame::Child). When the size recorded later in the frame differs from the assumed one by more than half a pixel, the
// layout was stale: another frame is requested, so it settles even when nothing else asks for frames (rendering is on
// demand, a Timer or a posted change renders one frame). A size that keeps changing every frame (a layout that can't
// settle) stops asking after a few frames in a row and is logged once at debug level. A mismatch on a frame that asked
// for the next one already (an animation moves the size, input) doesn't count towards that streak: the size changes
// because something moves it, and the frame it stops on must still be followed by one that fits it (a Card around a
// child whose height eased for 300 ms stayed one step short of it).
//
// Retention: a page a TabBar hides, a branch an If switches off or a section that collapses keeps its sizes, so it is
// placed right (and seen) on the frame it comes back. An entry is dropped only when it is old in frames and in time
// (not used for keepFrames frames and keepSeconds seconds: on-demand rendering renders few frames while idle, an
// animation many per second), and above maxEntries the least recently used ones go first (elements that come and go
// every frame, a Repeater over a changing model). Entries used on this frame or the last are never dropped. Keys are
// the ImGui IDs of elements, made from their instances' ids (Renderer::elementImGuiId), which stay the same while an
// element lives (Repeater/ListView keep their delegates while the item at an index doesn't change, TabBar pages are
// kept) and are never reused: a new element never finds a dead one's size, even at a recycled table address. A new
// ImGui context starts empty.
export module imlui.runtime.layout_cache;

import std;

import imgui;
import imlui.runtime.context_key;
import imlui.log;
import imlui.theme.dpi;
import imlui.runtime.frame_request;
import imlui.runtime.id_map;
import imlui.diag.cache_registry;

export namespace imlui::layout {

/// The size last recorded for `id` (on this frame, the last, or whenever it was last rendered), if it is still kept.
[[nodiscard]] std::optional<ImVec2> lastSize(ImGuiID id);
/// lastSize(), but only when it is settled: the last two sizes recorded for `id` were the same (within half a pixel),
/// and recorded at the current DPI scale (dpiScale(): sizes are pixels, which a zoom changes).
/// Culling (imlui.ui.culling) lays out a child out of view by it, so a size still converging (a first frame, a Card
/// whose window fits its content a frame later) is rendered until it stops changing instead of being kept stale.
[[nodiscard]] std::optional<ImVec2> settledSize(ImGuiID id);
/// `id`'s size isn't settled any more, if it is kept: what it was laid out in changed (its container's width) while it
/// was out of view, so culling measures it again (lastSize() still returns it meanwhile).
void unsettle(ImGuiID id);
/// Notes that a layout placed `id` this frame by a width / height of `size` (its last size, an intrinsic size or a
/// fallback): recordSize() later this frame compares it with the size `id` really had.
void assumeWidth(ImGuiID id, float size);
void assumeHeight(ImGuiID id, float size);
/// Records the size `id` rendered at this frame. Requests another frame when a layout assumed a size that differs by
/// more than half a pixel (unless `id` has mismatched on too many frames in a row that didn't ask for the next one
/// otherwise: see maxSettleFrames). `provisional`: the size came out
/// of a layout that placed something by a size not settled yet (below the view: an estimate, or a last size; see
/// Renderer::noteProvisional), so it isn't settled however often it repeats: a layout may place by it (lastSize), but
/// culling doesn't trust it (settledSize) until a render without such a placement records it.
void recordSize(ImGuiID id, ImVec2 size, bool provisional = false);
/// recordSize() for an element's own group (Renderer::renderElement), which also keeps the element's identity (its
/// instance's id) and its rect's top-left corner, in screen pixels: what elementRect() finds it by. Three stores into
/// the entry recordSize() looks up anyway. `seen` false: it was laid out where nobody sees it (rendered unseen to be
/// measured, or in a window ImGui hides on its first frame), so its size counts but elementRect() doesn't find it there:
/// it isn't on screen, and where it will be isn't known yet.
void recordElement(ImGuiID id, std::uint64_t element, ImVec2 min, ImVec2 size, bool provisional = false,
                   bool seen = true);
/// Records where `element` showed something that isn't laid out (Frame::recordRect: a non-visual element's window, a
/// dialog, the snackbar), or a part of it (`part`: partHash() of its name, 0 for the element itself), under `id`, an ID
/// of its own: elementRect(element, part) finds it as it finds a laid-out element's.
void recordShown(ImGuiID id, std::uint64_t element, std::uint32_t part, ImVec2 min, ImVec2 size);
/// The hash of a part's name that recordShown() and elementRect() take; 0 (the element itself) for "".
[[nodiscard]] std::uint32_t partHash(std::string_view part);

/// Where an element rendered: its rect in screen pixels (ImGui's screen coordinates) and the frame it was recorded on.
struct ElementRect {
    ImVec2 min;
    ImVec2 size;
    int frame = -1;
};
/// The rect `element` (an instance id, Types::elementId) last rendered at (recordElement), if an entry still keeps it:
/// the most recent one, when it rendered under more than one ImGui ID. A walk over the whole cache, so for UI tests
/// and tools (ui.query), never per element or per frame.
/// `part` (partHash()): a part of it that recordShown() recorded, 0 for the element itself.
[[nodiscard]] std::optional<ElementRect> elementRect(std::uint64_t element, std::uint32_t part = 0);

/// Counts the times a frame's layout was stale: a size differed from the one a layout assumed (recordSize), or an
/// element rendered unseen to measure itself (noteStale). Compare the count taken before a frame with the one after:
/// when it moved, the frame placed something by a size it didn't have, and the next frame places it right. The
/// Engine renders such a frame again before presenting it after the window size changed (a resize drag shows each
/// size once, so a layout that settles a frame later would trail the window's edge).
[[nodiscard]] std::uint64_t staleCount();
/// Counts a stale layout that recordSize() doesn't see (Renderer::renderUnseen: drawn clipped, shown next frame).
void noteStale();

/// Consecutive frames a size may differ from the assumed one before its mismatches stop requesting frames. A frame
/// that requested the next one already (frameRequested()) when the mismatch was found resets the count instead.
inline constexpr int maxSettleFrames = 8;

/// Retention: an entry not used for keepFrames frames and keepSeconds seconds (ImGui time) is dropped.
inline constexpr int keepFrames = 600;
inline constexpr double keepSeconds = 60.0;
/// How often (in frames) the entries old in frames and in time are looked for: a walk over the whole cache, which a
/// big page holds thousands of entries in, so not every frame. It delays a drop by up to as many frames. The cap
/// (maxEntries) is checked every frame, and costs a walk only when it is passed (see capTarget, capRetryFrames).
inline constexpr int ageSweepFrames = 64;
/// Above this many entries, the least recently used ones are dropped (never those used on this frame or the last),
/// down to capTarget: the walk over the cache that finds them is then due only after as many new entries.
inline constexpr std::size_t maxEntries = 16384;
inline constexpr std::size_t capTarget = maxEntries - maxEntries / 8;
/// When a drop over the cap couldn't bring the cache under maxEntries (its entries are live: a page that shows more
/// elements than that), the next try waits capRetryFrames frames, or until the cache grew by capRetryGrowth: until
/// then nothing more could go, and every frame would walk the whole cache for nothing.
inline constexpr int capRetryFrames = 64;
inline constexpr std::size_t capRetryGrowth = maxEntries / 8;

/// Number of entries (tests: the cache doesn't grow while elements come and go).
[[nodiscard]] std::size_t cacheEntries();

} // namespace imlui::layout

module :private;

namespace imlui::layout {

namespace {

constexpr float tolerance = 0.5f;
/// Entries used on this frame or the last are live: never dropped, whatever the cap.
constexpr int liveFrames = 2;

struct CacheEntry {
    std::optional<ImVec2> size;
    int touched = 0;                         ///< last frame it was read, assumed or recorded
    double touchedTime = 0.0;                ///< ImGui time of that frame
    std::array<int, 2> assumedFrame{-1, -1}; ///< frame of the last assumeWidth / assumeHeight
    std::array<float, 2> assumed{};
    int mismatchFrame = -1; ///< last frame a recorded size differed from an assumed one
    int streak = 0;         ///< mismatches on consecutive frames
    bool logged = false;
    bool settled = false; ///< the last record repeated the size before it
    float scale = 0.0f;   ///< dpiScale() at the last record
    // recordElement(): the element whose own group this is (0: a layout's aggregate, or never recorded as one), its
    // rect's top-left corner and the frame of that record.
    std::uint64_t element = 0;
    ImVec2 min{};
    int recorded = -1;
    std::uint32_t part = 0; ///< recordShown(): which part of the element (partHash), 0 the element itself
};

struct Cache {
    std::uint64_t context = 0; ///< the key of the ImGui context the entries are of (contextKey())
    int sweptFrame = -1;
    int ageSweptFrame = -1;
    int capBlockedFrame = -1;      ///< frame of the last drop over the cap that left the cache above it (-1: none)
    std::size_t capBlockedSize = 0; ///< the cache's size after it
    IdMap<CacheEntry> entries; ///< looked up for every element rendered (and every placement), thousands of times a frame
};

Cache cache; // main thread only, like all ImGui code

/// Drops the entries that are old in frames and in time (every ageSweepFrames), then, above maxEntries, the least
/// recently used ones that aren't live.
void sweep(IdMap<CacheEntry>& map, int frame, double now) {
    if (cache.ageSweptFrame < 0 || frame - cache.ageSweptFrame >= ageSweepFrames || frame < cache.ageSweptFrame) {
        cache.ageSweptFrame = frame;
        map.eraseIf([&](std::uint64_t, const CacheEntry& e) {
            return frame - e.touched >= keepFrames && now - e.touchedTime >= keepSeconds;
        });
    }
    if (map.size() <= maxEntries) return;
    if (cache.capBlockedFrame >= 0 && frame >= cache.capBlockedFrame && frame - cache.capBlockedFrame < capRetryFrames &&
        map.size() < cache.capBlockedSize + capRetryGrowth)
        return; // the last try found too few entries that may go (see capRetryFrames)
    // (last frame used, id) of the entries that may go. Not reserved for the whole map: on a page whose entries are
    // mostly live, few may go.
    std::vector<std::pair<int, std::uint64_t>> old;
    map.forEach([&](std::uint64_t id, const CacheEntry& e) {
        if (frame - e.touched >= liveFrames) old.emplace_back(e.touched, id);
    });
    const std::size_t drop = std::min(old.size(), map.size() - capTarget);
    std::ranges::nth_element(old, old.begin() + static_cast<std::ptrdiff_t>(drop));
    for (std::size_t i = 0; i < drop; ++i)
        map.erase(old[i].second);
    const bool blocked = map.size() > maxEntries;
    cache.capBlockedFrame = blocked ? frame : -1;
    cache.capBlockedSize = blocked ? map.size() : 0;
}

/// The entries of the current ImGui context, swept once per frame.
IdMap<CacheEntry>& entries() {
    const std::uint64_t context = contextKey();
    if (cache.context != context) {
        cache.entries.clear();
        cache.context = context;
        cache.sweptFrame = -1;
        cache.ageSweptFrame = -1;
        cache.capBlockedFrame = -1;
    }
    const int frame = ImGui::GetFrameCount();
    if (cache.sweptFrame != frame) {
        cache.sweptFrame = frame;
        sweep(cache.entries, frame, ImGui::GetTime());
    }
    return cache.entries;
}

void markUsed(CacheEntry& e) {
    e.touched = ImGui::GetFrameCount();
    e.touchedTime = ImGui::GetTime();
}

CacheEntry& touch(ImGuiID id) {
    CacheEntry& e = entries()[id];
    markUsed(e);
    return e;
}

void assume(ImGuiID id, std::size_t axis, float size) {
    CacheEntry& e = touch(id);
    e.assumedFrame[axis] = e.touched;
    e.assumed[axis] = size;
}

} // namespace

std::optional<ImVec2> lastSize(ImGuiID id) {
    CacheEntry* e = entries().find(id);
    if (!e) return std::nullopt;
    markUsed(*e);
    return e->size;
}

std::optional<ImVec2> settledSize(ImGuiID id) {
    CacheEntry* e = entries().find(id);
    if (!e) return std::nullopt;
    markUsed(*e);
    if (!e->settled || e->scale != dpiScale()) return std::nullopt;
    return e->size;
}

void unsettle(ImGuiID id) {
    if (CacheEntry* e = entries().find(id)) e->settled = false;
}

void assumeWidth(ImGuiID id, float size) { assume(id, 0, size); }
void assumeHeight(ImGuiID id, float size) { assume(id, 1, size); }

namespace {

/// recordSize() into `e`, the entry of `id` just touched.
void record(CacheEntry& e, ImGuiID id, ImVec2 size, bool provisional) {
    const int frame = e.touched;
    const std::array<float, 2> got{size.x, size.y};
    bool mismatch = false;
    for (std::size_t axis = 0; axis < 2; ++axis) {
        if (e.assumedFrame[axis] != frame) continue;
        e.assumedFrame[axis] = -1; // compared once: a second record this frame (an aggregate) needs a new assumption
        if (std::fabs(got[axis] - e.assumed[axis]) > tolerance) mismatch = true;
    }
    e.settled = !provisional && e.size && std::fabs(e.size->x - size.x) <= tolerance &&
                std::fabs(e.size->y - size.y) <= tolerance;
    e.size = size;
    e.scale = dpiScale();
    if (!mismatch) return;
    noteStale();
    if (e.mismatchFrame == frame) return; // already counted (and requested) this frame
    const bool consecutive = e.mismatchFrame == frame - 1;
    e.mismatchFrame = frame;
    if (frameRequested()) { // the next frame comes anyway: its layout fits this size
        e.streak = 0;
        return;
    }
    e.streak = consecutive ? e.streak + 1 : 1;
    if (e.streak <= maxSettleFrames) {
        requestFrame();
    } else if (!e.logged) {
        e.logged = true;
        log::debug("layout: the size of item {:#010x} changed on {} frames in a row; not requesting more frames for it",
                   id, e.streak);
    }
}

} // namespace

void recordSize(ImGuiID id, ImVec2 size, bool provisional) { record(touch(id), id, size, provisional); }

void recordElement(ImGuiID id, std::uint64_t element, ImVec2 min, ImVec2 size, bool provisional, bool seen) {
    CacheEntry& e = touch(id);
    e.element = element;
    if (seen) {
        e.min = min;
        e.recorded = e.touched;
    }
    e.part = 0;
    record(e, id, size, provisional);
}

void recordShown(ImGuiID id, std::uint64_t element, std::uint32_t part, ImVec2 min, ImVec2 size) {
    CacheEntry& e = touch(id);
    e.element = element;
    e.min = min;
    e.recorded = e.touched;
    e.part = part;
    e.size = size; // not a layout's size: no layout places by it, so nothing is compared or settled
}

std::uint32_t partHash(std::string_view part) {
    if (part.empty()) return 0;
    const std::uint32_t h = ImHashStr(part.data(), part.size());
    return h == 0 ? 1u : h;
}

std::optional<ElementRect> elementRect(std::uint64_t element, std::uint32_t part) {
    if (element == 0 || !ImGui::GetCurrentContext() || cache.context != contextKey()) return std::nullopt;
    std::optional<ElementRect> found;
    cache.entries.forEach([&](std::uint64_t, const CacheEntry& e) {
        if (e.element != element || e.part != part || !e.size || (found && found->frame >= e.recorded)) return;
        found = ElementRect{.min = e.min, .size = *e.size, .frame = e.recorded};
    });
    return found;
}

std::size_t cacheEntries() { return entries().size(); }

namespace {
std::uint64_t staleLayouts = 0; // main thread only, like the cache
}

std::uint64_t staleCount() { return staleLayouts; }
void noteStale() { ++staleLayouts; }

namespace {

// The cache registry (imlui.diag.cache_registry): its size and bound.
const bool registeredCache = diag::registerCache(
    "layout.cache", diag::Bound::lru(maxEntries, keepFrames, keepSeconds),
    // Read as it is: cacheEntries() sweeps (and needs a frame), a size asked for must change nothing.
    [](const diag::CacheContext&) {
        if (cache.context == 0 || cache.context != contextKey()) return diag::CacheSize{};
        return diag::CacheSize{.entries = cache.entries.size(), .bytes = cache.entries.bytes()};
    },
    // Low memory: every entry that isn't live goes. An element shown again lays out from scratch (a frame late at
    // worst, as after the age sweep).
    [] {
        if (cache.context == 0 || cache.context != contextKey()) return;
        const int frame = ImGui::GetFrameCount();
        cache.entries.eraseIf([&](std::uint64_t, const CacheEntry& e) { return frame - e.touched >= liveFrames; });
        cache.capBlockedFrame = -1;
        cache.capBlockedSize = 0;
    });

} // namespace

} // namespace imlui::layout
