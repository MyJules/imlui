// ListView: a ScrollView whose children come from `model` / `delegate`, virtualized: it builds and renders only the
// delegates in view (and a margin around it), and stands in empty space for the others.
//
// The Lua side (src/resources/imlui/_dsl/containers.lua) builds the delegates: `__count(self)` resolves the model once
// a render and returns its length, `__range(self, first, last)` returns the delegates for model indices first..last
// (built on demand, cached). This element decides which indices that is, from the scroll position and the items'
// heights: `itemHeight` when it's set, otherwise the heights it measured, with their average standing in for the items
// it hasn't rendered yet. Items above the first one in view are measured too (the margin), and when that changes where
// the first one in view starts, the scroll moves by the same amount on the next frame, so what is on screen doesn't
// jump. With a C++ list model (`__count`'s second result), the measured heights follow their rows: the model's change
// log (ListModel::changesSince) moves them along with insertions, removals, moves and sorts, instead of each index
// keeping the height of the row it held. A ListView without a delegate is a plain ScrollView of its own children.
//
// Scrolling from a script: `followBottom` keeps the view at the end while it is there (checked at the start of a
// frame against ImGui's scroll range, which is the last frame's content), and positionViewAtIndex() remembers a
// request that every frame turns into a scroll target from the heights known by then, until the scroll is at the
// target and no height changed (the item is then where it was asked to be), for at most maxPositionFrames frames.
// Without a delegate both work on the children as the stack placed them: their sizes in the layout cache, stacked the
// way imlui::renderStack stacks them.
export module imlui.ui.elements.list_view;

import std;

import lua;
import imgui;
import imlui.lua.errors;
import imlui.lua.node;
import imlui.types.frame;
import imlui.types.list_model;
import imlui.types.lua_convert;
import imlui.types.type_builder;
import imlui.types.ui_state;
import imlui.ui.culling;
import imlui.ui.delegates;
import imlui.ui.elements.scroll_view;
import imlui.runtime.frame_request;
import imlui.runtime.item_size;
import imlui.runtime.layout_box;
import imlui.runtime.layout_cache;
import imlui.types.props;
import imlui.ui.renderer;
import imlui.ui.stack_layout;

export namespace imlui {

/// A ScrollView whose children come from `model` / `delegate` (Lua side), every ScrollView prop. Only the delegates
/// in view, and a margin of half the view's height above and below it, are built and rendered.
///
/// Props:   itemHeight = unset (measured), followBottom = false, cacheSize = 256, firstVisibleIndex (read-only)
/// Methods: positionViewAtIndex(index, mode); ScrollView's, scrollToBottom() correcting for estimated heights
class ListView final : public ScrollView {
public:
    /// Where positionViewAtIndex() puts the item: its top at the view's top, its middle at the view's middle, its
    /// bottom at the view's bottom, or the least scroll that shows all of it (its top, when it is taller than the
    /// view).
    enum class Position { Beginning, Center, End, Contain };

    static void declare(TypeBuilder<ListView>& type);

    /// The most items a model shows: the first ones of a longer model (`model = math.huge`, a count gone wrong), which
    /// would otherwise take gigabytes of measured heights, are shown, and the excess is reported once.
    static constexpr std::size_t maxItems = std::size_t{1} << 22;

    /// The height of every item (dp). Unset (or not > 0, or past maxItemHeight: infinite): each item's height is
    /// measured when it renders, and the average of the measured ones stands in for the others.
    [[nodiscard]] std::optional<float> itemHeight() const;
    void setItemHeight(std::optional<float> itemHeight);

    /// The tallest item: an `itemHeight` (dp) above it is none, a taller measured item (pixels) counts as this tall.
    /// Far from what a float holds, so that maxItems of them, scaled and added up, stay finite.
    static constexpr float maxItemHeight = 1e9f;

    /// The height of the content (pixels, without the padding) when the element last rendered: every item's height
    /// (measured or estimated) and the gaps between them.
    [[nodiscard]] float contentHeight() const;
    /// The model indices (1-based, inclusive) rendered last time; {0, -1} when none were.
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> renderedRange() const;
    /// The measured height (pixels) of item `index` (1-based); nullopt when it isn't measured (never rendered, taking
    /// no space, out of range, or `itemHeight` is set).
    [[nodiscard]] std::optional<float> measuredHeight(std::int64_t index) const;

    /// Keeps the view at the end while it is scrolled there (a log, a chat): new items, taller items, a smaller view.
    [[nodiscard]] bool followBottom() const;
    void setFollowBottom(bool followBottom);
    /// The delegates the Lua side keeps built: at most max(cacheSize, 4 x the items shown), the ones shown longest ago
    /// dropped first. At least 0.
    [[nodiscard]] int cacheSize() const;
    void setCacheSize(int cacheSize);
    /// The default cacheSize.
    static constexpr int defaultCacheSize = 256;
    /// The model index (1-based) of the first item in view when the element last rendered; 0 when none was.
    [[nodiscard]] std::int64_t firstVisibleIndex() const;

    /// Scrolls so that item `index` (1-based, clamped to the model) is where `mode` says (Beginning when unset),
    /// built or not: from the next render on, until it is there.
    void positionViewAtIndex(std::int64_t index, std::optional<Position> mode);
    /// Scrolls to the end: the last item's bottom at the view's bottom, as positionViewAtIndex() places it (corrected
    /// as the items there are measured).
    void scrollToBottom() override;

    /// ScrollView's, with the first item in view and how far the view's top is past it, and whether followBottom kept
    /// the view at the end.
    [[nodiscard]] std::optional<UiState> saveUiState() const override;
    /// ScrollView's scroll offset, then the first item in view it was saved with (as positionViewAtIndex does, the
    /// view's top as far past the item's): the estimated heights of the items not measured yet may place the offset
    /// elsewhere. At the end (followBottom), it starts there anyway.
    void restoreUiState(const UiState& state) override;

protected:
    void renderContent(Frame& frame) override;
    /// A position set from a script (contentY, scrollTo...) drops a positionViewAtIndex() that hasn't landed: the
    /// last request wins.
    void scrollRequested() override;
    /// One Tab stop, which Enter goes into (the arrows then go through the items).
    [[nodiscard]] bool tabsThroughContent() const override { return false; }

private:
    /// renderContent() without a delegate: the own children, stacked by ScrollView, with followBottom and positions.
    void renderOwnChildren(Frame& frame);
    /// The scroll that puts an item at `t` (content y), `h` tall, where `mode` says in a view `viewHeight` tall
    /// scrolled to `scrollY`.
    [[nodiscard]] static float placeScroll(float t, float h, Position mode, float scrollY, float viewHeight);
    /// followBottom's scroll to `maxScroll` from `scrollY`, unless the last one left the scroll where it was.
    void followEnd(Frame& frame, float maxScroll, float scrollY);
    /// Moves the measured heights along with the changes of `model` since m_modelRevision (its change log), so that
    /// each row keeps its height wherever it moved; nothing when the log doesn't reach back that far (the heights then
    /// stay per index).
    void followRows(const ListModel& model);
    /// Moves the pinned items along with the same changes, from the model's length at m_modelRevision; one whose row
    /// went is dropped. Nothing when the log doesn't reach back that far. With `itemHeight` too, unlike the heights.
    void followPins(const ListModel& model);
    /// Recomputes the sums over m_heights and the step tree from scratch.
    void recount();

    /// Per index: the measured height in pixels, `unmeasured`, or `noSpace` (nothing visual: a delegate that returned
    /// nil, a hidden or non-visual element), which takes no space and no gap.
    static constexpr float unmeasured = -1.0f;
    static constexpr float noSpace = -2.0f;

    /// Prefix sums over the items' steps, so where an index starts and which index is at a y are O(log n), not a walk
    /// from index 0 (a million-row list scrolled to its end). A Fenwick tree whose nodes hold, for their range of
    /// indices, the measured heights' sum, how many are measured and how many take space (measured or not). The
    /// steps of a range are then `heights + (spaced - measured) * estimate + spaced * gap`: the estimate and the gap
    /// apply arithmetically, so a new estimate (each measured height moves the average) or `spacing` needs no update.
    class StepTree {
    public:
        /// Makes the tree hold `heights` (per index: a height, `unmeasured` or `noSpace`): O(n), or O(k log n) when
        /// it held all but the last k of them (the model grew).
        void assign(const std::vector<float>& heights);
        /// The least height the tree counts a measured item (and the estimate) at: 1 - gap for a negative gap, so that
        /// each step is at least a pixel (else 0). Changing it rebuilds the tree from `heights`.
        void setFloor(float floor, const std::vector<float>& heights);
        [[nodiscard]] float floor() const { return m_floor; }
        /// Keeps the first `n` indices (the model shrank).
        void truncate(std::size_t n);
        /// Index `i` changed from `old` to `h`.
        void update(std::size_t i, float old, float h);
        /// Where index `i` starts: the steps of the indices before it.
        [[nodiscard]] float top(std::size_t i, float gap, float estimate) const;
        /// The last index (up to size()) whose top is at most `y`. Needs every step >= 0 (floor() + gap >= 0).
        [[nodiscard]] std::size_t lastStartingBy(float y, float gap, float estimate) const;
        /// The first index from `i` on that takes space (size() when none does): the end of a run of noSpace items.
        [[nodiscard]] std::size_t nextSpaced(std::size_t i) const;
        /// The last index before `i` that takes space, if any.
        [[nodiscard]] std::optional<std::size_t> previousSpaced(std::size_t i) const;

