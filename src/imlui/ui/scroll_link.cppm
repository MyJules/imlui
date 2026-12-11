// The scroll link: tells a bar whether the content below it is scrolled, so a TopAppBar takes its "scrolled" color
// while content scrolls under it (Material 3's on-scroll container) and its resting color at the top.
//
// A bar opens a link while it renders (openBar()). The link stays open while the bar's parent renders the rest of its
// children, and closes when the parent's render ends (a bar that is the root of a render: with its own render, as
// nothing follows it). The first scroll view that renders while it is open and scrolls vertically (a later sibling of
// the bar, or anywhere inside one: a ScrollView or ListView in the page a Loader shows; one whose content fits reports
// nothing, so it doesn't hide the page after it) claims it and reports every frame whether it is
// scrolled away from its top (report()); a view inside the claiming one, or after it, finds the link claimed and
// leaves it. A link nothing claimed on a frame reads "not scrolled".
//
// The bar renders before the content, so it reads what the view reported on the frame before; a change asks for the
// next frame, so the bar follows on frames rendered on demand. The renderer opens a Level around each element's render
// (the nesting the links close by). Main thread only, like rendering.
export module imlui.ui.scroll_link;

import std;

import imlui.runtime.frame_request;

export namespace imlui::scroll_link {

/// One element's render: bars opened by its children close when it ends. The Renderer makes one per element.
class Level {
public:
    Level();
    ~Level();
    Level(const Level&) = delete;
    Level& operator=(const Level&) = delete;
    Level(Level&&) = delete;
    Level& operator=(Level&&) = delete;
};

/// Opens a link for the bar rendering now: `scrolled` (the bar's own) receives whether the content below it is
/// scrolled, as the view that claims the link reports it (false when none does). A bar destroyed before its parent's
/// render ends must call dropBar().
void openBar(bool* scrolled);

/// The bar of `scrolled` is destroyed (a sibling's handler removed it, and it was collected while its parent renders):
/// its links stay open, for the view below it to claim, and report to nobody.
void dropBar(const bool* scrolled);

/// A scroll view rendering now reports whether it is scrolled away from its top: the innermost open link takes it
/// unless another view claimed it on this frame.
void report(bool scrolled);

/// Links open now (tests).
[[nodiscard]] std::size_t openLinks();
/// The links open now whose bar lives (tests).
[[nodiscard]] std::size_t openBars();

} // namespace imlui::scroll_link

module :private;

namespace imlui::scroll_link {

namespace {

struct Link {
    int level;      ///< the bar's Level: the link closes with its parent's
    bool* scrolled; ///< the bar's result; nullptr once it is destroyed
    bool claimed;   ///< a view reported to it on this frame
};

// Main thread only. Links stay open only while their parent renders, so this holds as many as bars are nested.
int depth = 0;
std::vector<Link> links;

} // namespace

Level::Level() { ++depth; }

Level::~Level() {
    // Close the links of this element's children (deeper than it): a link nothing claimed reads "not scrolled". The
    // outermost element (the root of a render) has no parent to close a link of its own (a TopAppBar rendered as the
    // root, or as one of the app's overlays): its links close with it, so none outlives the render, its bar or the
    // test that made it.
    while (!links.empty() && (links.back().level > depth || depth == 1)) {
        const Link link = links.back();
        links.pop_back();
        if (!link.claimed && link.scrolled && *link.scrolled) {
            *link.scrolled = false;
            requestFrame();
        }
    }
    --depth;
}

void openBar(bool* scrolled) {
    // Outside any element's render nothing would close the link: the bar reads "not scrolled".
    if (depth == 0) {
        *scrolled = false;
        return;
    }
    links.push_back({.level = depth, .scrolled = scrolled, .claimed = false});
}

void dropBar(const bool* scrolled) {
    for (Link& link : links)
        if (link.scrolled == scrolled) link.scrolled = nullptr;
}

void report(bool scrolled) {
    if (links.empty() || links.back().claimed) return;
    Link& link = links.back();
    link.claimed = true;
    if (link.scrolled && *link.scrolled != scrolled) {
        *link.scrolled = scrolled;
        requestFrame();
    }
}

std::size_t openLinks() { return links.size(); }

std::size_t openBars() {
    return static_cast<std::size_t>(std::ranges::count_if(links, [](const Link& link) { return link.scrolled; }));
}

} // namespace imlui::scroll_link