    private:
        struct Node {
            double heights = 0.0;
            std::uint32_t measured = 0; // unsigned: a change's difference wraps, and the sums come out right
            std::uint32_t spaced = 0;
        };
        [[nodiscard]] Node entry(float h) const;
        [[nodiscard]] static double value(const Node& sum, float gap, float estimate);
        /// The sum of the indices before `i`.
        [[nodiscard]] Node prefix(std::size_t i) const;
        /// The largest i (up to size()) for which `fits(prefix(i))`, a predicate that holds up to some i.
        template <class Fits>
        [[nodiscard]] std::size_t descend(Fits fits) const;
        [[nodiscard]] std::size_t size() const;
        std::vector<Node> m_nodes; ///< 1-based (m_nodes[0] is unused): node j sums the indices (j - lowbit(j), j]
        float m_floor = 0.0f;
    };

    /// Sets the height of index `i`; returns whether it changed by more than half a pixel.
    bool setHeight(std::size_t i, float h);
    /// The space index `i` takes, its gap below included: its height (at least the tree's floor) and the gap, 0 for
    /// noSpace. `estimate` is floored already (see renderContent).
    [[nodiscard]] float step(std::size_t i, float gap, float estimate) const;
    /// Where index `i` starts, from the top of the content.
    [[nodiscard]] float top(std::size_t i, float gap, float estimate) const;
    /// When index `i` starts a run of more than longRunLength items known to take no space (before `to`): the
    /// run's end. Such a run is visited only in part on a frame (spacelessProbe of its items, see renderContent).
    [[nodiscard]] std::optional<std::size_t> longSpacelessRun(std::size_t i, std::size_t to) const;
    /// The end of the range from `i` (before `to`) that holds no long run of noSpace items: what can be asked of
    /// `__range` and rendered in one go.
    [[nodiscard]] std::size_t spanEnd(std::size_t i, std::size_t to) const;
    /// The part of the long run [s, e) visited on this frame: spacelessProbe items, from an offset that moves on
    /// every frame that visits one, so every item of the run is checked again over a few frames.
    [[nodiscard]] std::pair<std::size_t, std::size_t> spacelessWindowOf(std::size_t s, std::size_t e) const;
    /// The height of an item that wasn't measured: the measured ones' average, else a list item's.
    [[nodiscard]] float estimate(const Frame& frame) const;
    /// The scroll that puts index `i` where `mode` says in a view `viewHeight` tall scrolled to `scrollY`.
    [[nodiscard]] float positionScroll(std::size_t i, Position mode, float scrollY, float viewHeight, float gap,
                                       float estimate, std::optional<float> fixed) const;
    /// Sets firstVisibleIndex, and tells Lua when it changed.
    void publishFirstVisible(std::int64_t index);
    /// Scales the measured heights by `ratio` (a new DPI scale: a zoom, another monitor), so they stay what the items
    /// measure until they are measured again.
    void rescaleHeights(double ratio);

    // renderContent() with a delegate, step by step: syncModel, measureView, renderSpan (by an ItemRenderer), then
    // settleScroll. The order is the one the scroll steering and anchoring need: the view is read before anything
    // renders, the anchor is found before the items above it are measured, the scroll is set after all rendered.

    /// What a render measures the items by: the model's length, the gap, `itemHeight` and the estimate.
    struct Metrics;
    /// The view a render shows, read before anything renders, and whether it steers the scroll (measureView).
    struct View;
    /// What renderSpan() rendered: the range, the anchor (the first item in view) and whether heights changed.
    struct Span;
    /// Renders the delegates: one at a y (placed across by the stack's `align`), and the spans `__range` gives.
    class ItemRenderer;

    /// stepOf an index by `m`: the fixed step with `itemHeight`, else step().
    [[nodiscard]] float stepOf(std::size_t i, const Metrics& m) const;
    /// Matches the heights to the model before a render: the DPI scale, a C++ model's moved rows (`model`, null for a
    /// Lua model), the least step, the model's length.
    void syncModel(Frame& frame, const ListModel* model, const Metrics& m);
    /// The view in content coordinates, and the steering of this render (followBottom, positions): the first render of
    /// a frame steers, unless ScrollView puts its scroll back.
    [[nodiscard]] View measureView(const Frame& frame);
    /// Renders the items in view and in the margin around it, then the held ones out of it (anchorSpan, renderAbove,
    /// renderFromAnchor, renderHeld). `keyable`: a Lua model, whose `key` keeps held delegates by their row.
    Span renderSpan(ItemRenderer& items, const Metrics& m, const View& view, bool keyable);
    /// The first item in view (the anchor) and its top, and the first item of the margin above it.
    void anchorSpan(const Metrics& m, const View& view, Span& span) const;
    /// Renders and measures the items of the margin above the anchor.
    void renderAbove(ItemRenderer& items, const Metrics& m, const View& view, Span& span);
    /// Renders the items from the anchor down, until past the view and the margin.
    void renderFromAnchor(ItemRenderer& items, const Metrics& m, const View& view, Span& span);
    /// Renders the items held last frame (m_pinned) that are out of the range now.
    void renderHeld(ItemRenderer& items, const Metrics& m, const View& view, Span& span, bool keyable);
    /// After the items: the content's height, the scroll (a position asked for, followBottom, the anchor kept in
    /// place), another frame while heights change, firstVisibleIndex.
    void settleScroll(Frame& frame, const Metrics& m, const View& view, const Span& span);

    /// A positionViewAtIndex() call that hasn't landed yet.
    struct PendingPosition {
        std::int64_t index = 1;
        Position mode = Position::Beginning;
        int frames = 0;      ///< scroll targets set for it so far
        float offset = 0.0f; ///< pixels added to the scroll that places the item (restoreUiState)
    };
    /// Frames a position may take to land before it is dropped (heights that keep changing).
    static constexpr int maxPositionFrames = 20;

    std::optional<float> m_itemHeight;
    bool m_followBottom = false;
    int m_cacheSize = defaultCacheSize;
    bool m_following = true;    ///< the view was at the end last frame (it starts there)
    float m_viewHeight = -1.0f; ///< the visible content height last frame (pixels)
    float m_followTarget = -1.0f; ///< the scroll followBottom asked for last frame (-1: none), and the scroll then
    float m_followScroll = -1.0f;
    std::int64_t m_firstVisible = 0;
    float m_firstVisibleOffset = 0.0f; ///< last frame: how far the view's top was past the first item in view's (pixels)
    std::optional<PendingPosition> m_position;
    int m_steerFrame = -1; ///< ImGui frame of the last render that scrolled for the above (the first one of a frame)
    /// Without a delegate: where the item a position is for was placed last frame (top, height), to tell it landed.
    std::optional<std::pair<float, float>> m_ownPlaced;

    /// The C++ list model the last render showed (its objectId(), 0 for none), its revision and its length then: the
    /// heights and the pinned items follow its rows (followRows, followPins).
    std::uint64_t m_modelId = 0;
    std::uint64_t m_modelRevision = 0;
    std::size_t m_modelLength = 0;

    std::vector<float> m_heights; ///< per model index (0-based), when `itemHeight` is unset
    float m_scale = 0.0f;         ///< dpiScale() m_heights were measured at (0: none yet)
    bool m_tooMany = false;       ///< a model longer than maxItems was reported
    double m_measuredSum = 0.0;   ///< the measured heights' sum
    std::size_t m_measured = 0;   ///< how many are measured
    std::size_t m_spaceless = 0;  ///< how many take no space
    StepTree m_steps;             ///< m_heights' prefix sums

    /// A run of more items than this known to take no space (delegates that returned nil, hidden elements: a filter)
    /// is not visited in full on every frame, which would cost as much as the run is long: spacelessProbe of its
    /// items are (asked of `__range` and checked whether they take space now), at an offset (m_spacelessOffset) that
    /// moves by as much on each frame that probes one. A shorter run is visited in full, as every other item in range.
    /// The probe is small: the items it visits are new to the Lua side's delegate cache on most frames, so built.
    static constexpr std::size_t longRunLength = 256;
    static constexpr std::size_t spacelessProbe = 32;
    std::size_t m_spacelessOffset = 0;

    float m_contentHeight = 0.0f;
    std::int64_t m_first = 0;
    std::int64_t m_last = -1;
    int m_unsettled = 0; ///< consecutive frames on which heights changed
    /// An item that held the active item, the nav focus, an open popup or a non-visual element when it last rendered:
    /// it renders out of range too (cull::held), while the delegate at its index is the one that held.
    struct Pin {
        std::size_t index; ///< 0-based
        std::uint64_t id;  ///< the delegate's element identity (Renderer::elementId; 0: unknown)
    };
    /// At most maxPinned.
    std::vector<Pin> m_pinned;
    static constexpr std::size_t maxPinned = 16;
    /// With a `key` (a plain Lua model), a held delegate no longer at its index is looked for this many indices above
    /// and below it (rows inserted or removed above it), nearest first, on the frame it moved.
    static constexpr std::size_t pinReach = 32;
};

} // namespace imlui

template <>
struct imlui::EnumNames<imlui::ListView::Position> {
    static constexpr std::pair<imlui::ListView::Position, std::string_view> values[] = {
        {imlui::ListView::Position::Beginning, "beginning"},
        {imlui::ListView::Position::Center, "center"},
        {imlui::ListView::Position::End, "end"},
        {imlui::ListView::Position::Contain, "contain"},
    };
};

module :private;

namespace imlui {

namespace {

/// The height an unmeasured item is assumed to have before any was measured (dp): a one-line Material list item.
constexpr float defaultItemHeight = 56.0f;

/// The largest gap between items, either way (pixels); a `spacing` past it is none. A float holds the step it is part
/// of (StepTree's floor, 1 - gap) to the pixel.
constexpr float maxGap = 1e6f;

/// The tallest content (pixels): what is past it can't be scrolled to. ImGui casts positions to int, undefined past
/// its range, which millions of tall items (or a few absurd ones, through the average) reach.
constexpr float maxContentHeight = 1e9f;

} // namespace

void ListView::declare(TypeBuilder<ListView>& type) {
    type.doc("A virtualized `ScrollView` (it takes every `ScrollView` prop) whose children come from `model` / "
             "`delegate`: only the items in view, and half a view's height above and below, are built and rendered.\n"
             "Built delegates are cached (by index, or by `key`); without `delegate` its own children are used, like a "
             "`ScrollView`'s.");
    type.extends<ScrollView>();
    type.property("itemHeight", &ListView::itemHeight, &ListView::setItemHeight)
        .doc("Every item's height (dp). Unset (or not > 0, or infinite): each item is measured as it renders, and the "
             "measured ones' average stands in for the others.")
        .property("followBottom", &ListView::followBottom, &ListView::setFollowBottom)
        .doc("Keeps the view at the end while it is scrolled there (`false`): new items, items that turn out taller "
             "and a smaller view keep the last item in view, for a log or a chat. Scrolling up stops it; scrolling "
             "back to the end starts it again. A list starts at the end. Works with its own children too.")
        .property("cacheSize", &ListView::cacheSize, &ListView::setCacheSize)
        .doc("How many built delegates are kept (256): at most max(`cacheSize`, 4 x the items shown), the ones shown "
             "longest ago dropped first. A delegate dropped is built again when it comes back into view.")
        .property("firstVisibleIndex", &ListView::firstVisibleIndex)
        .doc("Read-only: the model index (1-based) of the first item at least partly in view when the list last "
             "rendered; 0 before that, with an empty model or without a `delegate`.")
        .method("positionViewAtIndex", &ListView::positionViewAtIndex, {"index", "mode"})
        .doc("Scrolls so that item `index` (1-based; clamped to 1..the model's length) is placed by `mode`: "
             "`\"beginning\"` (default: its top at the view's top), `\"center\"`, `\"end\"` (its bottom at the view's "
             "bottom) or `\"contain\"` (the least scroll that shows all of it). Works for items never built: it "
             "scrolls by the heights known (`itemHeight`, else the measured ones and their average), and corrects "
             "on the next frames as the items there are measured. Takes effect at the next render; nothing with an "
             "empty model. Without a `delegate`, `index` counts its visible children (an inline container's spliced "
             "in).")
        .docMember("scrollToBottom", "Scrolls to the end: the last item's bottom at the view's bottom, as "
                                     "`positionViewAtIndex` places it (corrected on the next frames as the items "
                                     "there are measured).")
        .docMember("spacing", "The gap between items (dp). Unset: ImGui's item spacing. A negative one overlaps "
                              "the items, each still at least a pixel below the one before.");
}

std::optional<float> ListView::itemHeight() const { return m_itemHeight; }
void ListView::setItemHeight(std::optional<float> itemHeight) {
    // 0, negative, NaN or infinite: measured.
    if (itemHeight && !(*itemHeight > 0.0f && *itemHeight <= maxItemHeight)) itemHeight.reset();
    m_itemHeight = itemHeight;
}
float ListView::contentHeight() const { return m_contentHeight; }
std::pair<std::int64_t, std::int64_t> ListView::renderedRange() const { return {m_first, m_last}; }
std::optional<float> ListView::measuredHeight(std::int64_t index) const {
    if (m_itemHeight || index < 1 || static_cast<std::uint64_t>(index) > m_heights.size()) return std::nullopt;
    const float h = m_heights[static_cast<std::size_t>(index - 1)];
    return h >= 0.0f ? std::optional<float>{h} : std::nullopt;
}
bool ListView::followBottom() const { return m_followBottom; }
void ListView::setFollowBottom(bool followBottom) { m_followBottom = followBottom; }
int ListView::cacheSize() const { return m_cacheSize; }
void ListView::setCacheSize(int cacheSize) { m_cacheSize = std::max(0, cacheSize); }
std::int64_t ListView::firstVisibleIndex() const { return m_firstVisible; }

void ListView::positionViewAtIndex(std::int64_t index, std::optional<Position> mode) {
    dropScrollRequest(); // the last request wins
    m_position = PendingPosition{index, mode.value_or(Position::Beginning), 0};
    requestFrame();
}
void ListView::scrollRequested() { m_position.reset(); }

std::optional<UiState> ListView::saveUiState() const {
    std::optional<UiState> state = ScrollView::saveUiState();
    if (!state) return state;
    state->firstVisible = m_firstVisible;
    state->firstVisibleOffset = m_firstVisibleOffset;
    state->atEnd = m_followBottom && m_following;
    return state;
}

void ListView::restoreUiState(const UiState& state) {
    if (state.atEnd) return; // a followBottom list starts at the end
    // The scroll offset first (its first frame shows about the same place), then the item, which the heights measured
    // on the frames after put exactly where it was (the estimates of the first frame may place it elsewhere).
    ScrollView::restoreUiState(state);
    if (state.firstVisible > 0)
        m_position = PendingPosition{state.firstVisible, Position::Beginning, 0, state.firstVisibleOffset};
}
void ListView::scrollToBottom() { positionViewAtIndex(std::numeric_limits<std::int64_t>::max(), Position::End); }

void ListView::publishFirstVisible(std::int64_t index) {
    if (index == m_firstVisible) return;
    m_firstVisible = index;
    notify("firstVisibleIndex");
}

void ListView::rescaleHeights(double ratio) {
    for (float& h : m_heights)
        if (h >= 0.0f) h = static_cast<float>(static_cast<double>(h) * ratio); // unmeasured, noSpace: at any scale
    recount();
}

void ListView::recount() {
    m_measuredSum = 0.0;
    m_measured = 0;
    m_spaceless = 0;
    for (const float h : m_heights) {
        if (h >= 0.0f) {
            m_measuredSum += static_cast<double>(h);
            ++m_measured;
        } else if (h == noSpace) {
            ++m_spaceless;
        }
    }
    const float floor = m_steps.floor();
    m_steps = StepTree{};
    m_steps.setFloor(floor, {});
    m_steps.assign(m_heights);
}

void ListView::followRows(const ListModel& model) {
    const std::optional<std::span<const ListModel::Change>> changes = model.changesSince(m_modelRevision);
    if (!changes) return; // too long ago: the heights stay per index
    using Kind = ListModel::Change::Kind;
    // Only appends (a log) and changed rows (whose heights stay the best guess until they render again): the length
    // check in renderContent appends them, with no rebuild.
    std::size_t length = m_heights.size();
    const bool appendsOnly = std::ranges::all_of(*changes, [&](const ListModel::Change& c) {
        if (c.kind == Kind::Changed) return true;
        if (c.kind != Kind::Inserted || c.first != length) return false;
        length += c.count;
        return true;
    });
    if (appendsOnly) return;
    // Else on a copy, kept only when every change applies: notifications that don't match what was shown leave the
    // heights per index.
    std::vector<float> h = m_heights;
    const auto at = [&h](std::size_t i) { return h.begin() + static_cast<std::ptrdiff_t>(i); };
    bool reset = false; // everything is new: no height is known
    for (const ListModel::Change& c : *changes) {
        if (reset) break;
        const std::size_t size = h.size();
        switch (c.kind) {
        case Kind::Inserted:
            if (c.first > size) return; // notifications that don't match what was shown: per index
            h.insert(at(c.first), c.count, unmeasured);
            break;
        case Kind::Removed:
            if (c.first > size || c.count > size - c.first) return;
            h.erase(at(c.first), at(c.first + c.count));
            break;
        case Kind::Changed: break;
        case Kind::Moved:
            if (c.count > size || c.first > size - c.count || c.destination > size - c.count) return;
            if (c.destination < c.first)
                std::rotate(at(c.destination), at(c.first), at(c.first + c.count));
            else if (c.destination > c.first)
                std::rotate(at(c.first), at(c.first + c.count), at(c.destination + c.count));
            break;
        case Kind::Remapped: {
            if (!c.previous) { // an older sort: its mapping isn't kept
                reset = true;
                break;
            }
            const std::vector<std::optional<std::size_t>>& previous = *c.previous;
            std::vector<float> next(previous.size(), unmeasured);
            std::vector<bool> taken(size, false);
            for (std::size_t r = 0; r < previous.size(); ++r) {
                const std::optional<std::size_t> p = previous[r];
                if (p && *p < size && !taken[*p]) {
                    taken[*p] = true;
                    next[r] = h[*p];
                }
            }
            h = std::move(next);
            break;
        }
        case Kind::Reset: reset = true; break;
        }
    }
    if (reset) h.assign(model.count(), unmeasured);
    m_heights = std::move(h);
    recount();
}

void ListView::followPins(const ListModel& model) {
    if (m_pinned.empty()) return;
    const std::optional<std::span<const ListModel::Change>> changes = model.changesSince(m_modelRevision);
    if (!changes) return; // too long ago: each stays at its index
    using Kind = ListModel::Change::Kind;
    // On a copy, as the heights: notifications that don't match the model's length leave the pins where they are.
    std::vector<Pin> pins = m_pinned;
    std::size_t size = m_modelLength;
    // Moves each pin to `to(index)`; one without a new index is dropped.
    const auto shift = [&](auto&& to) {
        std::erase_if(pins, [&](Pin& p) {
            const std::optional<std::size_t> i = to(p.index);
            if (i) p.index = *i;
            return !i;
        });
    };
    for (const ListModel::Change& c : *changes) {
        switch (c.kind) {
        case Kind::Inserted:
            if (c.first > size) return;
            shift([&](std::size_t i) -> std::optional<std::size_t> { return i < c.first ? i : i + c.count; });
            size += c.count;
            break;
        case Kind::Removed:
            if (c.first > size || c.count > size - c.first) return;
            shift([&](std::size_t i) -> std::optional<std::size_t> {
                if (i < c.first) return i;
                if (i < c.first + c.count) return std::nullopt;
                return i - c.count;
            });
            size -= c.count;
            break;
        case Kind::Changed: break;
        case Kind::Moved:
            if (c.count > size || c.first > size - c.count || c.destination > size - c.count) return;
            shift([&](std::size_t i) -> std::optional<std::size_t> {
                if (i >= c.first && i < c.first + c.count) return c.destination + (i - c.first);
                if (c.destination < c.first && i >= c.destination && i < c.first) return i + c.count;
                if (c.destination > c.first && i >= c.first + c.count && i < c.destination + c.count)
                    return i - c.count;
                return i;
            });
            break;
        case Kind::Remapped:
            if (!c.previous) { // an older sort: its mapping isn't kept
                m_pinned.clear();
                return;
            }
            shift([&](std::size_t i) -> std::optional<std::size_t> {
                const auto it = std::ranges::find(*c.previous, std::optional<std::size_t>{i});
                if (it == c.previous->end()) return std::nullopt;
                return static_cast<std::size_t>(it - c.previous->begin());
            });
            size = c.previous->size();
            break;
        case Kind::Reset: m_pinned.clear(); return; // every row is new
        }
    }
    m_pinned = std::move(pins);
}

bool ListView::setHeight(std::size_t i, float h) {
    float& slot = m_heights[i];
    const float old = slot;
    // ImGui puts items on whole pixels, so an item measures a fraction of a pixel differently at another y. Kept
    // as it was, the average doesn't drift with the scroll (times every unmeasured item above, a visible jump).
    if (old >= 0.0f && h >= 0.0f && std::abs(old - h) <= 0.5f) return false;
    if (old >= 0.0f) {
        m_measuredSum -= static_cast<double>(old);
        --m_measured;
    } else if (old == noSpace) {
        --m_spaceless;
    }
    slot = h;
    m_steps.update(i, old, h);
    if (h >= 0.0f) {
        m_measuredSum += static_cast<double>(h);
        ++m_measured;
    } else if (h == noSpace) {
        ++m_spaceless;
    }
    if (old < 0.0f && h < 0.0f) return old != h;
    return true;
}

float ListView::step(std::size_t i, float gap, float estimate) const {
    const float h = m_heights[i];
    if (h >= 0.0f) return std::max(h, m_steps.floor()) + gap;
    return h == noSpace ? 0.0f : estimate + gap;
}

float ListView::top(std::size_t i, float gap, float estimate) const { return m_steps.top(i, gap, estimate); }

std::optional<std::size_t> ListView::longSpacelessRun(std::size_t i, std::size_t to) const {
    if (i >= to || m_heights[i] != noSpace) return std::nullopt;
    const std::size_t e = std::min(to, m_steps.nextSpaced(i));
    if (e - i <= longRunLength) return std::nullopt;
    return e;
}

std::size_t ListView::spanEnd(std::size_t i, std::size_t to) const {
    // Over the items that take space one by one, over a run of noSpace ones at once (the tree finds its end): the
    // work is the items in range that take space, not the ones that don't.
    std::size_t k = i;
    while (k < to) {
        if (m_heights[k] != noSpace) {
            ++k;
            continue;
        }
        const std::size_t e = std::min(to, m_steps.nextSpaced(k));
        if (e - k > longRunLength) return k;
        k = e;
    }
    return to;
}

std::pair<std::size_t, std::size_t> ListView::spacelessWindowOf(std::size_t s, std::size_t e) const {
    const std::size_t from = s + m_spacelessOffset % (e - s);
    return {from, std::min(e, from + spacelessProbe)};
}

// ------------------------------------------------------------ ListView::StepTree

namespace {

constexpr std::size_t lowbit(std::size_t j) { return j & (~j + 1); }

} // namespace

ListView::StepTree::Node ListView::StepTree::entry(float h) const {
    if (h >= 0.0f) return {static_cast<double>(std::max(h, m_floor)), 1, 1};
    return h == noSpace ? Node{} : Node{0.0, 0, 1};
}

void ListView::StepTree::setFloor(float floor, const std::vector<float>& heights) {
    if (floor == m_floor) return;
    m_floor = floor;
    m_nodes.clear();
    assign(heights);
}

double ListView::StepTree::value(const Node& sum, float gap, float estimate) {
    return sum.heights + static_cast<double>(sum.spaced - sum.measured) * static_cast<double>(estimate) +
           static_cast<double>(sum.spaced) * static_cast<double>(gap);
}

std::size_t ListView::StepTree::size() const { return m_nodes.empty() ? 0 : m_nodes.size() - 1; }

void ListView::StepTree::assign(const std::vector<float>& heights) {
    const std::size_t old = size();
    const std::size_t n = heights.size();
    if (n < old) {
        truncate(n);
        return;
    }
    m_nodes.resize(n + 1);
    if (n - old > old) {
        // Mostly new: build it whole. Each node adds itself to its parent, which covers it.
        std::ranges::fill(m_nodes, Node{});
        for (std::size_t j = 1; j <= n; ++j) {
            const Node e = entry(heights[j - 1]);
            m_nodes[j].heights += e.heights;
            m_nodes[j].measured += e.measured;
            m_nodes[j].spaced += e.spaced;
            if (const std::size_t parent = j + lowbit(j); parent <= n) {
                m_nodes[parent].heights += m_nodes[j].heights;
                m_nodes[parent].measured += m_nodes[j].measured;
                m_nodes[parent].spaced += m_nodes[j].spaced;
            }
        }
        return;
    }
    // A few appended: a new node j covers (j - lowbit(j), j], its own entry and the nodes that cover the rest, all
    // before it, so already there.
    for (std::size_t j = old + 1; j <= n; ++j) {
        Node node = entry(heights[j - 1]);
        for (std::size_t k = j - 1; k > j - lowbit(j); k -= lowbit(k)) {
            node.heights += m_nodes[k].heights;
            node.measured += m_nodes[k].measured;
            node.spaced += m_nodes[k].spaced;
        }
        m_nodes[j] = node;
    }
}

// A node only covers indices before it, so the first n nodes are the tree of the first n indices.
void ListView::StepTree::truncate(std::size_t n) {
    if (n < size()) m_nodes.resize(n + 1);
}

void ListView::StepTree::update(std::size_t i, float old, float h) {
    const Node from = entry(old), to = entry(h);
    const double heights = to.heights - from.heights;
    const std::uint32_t measured = to.measured - from.measured, spaced = to.spaced - from.spaced; // may wrap
    if (heights == 0.0 && measured == 0 && spaced == 0) return;
    for (std::size_t j = i + 1; j < m_nodes.size(); j += lowbit(j)) {
        m_nodes[j].heights += heights;
        m_nodes[j].measured += measured;
        m_nodes[j].spaced += spaced;
    }
}

ListView::StepTree::Node ListView::StepTree::prefix(std::size_t i) const {
    Node sum;
    for (std::size_t j = std::min(i, size()); j > 0; j -= lowbit(j)) {
        sum.heights += m_nodes[j].heights;
        sum.measured += m_nodes[j].measured;
        sum.spaced += m_nodes[j].spaced;
    }
    return sum;
}

template <class Fits>
std::size_t ListView::StepTree::descend(Fits fits) const {
    // From the top bit down: a node is taken when the prefix that ends with it still fits, so the prefixes taken
    // grow, and end at the largest one that fits (the predicate holds up to some i and not after).
    const std::size_t n = size();
    std::size_t pos = 0;
    Node acc;
    for (std::size_t bit = std::bit_floor(std::max<std::size_t>(n, 1)); bit > 0; bit >>= 1) {
        const std::size_t next = pos + bit;
        if (next > n) continue;
        const Node sum{acc.heights + m_nodes[next].heights, acc.measured + m_nodes[next].measured,
                       acc.spaced + m_nodes[next].spaced};
        if (!fits(sum)) continue;
        pos = next;
        acc = sum;
    }
    return pos;
}

float ListView::StepTree::top(std::size_t i, float gap, float estimate) const {
    return static_cast<float>(value(prefix(i), gap, estimate));
}

std::size_t ListView::StepTree::lastStartingBy(float y, float gap, float estimate) const {
    const double limit = static_cast<double>(y);
    return descend([&](const Node& sum) { return value(sum, gap, estimate) <= limit; });
}

std::size_t ListView::StepTree::nextSpaced(std::size_t i) const {
    // The indices [i, p) take no space while the count of those that do stays at the count before i.
    const std::uint32_t before = prefix(i).spaced;
    return descend([&](const Node& sum) { return sum.spaced <= before; });
}

std::optional<std::size_t> ListView::StepTree::previousSpaced(std::size_t i) const {
    const std::uint32_t before = prefix(i).spaced;
    if (before == 0) return std::nullopt;
    // The last prefix with one spaced index fewer ends right before that index.
    return descend([&](const Node& sum) { return sum.spaced < before; });
}

float ListView::estimate(const Frame& frame) const {
    if (m_measured > 0) return static_cast<float>(m_measuredSum / static_cast<double>(m_measured));
    return frame.dp(defaultItemHeight);
}

float ListView::positionScroll(std::size_t i, Position mode, float scrollY, float viewHeight, float gap,
                               float estimate, std::optional<float> fixed) const {
    float t = 0.0f, h = 0.0f;
    if (fixed) {
        t = static_cast<float>(i) * std::max(1.0f, *fixed + gap); // fixedStep in renderContent()
        h = *fixed;
    } else {
        t = top(i, gap, estimate);
        const float measured = m_heights[i];
        h = measured >= 0.0f ? measured : (measured == noSpace ? 0.0f : estimate);
    }
    return placeScroll(t, h, mode, scrollY, viewHeight);
}

float ListView::placeScroll(float t, float h, Position mode, float scrollY, float viewHeight) {
    switch (mode) {
    case Position::Beginning: return t;
    case Position::Center: return t + (h - viewHeight) * 0.5f;
    case Position::End: return t + h - viewHeight;
    case Position::Contain: break;
    }
    // The least scroll that shows it: its bottom first, then its top, which wins for an item taller than the view.
    return std::min(std::max(scrollY, t + h - viewHeight), t);
}

void ListView::followEnd(Frame& frame, float maxScroll, float scrollY) {
    // The same target as last frame, which left the scroll where it was: ImGui's range ends short of it (content that
    // ends above the last item's bottom), and asking again would never settle.
    const bool stuck = std::abs(maxScroll - m_followTarget) <= 0.5f && std::abs(scrollY - m_followScroll) <= 0.5f;
    if (!stuck) {
        ImGui::SetScrollY(maxScroll);
        frame.requestFrame();
    }
    m_followTarget = maxScroll;
    m_followScroll = scrollY;
}

void ListView::renderOwnChildren(Frame& frame) {
    // The scroll state at the start, as renderContent reads it (see there).
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float scrollY = ImGui::GetScrollY();
    const float visibleHeight = std::max(0.0f, ImGui::GetContentRegionAvail().y);
    const bool restoring = restoringScroll();
    const int frameNo = ImGui::GetFrameCount();
    const bool steer = !restoring && frameNo != m_steerFrame;
    if (steer) m_steerFrame = frameNo;
    bool following = false;
    if (m_followBottom && steer) {
        following =
            scrollY >= ImGui::GetScrollMaxY() - 1.0f || (m_following && std::abs(visibleHeight - m_viewHeight) > 0.5f);
    }
    const float prevTotal = m_contentHeight;

    ScrollView::renderContent(frame);

    // The content's bottom as ImGui records it (CursorMaxPos: the cursor after the last item, less the item spacing).
    const float itemSpacing = ImGui::GetStyle().ItemSpacing.y;
    const float total = std::max(0.0f, ImGui::GetCursorScreenPos().y - itemSpacing - origin.y);
    m_contentHeight = total;
    m_first = 0;
    m_last = -1;
    const float maxScroll = std::max(0.0f, std::trunc(total) - visibleHeight);
    bool positioned = false;
    if (m_position && steer) {
        // Where each visible visual child was placed: its size in the layout cache (the average of the known ones for a
        // child never rendered), stacked as imlui::renderStack stacks them, ImGui's whole-pixel line advance
        // included. Only on the frames a position is pending.
        std::vector<float> heights;
        float known = 0.0f;
        int knownCount = 0;
        frame.forEachChild([&](Frame::Child& child) {
            if (!child.isVisual()) return;
            const std::optional<ImVec2> size = layout::lastSize(child.id());
            heights.push_back(size ? size->y : -1.0f);
            if (size) {
                known += size->y;
                ++knownCount;
            }
        });
        if (heights.empty()) {
            m_position.reset();
            m_ownPlaced.reset();
        } else {
            const float average = knownCount > 0 ? known / static_cast<float>(knownCount) : 0.0f;
            const float extra = spacing() ? frame.dp(static_cast<float>(*spacing())) - itemSpacing : 0.0f;
            const auto index = static_cast<std::size_t>(
                std::clamp<std::int64_t>(m_position->index, 1, static_cast<std::int64_t>(heights.size())));
            float y = origin.y, t = 0.0f, h = 0.0f;
            for (std::size_t k = 0; k < index; ++k) {
                if (k > 0) y += extra;
                h = heights[k] >= 0.0f ? heights[k] : average;
                t = y - origin.y;
                y = std::trunc(y + h + itemSpacing);
            }
            const float target =
                std::clamp(std::round(placeScroll(t, h, m_position->mode, scrollY, visibleHeight)), 0.0f, maxScroll);
            const bool same =
                m_ownPlaced && std::abs(m_ownPlaced->first - t) <= 0.5f && std::abs(m_ownPlaced->second - h) <= 0.5f;
            const bool landed = same && std::abs(total - prevTotal) <= 0.5f &&
                                std::abs(scrollY - std::min(target, ImGui::GetScrollMaxY())) <= 1.0f;
            m_ownPlaced = std::pair{t, h};
            if (landed || m_position->frames >= maxPositionFrames) {
                m_position.reset();
                m_ownPlaced.reset();
            } else {
                ++m_position->frames;
                ImGui::SetScrollY(target);
                frame.requestFrame();
                positioned = true;
            }
        }
    }
    if (!positioned && following && std::abs(maxScroll - scrollY) > 0.5f)
        followEnd(frame, maxScroll, scrollY);
    else if (!positioned)
        m_followTarget = -1.0f;
    if (m_followBottom && steer) {
        m_following = following;
        m_viewHeight = visibleHeight;
    }
    if (steer) publishFirstVisible(0);
}

// ------------------------------------------------------------ renderContent and its steps

struct ListView::Metrics {
    std::size_t n = 0;          ///< the model's length, at most maxItems
    float gap = 0.0f;           ///< the gap between items (pixels)
    std::optional<float> fixed; ///< `itemHeight` in pixels
    /// The distance from one fixed-height item's top to the next one's. At least a pixel: a negative `spacing` as large
    /// as the height would put every item at one place, so no number of them would fill the view (and the index in
    /// view, the scroll divided by it, would divide by zero).
    float fixedStep = 0.0f;
    /// The estimate, floored like a measured height (see the step tree's floor). Set once the heights are synced.
    float est = 0.0f;
};

struct ListView::View {
    ImVec2 origin;              ///< the content's top left (screen)
    float viewTop = 0.0f;       ///< the view's top in content coordinates (0: the top of the first item)
    float viewHeight = 0.0f;    ///< the window's height
    float margin = 0.0f;        ///< rendered above and below the view
    float limit = 0.0f;         ///< screen y where rendering stops
    float scrollY = 0.0f;       ///< the scroll at the start of the render
    float visibleHeight = 0.0f; ///< the content's visible height
    float prevTotal = 0.0f;     ///< the content's height the last render left
    bool restoring = false;     ///< ScrollView puts its scroll back on this frame
    bool steer = false;         ///< this render steers the scroll (followBottom, positions)
    bool following = false;     ///< followBottom follows the end on this render
};

struct ListView::Span {
    std::size_t first = 0, anchor = 0, end = 0; ///< rendered: [first, end); anchor: the first item in view
    float anchorTop = 0.0f;                     ///< the anchor's top (content y) when the render began
    bool changed = false;                       ///< a measured height changed
    /// The parts of [first, end) not rendered: a long run of noSpace items but for its probe (spacelessProbe).
    std::vector<std::pair<std::size_t, std::size_t>> skipped;

    [[nodiscard]] bool rendered(std::size_t i) const {
        return i >= first && i < end &&
               std::ranges::none_of(skipped, [i](const auto& s) { return i >= s.first && i < s.second; });
    }
};

class ListView::ItemRenderer {
public:
    /// Reads the stack's `align` (as Frame::renderStack does) and the layout box's width.
    ItemRenderer(Frame& frame, const View& view, float gap);

    /// Renders `child` at screen y `y`, placed across like a stack places it; whether it rendered.
    bool renderAt(Frame::Child& child, float y);
    /// Renders the delegate at the top of the stack (an element, or false) at screen y `y`. Returns its height, or
    /// noSpace when it took none. An inline delegate's children (a Repeater's, an If's) stack with the gap between
    /// them, and together they are the item: spliced like the renderer splices an inline child.
    float renderItem(float y);
    /// A delegate's element identity (Renderer::elementId, which gives an inline one that splices its children, an
    /// If, its instance), 0 for a delegate that returned nil.
    [[nodiscard]] std::uint64_t delegateId(int idx) const;
    /// renderItem() for index `i`, remembering it when it holds what must keep rendering out of view (the culling
    /// rules: the active item, the nav focus, an open popup, a non-visual element). On a whole pixel: ImGui truncates
    /// the cursor after each item, so an item's measured height (its group's bottom) depended on the fraction of the y
    /// it was placed at, which follows the estimate; the estimate moved with the heights measured, and the two could
    /// keep each other changing for frames (a list that follows its bottom lost it). Whole pixels measure the same.
    float renderIndex(std::size_t i, float y);
    /// Pushes the delegates of [from, to) (`__range`). A delegate's handler that shrank the model while this render
    /// runs (model:clear()) makes `__range` return fewer delegates than asked for: the model ends there, `to` is cut
    /// and the render stops (shrank(); the next one counts it again). False, with nothing pushed, when it failed.
    bool pushSpan(std::size_t from, std::size_t& to);

    [[nodiscard]] bool shrank() const { return m_shrank; }
    /// The items renderIndex() found held.
    [[nodiscard]] std::vector<Pin>& pinned() { return m_pinned; }
    [[nodiscard]] const luaui::Node& node() const { return m_node; }
    [[nodiscard]] lua::State* state() const { return m_state; }

private:
    Frame& m_frame;
    const luaui::Node& m_node;
    lua::State* m_state;
    const View& m_view;
    float m_gap;
    float m_align;
    float m_boxWidth;
    std::vector<Pin> m_pinned;
    bool m_shrank = false;
};

ListView::ItemRenderer::ItemRenderer(Frame& frame, const View& view, float gap)
    : m_frame{frame}, m_node{frame.node()}, m_state{m_node.state()}, m_view{view}, m_gap{gap},
      // Horizontal placement: the stack's `align`, read and applied as Frame::renderStack does it.
      m_align{alignFactor(stackAlign(frame.node()))}, m_boxWidth{layout::availableWidth()} {}

bool ListView::ItemRenderer::renderAt(Frame::Child& child, float y) {
    float x = m_view.origin.x;
    float inset = 0.0f;
    if (m_align > 0.0f) {
        // `width` read once: child.fillsWidth() would read it again (an item's ref has no memo to keep it).
        const float width = sizeProp(child.node(), "width");
        const luaui::Node& node = child.node();
        if (width != 0.0f ? width < 0.0f : m_frame.renderer().fillsWidth(node.state(), node.index())) {
            inset =
                std::max(0.0f, (m_boxWidth - resolveSize(width != 0.0f ? width : -1.0f, m_boxWidth, 0.0f)) * m_align);
            x += inset;
        } else {
            x += std::max(0.0f, (m_boxWidth - child.expectedWidth(m_boxWidth)) * m_align);
        }
    }
    ImGui::SetCursorScreenPos({x, y});
    bool rendered = false;
    if (inset > 0.0f) {
        const layout::BoxScope box{layout::insetBox(-inset)};
        rendered = child.render();
    } else {
        rendered = child.render();
    }
    if (!rendered) ImGui::Dummy({0.0f, 0.0f}); // the cursor moved: ImGui wants an item after it
    return rendered;
}

float ListView::ItemRenderer::renderItem(float y) {
    lua::State* state = m_state;
    const int item = lua::gettop(state);
    if (!lua::istable(state, item)) return noSpace;
    float bottom = y;
    bool spaced = false;
    const auto one = [&](Frame::Child& child) {
        if (!child.isVisual()) {
            child.render();
            return;
        }
        if (renderAt(child, spaced ? bottom + m_gap : y)) {
            bottom = ImGui::GetItemRectMax().y;
            spaced = true;
        }
    };
    lua::getfield(state, item, "__type");
    const bool element = lua::isstring(state, -1);
    lua::pop(state);
    const luaui::Node itemNode{state, item};
    if (!element || !shown(itemNode)) return noSpace;
    lua::rawgetfield(state, item, "__inline"); // raw, like the renderer: only the table's own marker counts
    const bool isInline = lua::toboolean(state, -1);
    lua::pop(state);
    if (isInline) {
        m_frame.forEachChild(itemNode, one);
    } else {
        Frame::Child child{m_frame, itemNode};
        one(child);
    }
    return spaced ? std::min(std::max(0.0f, bottom - y), maxItemHeight) : noSpace;
}

std::uint64_t ListView::ItemRenderer::delegateId(int idx) const {
    return lua::istable(m_state, idx) ? m_frame.renderer().elementId(luaui::Node{m_state, idx}) : 0;
}

float ListView::ItemRenderer::renderIndex(std::size_t i, float y) {
    const int item = lua::gettop(m_state);
    const cull::Watch before = cull::watch();
    const float h = renderItem(std::floor(y));
    if (cull::held(before) && m_pinned.size() < maxPinned) m_pinned.push_back({i, delegateId(item)});
    return h;
}

bool ListView::ItemRenderer::pushSpan(std::size_t from, std::size_t& to) {
    if (!delegates::pushRange(m_node, from + 1, to)) return false;
    const auto got = static_cast<std::size_t>(std::max<lua::Integer>(0, lua::rawlen(m_state, -1)));
    if (got < to - from) {
        to = from + got;
        m_shrank = true;
    }
    return true;
}

float ListView::stepOf(std::size_t i, const Metrics& m) const { return m.fixed ? m.fixedStep : step(i, m.gap, m.est); }

void ListView::syncModel(Frame& frame, const ListModel* model, const Metrics& m) {
    // The heights are pixels: at another DPI scale (a zoom, another monitor) they are scaled with it, until the items
    // are measured again.
    const float scale = frame.dp(1.0f);
    if (m_scale > 0.0f && scale != m_scale && m_measured > 0) {
        rescaleHeights(static_cast<double>(scale) / static_cast<double>(m_scale));
        frame.requestFrame();
    }
    m_scale = scale;
    // A C++ list model: the heights follow its rows as they move (inserted above the view, sorted).
    if (model) {
        if (model->objectId() != m_modelId) {
            (void)model->changesSince(model->revision()); // starts its change log
        } else if (model->revision() != m_modelRevision) {
            followPins(*model);
            if (!m.fixed) followRows(*model);
        }
        m_modelId = model->objectId();
        m_modelRevision = model->revision();
        m_modelLength = model->count();
    } else {
        m_modelId = 0;
    }
    // A negative gap as large as an item's height would put items at one place (or move up), so that no number of them
    // fills the view: each step is at least a pixel, as with `itemHeight`.
    if (!m.fixed) m_steps.setFloor(m.gap < 0.0f ? 1.0f - m.gap : 0.0f, m_heights);
    if (!m.fixed && m_heights.size() != m.n) {
        // The model changed length (an insertion, a removal, a reset): keep the heights of the indices that are still
        // there. The tree drops the ones past the end as they are, or appends the new ones.
        for (std::size_t i = m.n; i < m_heights.size(); ++i) {
            const float h = m_heights[i];
            if (h >= 0.0f) {
                m_measuredSum -= static_cast<double>(h);
                --m_measured;
            } else if (h == noSpace) {
                --m_spaceless;
            }
        }
        m_heights.resize(m.n, unmeasured);
        m_steps.assign(m_heights);
    }
}

ListView::View ListView::measureView(const Frame& frame) {
    View v;
    // The view in content coordinates (0: the top of the first item).
    v.origin = ImGui::GetCursorScreenPos();
    v.viewTop = ImGui::GetWindowPos().y - v.origin.y;
    v.viewHeight = ImGui::GetWindowSize().y;
    v.margin = std::max(v.viewHeight * 0.5f, frame.dp(defaultItemHeight));
    v.limit = v.origin.y + v.viewTop + v.viewHeight + v.margin;
    v.scrollY = ImGui::GetScrollY();
    // The content's visible height (without the padding and a horizontal scrollbar): the scroll range is the content's
    // height minus this.
    v.visibleHeight = std::max(0.0f, ImGui::GetContentRegionAvail().y);
    v.restoring = restoringScroll();
    // followBottom and positions steer the scroll on the first render of a frame (the same list shown twice in a frame
    // has two windows), and not while ScrollView puts its scroll back.
    const int frameNo = ImGui::GetFrameCount();
    v.steer = !v.restoring && frameNo != m_steerFrame;
    if (v.steer) m_steerFrame = frameNo;
    // Following: at the end now (ImGui's range is last frame's content, which the scroll was clamped to), or following
    // last frame and the view changed height (a smaller view leaves the scroll where it was, above the end).
    if (m_followBottom && v.steer) {
        v.following = v.scrollY >= ImGui::GetScrollMaxY() - 1.0f ||
                      (m_following && std::abs(v.visibleHeight - m_viewHeight) > 0.5f);
    }
    v.prevTotal = m_contentHeight;
    return v;
}

void ListView::anchorSpan(const Metrics& m, const View& view, Span& span) const {
    // The first item in view, and the margin above it. Measured: the last index that starts by the view's top,
    // found in the step tree in O(log n) (its steps are >= 0: a negative gap is floored, see syncModel).
    if (m.fixed) {
        span.anchor = std::min(m.n - 1, static_cast<std::size_t>(std::max(0.0f, view.viewTop) / m.fixedStep));
        span.anchorTop = static_cast<float>(span.anchor) * m.fixedStep;
    } else {
        span.anchor = std::min(m.n - 1, m_steps.lastStartingBy(view.viewTop, m.gap, m.est));
        span.anchorTop = top(span.anchor, m.gap, m.est);
    }
    // The margin, and more while a nav move scores items (cull::outOfReach widens the view then): the item it
    // lands on must be submitted. Not the whole model while a focus request is looked for (cull::outOfView's
    // exemption): an item out of range has to be brought into view to be focused. A run of items that take no space
    // adds nothing to it: stepped over at once.
    span.first = span.anchor;
    for (float above = 0.0f; span.first > 0;) {
        const float bottom = view.origin.y + span.anchorTop - above;
        if (above >= view.margin && cull::outOfReach(bottom - stepOf(span.first - 1, m), bottom)) break;
        if (!m.fixed && m_heights[span.first - 1] == noSpace) {
            const std::optional<std::size_t> spaced = m_steps.previousSpaced(span.first);
            span.first = spaced ? *spaced + 1 : 0;
            continue;
        }
        above += stepOf(--span.first, m);
    }
}

void ListView::renderAbove(ItemRenderer& items, const Metrics& m, const View& view, Span& span) {
    // Above the anchor: placed by the heights known so far (out of view, so a wrong estimate isn't seen), and
    // measured. In spans without long noSpace runs, and of each such run its window.
    if (span.first >= span.anchor) return;
    lua::State* state = items.state();
    const std::size_t anchor = span.anchor;
    float y = m.fixed ? span.anchorTop - static_cast<float>(anchor - span.first) * m.fixedStep
                      : span.anchorTop - (top(anchor, m.gap, m.est) - top(span.first, m.gap, m.est));
    for (std::size_t i = span.first; i < anchor;) {
        std::size_t from = i, to = anchor, next = anchor;
        if (const std::optional<std::size_t> run = m.fixed ? std::nullopt : longSpacelessRun(i, anchor)) {
            std::tie(from, to) = spacelessWindowOf(i, *run); // the run's others take no space: y stays
            next = *run;
            span.skipped.insert(span.skipped.end(), {{i, from}, {to, next}});
        } else if (!m.fixed) {
            to = next = spanEnd(i, anchor);
        }
        if (!items.pushSpan(from, to)) break;
        const int list = lua::gettop(state);
        for (std::size_t k = from; k < to; ++k) {
            const float before = stepOf(k, m);
            lua::rawgeti(state, list, static_cast<lua::Integer>(k - from + 1));
            const float h = items.renderIndex(k, view.origin.y + y);
            lua::settop(state, list);
            if (!m.fixed) span.changed = setHeight(k, h) || span.changed;
            y += before;
        }
        lua::settop(state, list - 1);
        if (items.shrank()) break;
        i = next;
    }
}

void ListView::renderFromAnchor(ItemRenderer& items, const Metrics& m, const View& view, Span& span) {
    // From the anchor down: one after the other, at the heights they render at, until past the view and the
    // margin. The delegates are asked for in chunks of the estimated number still needed.
    lua::State* state = items.state();
    const std::size_t n = m.n;
    float y = view.origin.y + span.anchorTop;
    std::size_t& end = span.end;
    end = span.anchor;
    const auto more = [&] { return y < view.limit || !cull::outOfReach(y, y + 1.0f); };
    while (end < n && !items.shrank() && more()) {
        if (const std::optional<std::size_t> run = m.fixed ? std::nullopt : longSpacelessRun(end, n)) {
            // A long run of items that took no space: its window, and on after the run (or where the window's
            // items, taking space now, filled the view).
            auto [from, to] = spacelessWindowOf(end, *run);
            span.skipped.insert(span.skipped.end(), {{end, from}, {to, *run}});
            if (!items.pushSpan(from, to)) break;
            const int list = lua::gettop(state);
            std::size_t k = from;
            for (; k < to && more(); ++k) {
                lua::rawgeti(state, list, static_cast<lua::Integer>(k - from + 1));
                const float h = items.renderIndex(k, y);
                lua::settop(state, list);
                span.changed = setHeight(k, h) || span.changed;
                y += step(k, m.gap, m.est);
            }
            lua::settop(state, list - 1);
            end = k < to || items.shrank() ? k : *run;
            continue;
        }
        const float perItem = m.fixed ? m.fixedStep : std::max(1.0f, m.est + m.gap);
        // Past `limit` only while a nav move widens the view (see more()): by a view's height, so a page more.
        // The distance is positive either way; a negative one cast to size_t is undefined (in practice a huge
        // count that wraps, and a chunk that never advances).
        const float reach = y < view.limit ? view.limit - y : std::max(1.0f, view.viewHeight);
        const std::size_t want = static_cast<std::size_t>(std::ceil(reach / perItem)) + 1;
        // Up to a long noSpace run, which the loop takes next (above).
        std::size_t chunkEnd = m.fixed ? std::min(n, end + want) : spanEnd(end, std::min(n, end + want));
        if (!items.pushSpan(end, chunkEnd)) break;
        const int list = lua::gettop(state);
        const std::size_t chunkFirst = end;
        for (; end < chunkEnd && more(); ++end) {
            lua::rawgeti(state, list, static_cast<lua::Integer>(end - chunkFirst + 1));
            const float h = items.renderIndex(end, y);
            lua::settop(state, list);
            if (m.fixed) {
                y += m.fixedStep;
            } else {
                span.changed = setHeight(end, h) || span.changed;
                y += step(end, m.gap, m.est);
            }
        }
        lua::settop(state, list - 1);
    }
}

void ListView::renderHeld(ItemRenderer& items, const Metrics& m, const View& view, Span& span, bool keyable) {
    // Items held last frame (see renderIndex) that are out of range now keep rendering, at their place, while the
    // delegate at their index is the one that held: rows inserted or removed above it move it to another index.
    // A C++ model's change log moved the pins along already (followRows). With a `key`, a plain Lua model's
    // delegate is kept by its key wherever its row went, and found again nearby. Without one, delegates are kept
    // by index, and those whose index now holds another item are built anew: the held one is gone, and the item
    // at its index (another row) isn't rendered for it.
    // (Popped only when pushed: with a C++ model nothing is, and a pop would take the element's own table.)
    lua::State* state = items.state();
    const std::size_t n = m.n;
    bool keyed = false;
    if (keyable) {
        keyed = items.node().pushRaw("key") == lua::Type::Function;
        lua::pop(state);
    }
    // Indices not rendered in range asked of `__range` on this frame: a keyed delegate is given once a render (the
    // next ask for its key would build another, for a repeated key), so none is asked twice.
    std::vector<std::size_t> asked;
    const auto unasked = [&](std::size_t i) {
        return i < n && !span.rendered(i) && std::ranges::find(asked, i) == asked.end();
    };
    // Renders the delegate at index `i` when it is the one with identity `id`; whether it did.
    const auto renderHeldAt = [&](std::size_t i, std::uint64_t id) {
        asked.push_back(i);
        std::size_t to = i + 1;
        if (!items.pushSpan(i, to)) return false;
        const int list = lua::gettop(state);
        bool rendered = false;
        if (to > i) {
            lua::rawgeti(state, list, 1);
            if (id == 0 || items.delegateId(list + 1) == id) {
                const float at = m.fixed ? static_cast<float>(i) * m.fixedStep : top(i, m.gap, m.est);
                const float h = items.renderIndex(i, view.origin.y + at);
                if (!m.fixed) span.changed = setHeight(i, h) || span.changed;
                rendered = true;
            }
        }
        lua::settop(state, list - 1);
        return rendered;
    };
    const std::vector<Pin>& pinned = items.pinned();
    for (const Pin& pin : m_pinned) {
        if (items.shrank()) break;
        const std::size_t i = pin.index;
        if (span.rendered(i)) continue; // in range
        if (unasked(i) && renderHeldAt(i, pin.id)) continue;
        // Moved (or gone). Rendered in range already, held still: pinned again there.
        if (!keyed || pin.id == 0 || std::ranges::any_of(pinned, [&](const Pin& p) { return p.id == pin.id; }))
            continue;
        for (std::size_t d = 1; d <= pinReach && !items.shrank(); ++d) {
            if (d <= i && unasked(i - d) && renderHeldAt(i - d, pin.id)) break;
            if (unasked(i + d) && renderHeldAt(i + d, pin.id)) break;
        }
    }
}

ListView::Span ListView::renderSpan(ItemRenderer& items, const Metrics& m, const View& view, bool keyable) {
    Span span;
    if (m.n == 0) return span;
    anchorSpan(m, view, span);
    renderAbove(items, m, view, span);
    renderFromAnchor(items, m, view, span);
    renderHeld(items, m, view, span, keyable);
    return span;
}

void ListView::settleScroll(Frame& frame, const Metrics& m, const View& view, const Span& span) {
    const std::size_t n = m.n;
    const float gap = m.gap;
    const std::optional<float> fixed = m.fixed;
    // The content's height by what is known now, and the scroll moved by as much as the anchor moved: items above it
    // that were measured at another height than assumed (or the estimate that changed) would otherwise shift what
    // is in view on the next frame.
    const float est2 = fixed ? *fixed : std::max(estimate(frame), m_steps.floor());
    float total = 0.0f;
    if (fixed) {
        if (n > 0) total = std::max(0.0f, static_cast<float>(n - 1) * m.fixedStep + *fixed); // the last item's bottom
    } else {
        total = top(n, gap, est2);                             // every step: heights, estimates and gaps
        if (total > 0.0f) total = std::max(0.0f, total - gap); // no gap after the last item
    }
    total = std::min(total, maxContentHeight);
    m_contentHeight = total;
    m_first = n > 0 && span.end > span.first ? static_cast<std::int64_t>(span.first) + 1 : 0;
    m_last = n > 0 && span.end > span.first ? static_cast<std::int64_t>(span.end) : -1;
    ImGui::SetCursorScreenPos({view.origin.x, view.origin.y + total});
    ImGui::Dummy({0.0f, 0.0f}); // the content's extent: the scroll range

    // A position asked for wins over following the end, and both over keeping the first item in view still.
    bool scrolled = false;
    // ImGui's scroll range next frame: the content's height (which it truncates to whole pixels) minus the view's.
    const float maxScroll = std::max(0.0f, std::trunc(total) - view.visibleHeight);
    if (m_position && view.steer) {
        if (n == 0) {
            m_position.reset();
        } else {
            const auto index =
                static_cast<std::size_t>(std::clamp<std::int64_t>(m_position->index, 1, static_cast<std::int64_t>(n)));
            const float target = std::clamp(std::round(positionScroll(index - 1, m_position->mode, view.scrollY,
                                                                      view.visibleHeight, gap, est2, fixed) +
                                                       m_position->offset),
                                            0.0f, maxScroll);
            // There: the scroll is at the target by the heights this frame rendered at, and none of them changed.
            const bool landed = !span.changed && std::abs(total - view.prevTotal) <= 0.5f &&
                                std::abs(view.scrollY - std::min(target, ImGui::GetScrollMaxY())) <= 1.0f;
            if (landed || m_position->frames >= maxPositionFrames) {
                m_position.reset();
            } else {
                ++m_position->frames;
                ImGui::SetScrollY(target);
                frame.requestFrame();
                scrolled = true;
            }
        }
    } else if (view.following && std::abs(maxScroll - view.scrollY) > 0.5f) {
        followEnd(frame, maxScroll, view.scrollY);
        scrolled = true;
    } else {
        m_followTarget = -1.0f;
    }
    if (m_followBottom && view.steer) {
        m_following = view.following;
        m_viewHeight = view.visibleHeight;
    }
    if (!fixed && n > 0 && !scrolled && !view.following) {
        const float moved = top(span.anchor, gap, est2) - span.anchorTop;
        if (std::abs(moved) > 0.5f && !view.restoring) ImGui::SetScrollY(view.scrollY + moved);
    }
    // New heights change the content's size, which ImGui's scroll range follows on the next frame: render it, unless
    // the heights keep changing (an animated item), like the layout cache's settle limit.
    m_unsettled = span.changed ? m_unsettled + 1 : 0;
    if (span.changed && m_unsettled <= layout::maxSettleFrames) frame.requestFrame();
    // The first item in view is the anchor, unless no more than half a pixel of it is (its gap, the scroll's
    // rounding): a list positioned at an item starts with that item.
    std::size_t firstVisible = span.anchor;
    if (n > 0 && span.anchor + 1 < n) {
        const float s = stepOf(span.anchor, m);
        if (span.anchorTop + (s > 0.0f ? s - gap : 0.0f) <= view.viewTop + 0.5f) ++firstVisible;
    }
    if (view.steer) {
        publishFirstVisible(n > 0 ? static_cast<std::int64_t>(firstVisible) + 1 : 0);
        const float firstTop = firstVisible == span.anchor ? span.anchorTop : span.anchorTop + stepOf(span.anchor, m);
        m_firstVisibleOffset = n > 0 ? std::max(0.0f, view.viewTop - firstTop) : 0.0f;
    }
}

void ListView::renderContent(Frame& frame) {
    const luaui::Node& node = frame.node();
    lua::State* state = node.state();
    const int stackTop = lua::gettop(state);
    lua::checkstack(state, 24);
    const std::optional<delegates::Counted> count = delegates::count(node, m_cacheSize);
    if (!count) {
        // No delegate: the ListView's own children, like a ScrollView.
        m_modelId = 0;
        renderOwnChildren(frame);
        return;
    }
    Metrics m;
    m.n = count->n;
    if (m.n > maxItems) {
        if (!m_tooMany)
            luaui::reportError("ListView: the model has more than " + std::to_string(maxItems) +
                               " items; only the first " + std::to_string(maxItems) + " are shown");
        m_tooMany = true;
        m.n = maxItems;
    }
    m.gap = ImGui::GetStyle().ItemSpacing.y;
    // A NaN, infinite or absurd one is none: with a position that isn't finite no item reaches the view's end, so every
    // delegate would render.
    if (spacing() && std::abs(*spacing()) * static_cast<double>(frame.dp(1.0f)) <= static_cast<double>(maxGap))
        m.gap = frame.dp(static_cast<float>(*spacing()));
    m.fixed = m_itemHeight ? std::optional<float>{frame.dp(*m_itemHeight)} : std::nullopt;
    m.fixedStep = m.fixed ? std::max(1.0f, *m.fixed + m.gap) : 0.0f;
    syncModel(frame, count->model, m);

    const View view = measureView(frame);
    ItemRenderer items{frame, view, m.gap};
    m.est = m.fixed ? *m.fixed : std::max(estimate(frame), m_steps.floor());
    const Span span = renderSpan(items, m, view, count->model == nullptr);
    lua::settop(state, stackTop);
    if (items.shrank()) frame.requestFrame(); // to count the model again, and show what it holds now
    m_pinned = std::move(items.pinned());
    // The next frame visits the long runs' next windows: an item in one that takes space now (a hidden item shown, a
    // nil delegate rebuilt for a changed row) shows within the run's length / spacelessProbe rendered frames.
    if (!span.skipped.empty()) m_spacelessOffset += spacelessProbe;

    settleScroll(frame, m, view, span);
}

} // namespace imlui
