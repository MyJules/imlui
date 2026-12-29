// ImageCache: images decoded from resources and the user's files once and kept as ImGui textures, keyed by their name.
export module imlui.image.image_cache;

import std;

import imgui;
import imlui.diag.cache_registry;
import imlui.image.decode;
import imlui.image.fill_mode;
import imlui.platform.file_address;
import imlui.resources;
import imlui.resources.mount;
import imlui.resources.name;
import imlui.runtime.background;
import imlui.runtime.clock;
import imlui.runtime.frame_request;
import imlui.runtime.main_thread;

export namespace imlui {

/// The size in pixels an image is shown at, for ImageCache::get(): a side of 0 follows from the other, and both 0 is
/// the image's own size. `fit`: inside that size (FillMode::Fit), where otherwise it covers it.
struct ShownSize {
    float width = 0.0f;
    float height = 0.0f;
    bool fit = false;
};

/// For an image filled into `size` (a side of 0: unset) as `fillMode` says. Tiles are drawn at the image's own size.
[[nodiscard]] ShownSize shownSize(ImVec2 size, FillMode fillMode);

/// How many times smaller (a power of 2) an image of `width` x `height` pixels may be kept and still have a pixel for
/// each it is shown at; more when a side would otherwise be longer than `maxSide` (0: no limit).
[[nodiscard]] int imageReduction(ShownSize shown, int width, int height, int maxSide);

/// Decodes images (PNG, JPEG) from Resources on first use and keeps each one as an ImGui texture, per resource
/// name. Textures go through ImGui's texture list (ImTextureData, registered as a user texture): the renderer
/// backend uploads a new one before the frame that first draws it and destroys it after it was released, so the
/// cache makes no graphics API calls and works in a headless ImGui context. The texture takes the decoder's pixel
/// buffer as it is (no copy, no zero-filled buffer of its own), and collect() frees that buffer once the backend has
/// uploaded it (its status is OK), so an image costs its pixels once, on the GPU. A backend that starts again mid-run
/// (the graphics device was lost) has nothing to create them again from: clear() before its first frame.
///
/// Decoding takes a frame's time and more for a large image (hundreds of ms for a photo), so with setAsync(true) it
/// runs on the background pool's decode lane (imlui.runtime.background, BackgroundLane::Decodes: its own workers, newest
/// request first): get() returns an image that is loading() at once, the texture is made and registered on the main
/// thread by a later get() or collect() once the pixels are there, and a frame is requested for it (imlui::post, then
/// requestFrame(): one post for all the decodes that finish before the main thread takes their results). A decode whose
/// image was dropped before it started (refresh(), clear(), the cache destroyed) skips its work. Without it (the
/// default) get() decodes before it returns.
///
/// The decoded images are kept within a byte budget (setBudget(), 4 bytes per pixel; failures and loading images count
/// as 0): after each frame, collect() evicts the images drawn least recently until the cache fits, never one drawn in
/// the current or the previous frame (draw lists may still refer to it), and the images not drawn for the idle time
/// (setIdleSeconds(); sweepIdle() for an app that renders no frames). An evicted image is decoded again by its next
/// get(). Failures (a missing file is cached so it is reported once) are kept up to maxFailures, then the ones asked
/// for least recently go the same way, so names made up at run time can't grow the cache without bound. An image that
/// failed though its file may be fine (there was no memory for it at that moment, or the read threw) is tried again by
/// a later get(), a few times, seconds apart (retryDelays).
///
/// Small images share textures: the atlas. On Direct3D 12 every texture is a resource of its own of at least 64 KiB
/// (a 48 x 48 icon's 9 KiB of pixels costs 64 KiB), so an app with hundreds of icons pays several times their pixels.
/// An image smaller than atlasMaxSide on both sides goes into an atlas page instead (atlasPageSize x atlasPageSize
/// RGBA, 1 MiB: at most 2 MiB, so Vulkan's allocator packs pages into its shared blocks too), with a gutter of
/// atlasGutter pixels around it that repeats its edge pixels (linear filtering at a scaled size reads no neighbour);
/// Image::uvMin() and uvMax() say where in the page it is. A larger image keeps a texture of its own: from 128 x 128
/// one costs no more than its pixels. Pages are made when needed, and a page that no longer holds an image is
/// released (through the backend, as an image's texture). The atlas starts only once atlasThreshold small images are
/// loaded at the same time (below that, a page costs more than their textures do); from then on new small images go
/// into it for as long as a page holds one, so the count dropping below the threshold for a while changes nothing.
/// Images that already have a texture of their own keep it until they are evicted or dropped (their pixels are gone
/// from the CPU by then, so moving them would mean decoding them again). Pages are compacted (compactAtlas()): once
/// images went and the atlas has been quiet for atlasQuietSeconds (no image went into a page or left one), the images
/// of the page with the fewest are moved into the room of the others when they all fit there, atlasMovesPerFrame a
/// frame, each decoded again from its file (on the background pool with setAsync(true)), and that page goes. setAtlas(false) (ApplicationWindow's
/// `imageAtlas = false`) turns it off: new images get textures of their own, and the pages go as their images do.
///
/// A page keeps no CPU copy of its pixels: a buffer of the page's size is made when an image is put into it (the
/// backend reads the rects it updates from it, by the page's width), filled with that image and its gutter, and freed
/// by collect() once the backend has uploaded it, as an image's own pixels are. A slot freed by an image that goes is
/// used again only two frames after it was freed (draw lists of the frame it went in, and the one before, may still
/// sample it), the rule a released texture follows. The budget counts the images' pixels, in a page or not.
///
/// Names are normalized (imlui.resources.name): `app:/a/./b.png` and `app:/a/b.png` are one image.
///
/// A name may also be a user's file (imlui.platform.file_address: a full path, Android's `content://`), whose images are
/// larger than an app's own and change behind its back:
/// - It is kept at about the size it is shown at (get()'s `shown`), made smaller by a power of 2 as it is decoded; so a
///   photo costs its thumbnail's pixels. width() and height() are the file's. Shown larger, it is decoded again and the
///   smaller one drawn until that is there; shown smaller than it is kept at for the idle time, likewise.
/// - One longer on a side than the device's textures is made smaller too, instead of failing.
/// - Nothing watches the file (refresh() leaves it alone): it is read again when it changed and get() is told to `check`
///   (an Image that starts to show it does), or by reload(). What is shown stays until then, a failure too.
///
/// Main thread only. get() and collect() need a current ImGui context (its frame count tells the frames apart); the
/// textures belong to the context that was current when the first one was created.
class ImageCache {
    struct AtlasPage;

public:
    /// Why an image that is there is decoded again.
    enum class Reload {
        None,
        Resize, ///< shown larger, or for long smaller, than it is kept
        Check,  ///< if its file changed
        Force,  ///< in any case
    };

    /// A cached image: a texture ready to draw, still loading, or the reason there is none.
    class Image {
    public:
        /// The full resource name (normalized), or the file's address.
        [[nodiscard]] const std::string& name() const;
        /// Size in pixels; 0 x 0 on error and while loading. The file's own, also when it is kept smaller.
        [[nodiscard]] int width() const;
        [[nodiscard]] int height() const;
        /// How many times smaller than that it is kept (a user's file); 1: as it is.
        [[nodiscard]] int reduction() const;
        /// Why there is no texture (`image 'app:/x.png' not found`); "" when the image is ready or loading.
        [[nodiscard]] const std::string& error() const;
        [[nodiscard]] bool ready() const;
        /// True while it is being decoded in the background (setAsync()): neither ready() nor an error() yet.
        [[nodiscard]] bool loading() const;
        /// The texture to draw (ImDrawList::AddImage); an empty ref on error and while loading. An atlas page for an
        /// image in the atlas: draw the part from uvMin() to uvMax().
        [[nodiscard]] ImTextureRef texture() const;
        /// Where the image is in texture(), as texture coordinates: (0, 0) to (1, 1) for a texture of its own, its
        /// rect for one in an atlas page. A quad's texture coordinates over the image (0 to 1) map into it linearly.
        [[nodiscard]] ImVec2 uvMin() const;
        [[nodiscard]] ImVec2 uvMax() const;
        /// True for an image in an atlas page.
        [[nodiscard]] bool inAtlas() const;

    private:
        friend class ImageCache;
        /// Frees the texture with the pixels it took from the decoder (stb_image's allocator, not ImGui's).
        struct DeleteTexture {
            void operator()(ImTextureData* texture) const;
        };
        using Texture = std::unique_ptr<ImTextureData, DeleteTexture>;

        std::string m_name;
        bool m_file = false; ///< a user's file, not a resource
        int m_width = 0;     ///< the pixels it has here
        int m_height = 0;
        int m_fullWidth = 0; ///< the file's
        int m_fullHeight = 0;
        int m_reduction = 1;
        std::string m_error;
        /// The file's time, read before its bytes were (by the background decode, so not while loading()).
        std::optional<ResourceTime> m_modified;
        std::optional<platform::FileStamp> m_stamp; ///< likewise, of a user's file
        Texture m_texture;           ///< its own texture; null in the atlas
        AtlasPage* m_page = nullptr; ///< the atlas page it is in; null with a texture of its own
        /// Its slot in m_page, the gutter included (the whole slot it took: a reused one may be larger).
        int m_slotX = 0;
        int m_slotY = 0;
        int m_slotWidth = 0;
        int m_slotHeight = 0;
        ImVec2 m_uvMin{0.0f, 0.0f};
        ImVec2 m_uvMax{1.0f, 1.0f};
        int m_lastUsed = 0;         ///< the ImGui frame of the last get()
        double m_lastUsedTime = 0;  ///< the app clock's time (clockTime()) at the frame of the last get()
        std::size_t m_bytes = 0;    ///< the pixels' size; 0 on error and while loading
        std::uint64_t m_ticket = 0; ///< the background decode it waits for (loading); 0 when none
        std::uint64_t m_moveTicket = 0; ///< the background decode compactAtlas() moves it with; 0 when none
        std::uint64_t m_reloadTicket = 0; ///< the background decode to take its place (reload()); 0 when none
        Reload m_reload = Reload::None;   ///< Check or Force, once nothing else is decoded for it
        ShownSize m_shown;                ///< what it is decoded for: the largest place it is shown at
        double m_neededTime = 0;          ///< frameTime() when it was last shown too large for a smaller one
        int m_neededFrame = 0;            ///< and the frame
        double m_resizeAt = 0;            ///< clockTime() from which it is decoded in another size, after that failed
        /// Shared with that decode: cleared when the image is dropped, so a decode that hasn't started skips its work.
        std::shared_ptr<std::atomic<bool>> m_wanted;
        bool m_stale = false; ///< its decode was dropped unrun (the pool shut down): refresh() drops it
        std::size_t m_retries = 0; ///< how often it was, or will be, tried again (retryLater())
        double m_retryAt = std::numeric_limits<double>::infinity(); ///< clockTime() from which get() tries it again
    };

    /// The default budget: 64 MiB of pixels (about 8 full-HD images, 13 images of 1920 x 620, 170 of 460 x 215).
    /// The cache is for what a page shows and what the user goes back to; idle eviction (setIdleSeconds()) releases
    /// the rest, so the budget only caps a page that shows many large images at once. The process pays more than
    /// the pixels: the textures cost about twice their pixels with Direct3D 12 (measured), so the default is kept
    /// at what a page needs, and an app that shows more raises it (`imageCacheBudget`).
    static constexpr std::size_t defaultBudget = std::size_t{64} << 20;
    /// The default idle time: an image not drawn for 30 s is released, whatever the budget.
    static constexpr double defaultIdleSeconds = 30.0;
    /// The most failed images kept (each a name and its error, so it is reported once): beyond it collect() drops
    /// those asked for least recently, sparing the current and the previous frame's.
    static constexpr std::size_t maxFailures = 256;
    /// The app clock's seconds after which an image that failed for a reason that may pass is tried again: once for
    /// each.
    static constexpr std::array<double, 3> retryDelays{1.0, 5.0, 25.0};
    /// An image narrower and lower than this (pixels) goes into the atlas; one as large on a side has a texture of its
    /// own (128 x 128 x 4 is the 64 KiB a Direct3D 12 texture costs at the least).
    static constexpr int atlasMaxSide = 128;
    /// The side of an atlas page in pixels: 512 x 512 RGBA is 1 MiB.
    static constexpr int atlasPageSize = 512;
    /// The pixels around an image in a page that repeat its edge pixels.
    static constexpr int atlasGutter = 1;
    /// The small images loaded at the same time from which new ones go into the atlas.
    static constexpr std::size_t atlasThreshold = 16;
    /// The most images compactAtlas() moves to another page after a frame (each decoded again: on the background pool
    /// with setAsync(true), else before it is moved).
    static constexpr std::size_t atlasMovesPerFrame = 8;
    /// The app clock's seconds without an image going into a page or leaving one after which compactAtlas() moves
    /// images: not while a list scrolls or a filter is typed in, whose images may go again moments later.
    static constexpr double atlasQuietSeconds = 1.0;

    /// `resources` must outlive the cache. Background decodes read from a copy of it (which shares its mounts).
    explicit ImageCache(const Resources& resources);
    ~ImageCache();
    ImageCache(const ImageCache&) = delete;
    ImageCache& operator=(const ImageCache&) = delete;
    ImageCache(ImageCache&&) = delete;
    ImageCache& operator=(ImageCache&&) = delete;

    /// The image of resource `name` (a full name; normalized here). Decoded on the first call for a name (in the
    /// background with setAsync(true): until then the image is loading()); after that the cached image, also when it
    /// failed (a missing or broken file is reported once, not every frame). Marks the image as drawn in the current
    /// frame. The reference stays valid until the end of the frame (collect() may evict the image after a later one),
    /// or until refresh() or clear() drops the image. Takes the results of finished background decodes first.
    /// For a user's file, `shown` is how large it is drawn (the largest counts when it is in several places), and `check`
    /// has it read again if it changed since; of a resource both say nothing.
    const Image& get(std::string_view name, ShownSize shown = {}, bool check = false);
    /// Reads image `name` again (a resource or a user's file) when it is next drawn, changed or not; until it is there,
    /// the old one, or its error, stays. Asks for a frame.
    void reload(std::string_view name);
    /// True when `name` is cached (decoded, loading, or failed).
    [[nodiscard]] bool contains(std::string_view name) const;
    /// The cached names, sorted.
    [[nodiscard]] std::vector<std::string> names() const;
    /// How many files get() has decoded (or started to, or tried to) since the cache was created, evicted images
    /// decoded again included.
    [[nodiscard]] std::size_t decodeCount() const;

    /// Whether get() decodes on the background pool (true) or before it returns (false, the default).
    [[nodiscard]] bool async() const;
    void setAsync(bool async);
    /// Background decodes not taken into the cache yet (running, or finished and waiting for get() or collect()).
    [[nodiscard]] std::size_t pendingCount() const;
    /// Waits up to `timeout` for the background decodes to finish, then takes their results (as get() does). For
    /// tests and tools without a frame loop. True when none is left.
    bool waitForPending(std::chrono::milliseconds timeout = std::chrono::seconds{10});

    /// The most bytes of pixels (4 per pixel) the cached images may hold once collect() has run; 0: no limit.
    /// Default: defaultBudget. ApplicationWindow's `imageCacheBudget` prop sets it from Lua.
    [[nodiscard]] std::size_t budget() const;
    void setBudget(std::size_t bytes);
    /// The bytes of pixels the cached images hold now.
    [[nodiscard]] std::size_t bytes() const;
    /// The cached images that failed (kept, up to maxFailures, so each is reported once).
    [[nodiscard]] std::size_t failureCount() const;
    /// The textures the cache holds: the cached images' own, the atlas pages, and those released and waiting for the
    /// backend.
    [[nodiscard]] std::size_t textureCount() const;
    /// Whether small images go into the atlas (true, the default). ApplicationWindow's `imageAtlas` sets it from Lua.
    /// Off: new images get textures of their own; those in pages stay in pages until they go.
    [[nodiscard]] bool atlas() const;
    void setAtlas(bool atlas);
    /// The atlas pages that hold images now.
    [[nodiscard]] std::size_t atlasPageCount() const;
    /// The images in the atlas.
    [[nodiscard]] std::size_t atlasImageCount() const;
    /// How many times an image was moved to another page to release its own, since the cache was created.
    [[nodiscard]] std::size_t atlasMoveCount() const;

    /// The longest side in pixels of a texture the renderer can draw, asked when an image is longer than every
    /// renderer's minimum (guaranteedTextureSize): a longer one fails with an error that says so. Unset, or 0
    /// from it: no limit.
    void setMaxTextureSize(std::function<int()> maxTextureSize);
    /// What that function says now; 0 when it isn't known.
    [[nodiscard]] int maxTextureSize() const;
    static constexpr int guaranteedTextureSize = 2048;

    /// How long (app clock seconds) an image may go undrawn before it is released even within the budget: collect()
    /// evicts it, and so does sweepIdle() while the app renders no frames. 0 (or less, or NaN): never; images then go
    /// only over the budget. Default: defaultIdleSeconds. ApplicationWindow's `imageCacheIdleSeconds` sets it.
    [[nodiscard]] double idleSeconds() const;
    void setIdleSeconds(double seconds);
    /// Seconds until sweepIdle() has something to release (an image whose idle time runs out), at the earliest a
    /// quarter of the idle time after the last sweep, so images that run out one after another are released together
    /// rather than each waking the app. Infinite when none will: no idle time, or every image was drawn in the last
    /// two frames (those stay until a frame no longer draws them). For an app's idle wait: the engine wakes for it.
    [[nodiscard]] double secondsUntilIdleSweep() const;
    /// Releases the images whose idle time ran out (never one drawn in the current or the previous frame), between
    /// frames: what collect() does, for an app that renders no frames. Requests a frame when it released a texture the
    /// backend created (the backend destroys it in that frame; collect() then deletes it). Returns how many it released.
    std::size_t sweepIdle();

    /// Drops every image whose file changed since it was decoded (Resources::modified differs, or the file
    /// appeared or vanished), so the next get() decodes it again. An image still loading is left as it is: its decode
    /// reads the file's time before its bytes, so a change made after that read is dropped by a later refresh().
    /// Returns how many were dropped. Call between frames.
    std::size_t refresh();
    /// refresh() with the files' times read beforehand (off the main thread: the engine's hot-reload scan), by name;
    /// the images whose names aren't in `times` are left as they are (they weren't asked about).
    std::size_t refresh(const std::map<std::string, std::optional<ResourceTime>>& times);
    /// Drops every image (loading ones too). Call between frames.
    void clear();
    /// When memory runs low: releases every image not drawn in the current or the previous frame, idle time or not,
    /// and forgets the failures (each is reported again if asked for again). Requests a frame when it released a
    /// texture the backend created, as sweepIdle() does. Returns how many it dropped. Call between frames; the
    /// "image.cache" store's trim function (diag::trimCaches) calls it.
    std::size_t trim();
    /// Takes the results of finished background decodes, deletes released textures that the backend has destroyed,
    /// then evicts the images drawn least recently until the cache is within its budget, and the failures asked for
    /// least recently beyond maxFailures, sparing those drawn in the current or the previous frame. Call once per
    /// frame, after rendering.
    void collect();

private:
    using Texture = Image::Texture;
    struct Request;
    struct Loaded;
    struct Inbox;
    class DecodeJob;

    /// Hands `texture` to the backend for destruction, or deletes it when the backend never created it.
    void release(Texture texture);
    /// Removes `texture` from the ImGui texture list, when its context is still the current one.
    void unregister(ImTextureData* texture) const;
    /// Reads and decodes an image. Any thread.
    [[nodiscard]] static Loaded load(const Resources& resources, const Request& request);
    [[nodiscard]] static Loaded loadFile(const Request& request);
    /// What to decode for `image`, shown at `shown`.
    [[nodiscard]] Request request(const Image& image, ShownSize shown) const;
    /// Loads `image`: in the background with setAsync(true), else before it returns.
    void start(Image& image);
    /// Starts a background decode of `image`'s file; its ticket.
    std::uint64_t decodeInBackground(Image& image, Request request);
    /// Marks `image` as drawn in the current frame, and loads it again when it is time to (retryLater(), reload(), another
    /// size).
    void use(Image& image, ShownSize shown, bool check);
    /// Decodes `image` again; replaceReloaded() puts the result in its place.
    void startReload(Image& image, ShownSize shown, Reload reload);
    /// The longest side a user's file is kept at; 0: no limit.
    [[nodiscard]] int longestSide(int width, int height) const;
    /// Puts the images decoded again in their old ones' place: between frames, as draw lists refer to those.
    void replaceReloaded();
    /// Lets the image's pixels go: its texture or its slot.
    void dropPixels(Image& image);
    /// Makes `image` ready from `loaded` (a texture over its pixels, registered with the current context), or failed
    /// with the reason.
    void finish(Image& image, Loaded loaded);
    /// For an image that failed for a reason that may pass: get() loads it again after the next of retryDelays, in a
    /// frame requested for it.
    static void retryLater(Image& image);
    /// Moves the finished background decodes into their images (those still waiting for them).
    void takeResults();
    /// Frees the CPU pixels of the textures the backend has uploaded (m_uploading), and the atlas pages' buffers.
    void freeUploadedPixels();
    /// Puts `decoded` into an atlas page, with its gutter, for `image`. False when it can't (no memory for a page).
    /// With `moving`: into a page other than `moving`, and never a new one (false when none has room).
    bool placeInAtlas(Image& image, const DecodedImage& decoded, const AtlasPage* moving = nullptr);
    /// Frees the slot of `image`, in the atlas.
    void leaveAtlas(Image& image);
    /// Frees a slot of `page`: for another image two frames later, and the page with it when it held its last image.
    /// True when the page is still there.
    bool freeSlot(AtlasPage* page, int x, int y, int width, int height);
    /// An image went into a page or left one (not moved by compactAtlas()): the quiet period starts again.
    void atlasChanged();
    /// Once images left pages and the atlas has been quiet for atlasQuietSeconds (and two frames have passed, so the
    /// slots they freed can be used): when the images of the page with the fewest fit in the other pages' room, moves
    /// them there (atlasMovesPerFrame a frame, each decoded again from its file: no CPU copy is kept; with setAsync(true)
    /// on the background pool, and moved by a later collect() once decoded) and releases it,
    /// then looks again in the next frame, while it stays quiet. Nothing is moved when the page wouldn't go.
    void compactAtlas();
    /// Asks for the frame in which compactAtlas() can go on: at the quiet period's end, one request at a time.
    void wakeForCompaction();
    /// Sets the image's error, counting it in m_failures.
    void fail(Image& image, std::string error);
    /// True for an image counted in m_failures.
    [[nodiscard]] static bool failed(const Image& image);

    using Images = std::map<std::string, Image, std::less<>>;
    /// Drops cached image `it`, releasing its texture. Returns the next one.
    Images::iterator drop(Images::iterator it);
    /// Evicts the images drawn least recently, before the previous frame, until the cache fits its budget, and the
    /// failures beyond maxFailures.
    void evict();
    /// Evicts the images not drawn for m_idleSeconds (sparing the current and the previous frame's). Returns how many.
    std::size_t evictIdle();
    /// The app clock's time of this frame (read once a frame).
    double frameTime();

    const Resources& m_resources;
    Images m_images;
    std::vector<Texture> m_released; ///< waiting for the backend to destroy them
    /// Textures waiting for the backend's upload, by image name: their CPU pixels are freed once it is done.
    std::vector<std::pair<std::string, ImTextureData*>> m_uploading;
    ImGuiContext* m_context = nullptr; ///< where the textures are registered
    std::shared_ptr<Inbox> m_inbox;    ///< shared with the background decodes, which may outlive the cache
    std::uint64_t m_nextTicket = 1;
    std::size_t m_decodes = 0;
    std::size_t m_budget = defaultBudget;
    std::function<int()> m_maxTextureSize; ///< setMaxTextureSize()
    double m_idleSeconds = defaultIdleSeconds;
    double m_lastSweep = -std::numeric_limits<double>::infinity(); ///< clockTime() of the last idle sweep
    int m_timeFrame = -1;    ///< the frame m_frameTime was read in
    double m_frameTime = 0;  ///< clockTime() at the first get() of m_timeFrame
    std::size_t m_bytes = 0;    ///< the sum of the cached images' m_bytes
    std::size_t m_failures = 0; ///< the cached images that failed (failed())
    std::size_t m_smallImages = 0; ///< the images with pixels, smaller than atlasMaxSide, in the atlas or not
    std::vector<std::unique_ptr<AtlasPage>> m_pages; ///< the atlas pages; each holds an image at least
    bool m_compactPending = false; ///< an image left a page that still holds others, since compactAtlas() last looked
    double m_atlasChangedTime = -std::numeric_limits<double>::infinity(); ///< clockTime() of the last atlasChanged()
    int m_atlasChangedFrame = 0;  ///< the frame of the last atlasChanged()
    double m_compactWake = -std::numeric_limits<double>::infinity(); ///< the frame wakeForCompaction() asked for
    /// Background decodes for compactAtlas() that came back (by takeResults()), by name: moved by collect() only, as
    /// get() takes results within a frame. Dropped with their image.
    std::map<std::string, Loaded, std::less<>> m_moveDecodes;
    std::map<std::string, Loaded, std::less<>> m_reloaded; ///< decoded again, for replaceReloaded(), by name
    std::size_t m_moves = 0; ///< atlasMoveCount()
    bool m_atlas = true;
    bool m_async = false;
    /// The images, the failures and the released textures in the cache registry (imlui.diag.cache_registry).
    std::vector<diag::CacheRegistration> m_registrations;
};

} // namespace imlui

module :private;

namespace imlui {

/// What to decode, and how.
struct ImageCache::Request {
    std::string name;
    bool file = false; ///< a user's; the rest is for those alone
    ShownSize shown{};
    int maxSide = 0;   ///< the longest a texture may be; 0: not known
    int reduction = 0; ///< exactly this one; 0: as `shown` and `maxSide` say
    std::optional<platform::FileStamp> known{}; ///< the file isn't read when it still has this
    Reload reload = Reload::None;
};

/// An image read and decoded, or why not.
struct ImageCache::Loaded {
    bool found = false;                   ///< the file was read
    bool unchanged = false;               ///< it is as it was known: not read
    Reload reload = Reload::None;         ///< the request's
    ShownSize shown{};                    ///< likewise
    std::optional<platform::FileStamp> stamp; ///< a user's file's
    std::string error;                    ///< why a user's file wasn't read
    std::optional<ResourceTime> modified; ///< the file's time, read before its bytes
    DecodedImage decoded;
    std::string thrown; ///< what reading or decoding it threw; "" when nothing
};

/// Where background decodes leave their results for the main thread. Shared by the cache and every decode in flight,
/// so a decode that finishes after the cache is gone has somewhere to put its result (freed unused with the inbox).
struct ImageCache::Inbox {
    struct Result {
        std::string name;
        std::uint64_t ticket = 0;
        bool cancelled = false; ///< dropped unrun (a shutdown of the pool) or stopped
        Loaded loaded;
    };
    std::mutex mutex;
    std::condition_variable finished; ///< `inFlight` went down
    std::vector<Result> results;
    std::size_t inFlight = 0;       ///< decodes queued or running
    std::atomic<bool> ready{false}; ///< `results` isn't empty: get() takes the lock only then
};

/// One background decode. It hands in its result exactly once: when it ran, or when it is destroyed without having run
/// (a shutdown drops queued work), so the cache never waits for a decode that will never come.
class ImageCache::DecodeJob {
public:
    DecodeJob(std::shared_ptr<Inbox> inbox, Resources resources, Request request, std::uint64_t ticket,
              std::shared_ptr<const std::atomic<bool>> wanted)
        : m_inbox{std::move(inbox)}, m_resources{std::move(resources)}, m_request{std::move(request)}, m_ticket{ticket},
          m_wanted{std::move(wanted)} {}
    DecodeJob(const DecodeJob&) = delete;
    DecodeJob& operator=(const DecodeJob&) = delete;
    DecodeJob(DecodeJob&&) = delete;
    DecodeJob& operator=(DecodeJob&&) = delete;

    ~DecodeJob() {
        if (m_delivered) return;
        try {
            deliver({}, true);
        } catch (...) { // NOLINT(bugprone-empty-catch): out of memory in a destructor; nothing else to do
        }
    }

    void run(const std::stop_token& stop) {
        // Stopped, or the image was dropped meanwhile (its result would be ignored): nothing to read or decode.
        if (stop.stop_requested() || !m_wanted->load(std::memory_order_relaxed)) {
            deliver({}, true);
            return;
        }
        // Off the main thread: the file's time (a directory mount times the file on disk), the read (a directory
        // mount's file, a compressed file's decompression) and the decode.
        deliver(load(m_resources, m_request), false);
    }

private:
    void deliver(Loaded loaded, bool cancelled) {
        bool first = false;
        {
            std::scoped_lock lock{m_inbox->mutex};
            first = m_inbox->results.empty();
            m_inbox->results.push_back({m_request.name, m_ticket, cancelled, std::move(loaded)});
            m_delivered = true; // not before: without memory for it, the destructor tries again
            m_inbox->ready.store(true, std::memory_order_release);
        }
        // Wakes the loop (post() does) and asks for the frame that shows the image; requestFrame() is main-thread
        // only, so it runs there. Nothing of the cache is captured: it may be gone by then. Only the result that found
        // the inbox empty posts: the frame it asks for takes the ones after it too, and the main thread empties the
        // inbox (under the lock) before it takes them, so a result after that posts again. After the result is in the
        // inbox (the frame it asks for finds it), before the decode counts as finished: waitForPending() returns only
        // once the post is made.
        if (first) post([] { requestFrame(); });
        {
            std::scoped_lock lock{m_inbox->mutex};
            --m_inbox->inFlight;
        }
        m_inbox->finished.notify_all();
    }

    std::shared_ptr<Inbox> m_inbox;
    Resources m_resources;
    Request m_request;
    std::uint64_t m_ticket;
    std::shared_ptr<const std::atomic<bool>> m_wanted;
    bool m_delivered = false;
};

namespace {

/// The current ImGui frame; 0 without a context.
int currentFrame() { return ImGui::GetCurrentContext() ? ImGui::GetFrameCount() : 0; }

/// A slot's rect in an atlas page, in pixels.
struct AtlasRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

/// The room in an atlas page: shelves (rows as high as the first image put in them), and the slots freed by images
/// that went, kept for others. Copied to try placements on (compactAtlas()).
struct AtlasRoom {
    struct Shelf {
        int y = 0;
        int height = 0;
        int end = 0; ///< where the next slot in it starts
    };
    struct FreeSlot {
        AtlasRect rect;
        int freedFrame = 0; ///< the ImGui frame it was freed in: used again from two frames later
    };

    /// A slot of `width` x `height` (the gutter included), taken; nullopt when none is free. A freed slot that fits
    /// without wasting more than its size is the first choice, then a shelf about as high, a new shelf, any shelf with
    /// room, any freed slot that fits.
    std::optional<AtlasRect> allocate(int width, int height, int frame) {
        constexpr int side = ImageCache::atlasPageSize;
        const auto freedSlot = [&](bool snug) -> std::optional<AtlasRect> {
            std::size_t best = free.size();
            for (std::size_t i = 0; i < free.size(); ++i) {
                const AtlasRect& r = free[i].rect;
                if (frame - free[i].freedFrame < 2 || r.width < width || r.height < height) continue;
                if (snug && r.width * r.height > 2 * width * height) continue;
                if (best == free.size() || r.width * r.height < free[best].rect.width * free[best].rect.height)
                    best = i;
            }
            if (best == free.size()) return std::nullopt;
            const AtlasRect r = free[best].rect;
            free.erase(free.begin() + static_cast<std::ptrdiff_t>(best));
            return r;
        };
        const auto shelf = [&](bool snug) -> std::optional<AtlasRect> {
            Shelf* pick = nullptr;
            for (Shelf& s : shelves)
                if (s.height >= height && s.end + width <= side && (!pick || s.height < pick->height)) pick = &s;
            if (!pick || (snug && pick->height - height > height / 4)) return std::nullopt;
            const AtlasRect r{pick->end, pick->y, width, pick->height};
            pick->end += width;
            return r;
        };
        if (auto r = freedSlot(true)) return r;
        if (auto r = shelf(true)) return r;
        if (top + height <= side) {
            shelves.push_back({top, height, width});
            top += height;
            return AtlasRect{0, top - height, width, height};
        }
        if (auto r = shelf(false)) return r;
        return freedSlot(false);
    }

    int top = 0; ///< where the next shelf starts
    std::vector<Shelf> shelves;
    std::vector<FreeSlot> free;
};

/// A page the backend destroyed (its device was lost), or made again with nothing to make it from: clear() drops it
/// before the next frame. No image goes into it or is moved out of it.
bool atlasPageLost(const ImTextureData& t) {
    return t.Status == ImTextureStatus_Destroyed || (t.Status == ImTextureStatus_WantCreate && !t.Pixels);
}

/// What an image is cached by: the canonical resource name; a user's file, or an invalid name (not found), as given.
std::string keyOf(std::string_view name) {
    if (!platform::isFileAddress(name))
        if (auto normalized = normalizeName(name)) return *std::move(normalized);
    return std::string{name};
}

/// The largest file of the user's that is read: more than any picture that decodes takes.
constexpr std::size_t maxFileBytes = maxImageBytes;

} // namespace

ShownSize shownSize(ImVec2 size, FillMode fillMode) {
    if (fillMode == FillMode::Tile) return {};
    return {.width = size.x, .height = size.y, .fit = fillMode == FillMode::Fit};
}

int imageReduction(ShownSize shown, int width, int height, int maxSide) {
    // Whether an image n times smaller has enough pixels.
    const auto enough = [&](int n) {
        const bool wide = static_cast<float>(width) >= shown.width * static_cast<float>(n);
        const bool high = static_cast<float>(height) >= shown.height * static_cast<float>(n);
        if (shown.width <= 0.0f) return high;
        if (shown.height <= 0.0f) return wide;
        return shown.fit ? wide || high : wide && high;
    };
    int n = 1;
    if (shown.width > 0.0f || shown.height > 0.0f)
        while (n < std::max(width, height) && enough(n * 2))
            n *= 2;
    while (maxSide > 0 && (std::max(width, height) + n - 1) / n > maxSide)
        n *= 2;
    return n;
}

/// An atlas page: a texture of atlasPageSize x atlasPageSize RGBA that small images share, and the room left in it.
struct ImageCache::AtlasPage {
    AtlasPage() = default;
    AtlasPage(const AtlasPage&) = delete;
    AtlasPage& operator=(const AtlasPage&) = delete;
    AtlasPage(AtlasPage&&) = delete;
    AtlasPage& operator=(AtlasPage&&) = delete;
    /// The buffer is the page's own (std::calloc), not the decoder's (DeleteTexture's).
    ~AtlasPage() { freePixels(); }

    void freePixels() {
        if (!texture) return;
        std::free(texture->Pixels); // NOLINT(cppcoreguidelines-no-malloc): what std::calloc gave
        texture->Pixels = nullptr;
    }

    Texture texture;
    std::size_t images = 0; ///< the images in it
    AtlasRoom room;
    /// One of its images couldn't be decoded again as it was (its file changed or went): compactAtlas() leaves it be.
    bool stuck = false;
};

void ImageCache::Image::DeleteTexture::operator()(ImTextureData* texture) const {
    // The pixels came from stb_image (decodeImage); ImTextureData's destructor would free them with IM_FREE.
    DecodedImage::FreePixels{}(texture->Pixels);
    texture->Pixels = nullptr;
    delete texture;
}

const std::string& ImageCache::Image::name() const { return m_name; }
int ImageCache::Image::width() const { return m_fullWidth; }
int ImageCache::Image::height() const { return m_fullHeight; }
int ImageCache::Image::reduction() const { return m_reduction; }
const std::string& ImageCache::Image::error() const { return m_error; }
bool ImageCache::Image::ready() const { return m_texture != nullptr || m_page != nullptr; }
bool ImageCache::Image::loading() const { return m_ticket != 0; }
ImTextureRef ImageCache::Image::texture() const {
    if (m_page) return m_page->texture->GetTexRef();
    return m_texture ? m_texture->GetTexRef() : ImTextureRef{};
}
ImVec2 ImageCache::Image::uvMin() const { return m_uvMin; }
ImVec2 ImageCache::Image::uvMax() const { return m_uvMax; }
bool ImageCache::Image::inAtlas() const { return m_page != nullptr; }

ImageCache::ImageCache(const Resources& resources) : m_resources{resources}, m_inbox{std::make_shared<Inbox>()} {
    m_registrations.emplace_back(
        "image.cache", diag::Bound::budget(defaultBudget),
        [this](const diag::CacheContext&) {
            return diag::CacheSize{.entries = m_images.size() - m_failures, .bytes = m_bytes, .limit = m_budget};
        },
        [this] { trim(); });
    m_registrations.emplace_back("image.failures", diag::Bound::cap(maxFailures),
                                 [this](const diag::CacheContext&) { return diag::CacheSize{.entries = m_failures}; });
    m_registrations.emplace_back(
        "image.textures", diag::Bound::budget(defaultBudget), [this](const diag::CacheContext&) {
            return diag::CacheSize{.entries = textureCount(), .bytes = m_bytes, .limit = m_budget};
        });
    m_registrations.emplace_back("image.released", diag::Bound::drained(), [this](const diag::CacheContext&) {
        return diag::CacheSize{.entries = m_released.size() + m_uploading.size()};
    });
}

std::size_t ImageCache::failureCount() const { return m_failures; }

std::size_t ImageCache::textureCount() const {
    std::size_t n = m_released.size() + m_pages.size();
    for (const auto& [name, image] : m_images)
        if (image.m_texture) ++n;
    return n;
}

ImageCache::~ImageCache() {
    // The engine destroys its ImGui context (after the backend destroyed every registered texture) before the
    // cache, so there is nothing to unregister there. A context that is still current (tests) is cleaned up.
    // Decodes still in flight keep the inbox; their results are freed with it. Those that haven't started skip.
    for (auto& [name, image] : m_images) {
        if (image.m_wanted) image.m_wanted->store(false, std::memory_order_relaxed);
        if (image.m_texture) unregister(image.m_texture.get());
    }
    for (const auto& page : m_pages)
        unregister(page->texture.get());
    for (auto& texture : m_released)
        unregister(texture.get());
}

int ImageCache::longestSide(int width, int height) const {
    return std::max(width, height) > guaranteedTextureSize ? maxTextureSize() : 0;
}

ImageCache::Request ImageCache::request(const Image& image, ShownSize shown) const {
    Request r{.name = image.m_name, .file = image.m_file, .shown = shown};
    // The file's size isn't known here: the worker is told the limit in any case.
    if (r.file) r.maxSide = maxTextureSize();
    return r;
}

ImageCache::Loaded ImageCache::loadFile(const Request& request) {
    Loaded out;
    auto file = platform::readFileAddress(request.name, request.known, maxFileBytes, [](std::span<const std::byte> start) {
        return std::string{startsAsImage(start) ? "" : "not a PNG or JPEG image"};
    });
    if (!file) {
        const platform::FileProblem& problem = file.error();
        out.found = !problem.missing;
        (problem.mayPass ? out.thrown : out.error) = problem.message;
        return out;
    }
    out.found = true;
    out.stamp = file->stamp;
    out.unchanged = file->unchanged;
    if (!out.unchanged)
        out.decoded = decodeImage(file->bytes, [&](int width, int height) {
            return request.reduction > 0 ? request.reduction
                                         : imageReduction(request.shown, width, height, request.maxSide);
        });
    return out;
}

ImageCache::Loaded ImageCache::load(const Resources& resources, const Request& request) {
    Loaded out;
    const std::string& name = request.name;
    try {
        if (request.file) {
            out = loadFile(request);
            if (out.decoded.outOfMemory) out.thrown = "out of memory";
            out.reload = request.reload;
            out.shown = request.shown;
            return out;
        }
        out.reload = request.reload;
        // The time first, so a change made after it gives the file a later time than the image's and refresh() picks it
        // up.
        out.modified = resources.modified(name);
        const auto bytes = resources.read(name);
        out.found = bytes.has_value();
        if (bytes) out.decoded = decodeImage(bytes->bytes());
        if (out.decoded.outOfMemory) out.thrown = "out of memory";
    } catch (const std::bad_alloc&) {
        out.thrown = "out of memory";
    } catch (const std::exception& e) {
        out.thrown = e.what();
    } catch (...) {
        out.thrown = "unknown error";
    }
    out.reload = request.reload;
    out.shown = request.shown;
    return out;
}

void ImageCache::start(Image& image) {
    ++m_decodes;
    if (!m_async) {
        finish(image, load(m_resources, request(image, image.m_shown)));
        return;
    }
    image.m_ticket = decodeInBackground(image, request(image, image.m_shown));
}

std::uint64_t ImageCache::decodeInBackground(Image& image, Request request) {
    const std::uint64_t ticket = m_nextTicket++;
    {
        std::scoped_lock lock{m_inbox->mutex};
        ++m_inbox->inFlight;
    }
    // Shared, as std::function needs a copyable callable; it hands in its result when it runs or, when the pool
    // drops it unrun, when it is destroyed.
    image.m_wanted = std::make_shared<std::atomic<bool>>(true);
    auto job = std::make_shared<DecodeJob>(m_inbox, m_resources, std::move(request), ticket, image.m_wanted);
    runInBackground([job = std::move(job)](std::stop_token stop) { job->run(stop); }, BackgroundLane::Decodes);
    return ticket;
}

void ImageCache::use(Image& image, ShownSize shown, bool check) {
    const int frame = currentFrame();
    const double now = frameTime();
    image.m_lastUsed = frame;
    image.m_lastUsedTime = now;
    Reload reload = Reload::None;
    if (image.m_file) {
        // While it loads, its file is read anyway.
        if (check && !image.loading()) image.m_reload = std::max(image.m_reload, Reload::Check);
        if (image.ready()) {
            const int wanted = imageReduction(shown, image.m_fullWidth, image.m_fullHeight,
                                              longestSide(image.m_fullWidth, image.m_fullHeight));
            // Another place may show it larger, in this frame or the one before (after a pause without frames, too).
            const bool idle = m_idleSeconds > 0.0 && frame > image.m_neededFrame + 1 &&
                              now - image.m_neededTime >= m_idleSeconds;
            if (wanted <= image.m_reduction) {
                image.m_neededFrame = frame;
                image.m_neededTime = now;
                image.m_shown = shown;
            }
            // Only asked for here and now, unlike m_reload: the next place it is drawn at wants another size.
            if ((wanted < image.m_reduction || (wanted > image.m_reduction && idle)) && now >= image.m_resizeAt)
                reload = Reload::Resize;
        }
    }
    reload = std::max(reload, image.m_reload);
    if (reload != Reload::None && !image.loading() && image.m_reloadTicket == 0 && !m_reloaded.contains(image.m_name)) {
        image.m_reload = Reload::None;
        // Read again as large as the largest place it is shown at has it, which needn't be this one.
        startReload(image, reload == Reload::Resize || !image.ready() ? shown : image.m_shown, reload);
    }
    if (now < image.m_retryAt) return;
    image.m_retryAt = std::numeric_limits<double>::infinity();
    if (failed(image)) --m_failures;
    image.m_error.clear();
    image.m_stale = false;
    image.m_shown = shown;
    start(image);
}

void ImageCache::startReload(Image& image, ShownSize shown, Reload reload) {
    Request r = request(image, shown);
    r.reload = reload;
    if (reload == Reload::Check) r.known = image.m_stamp;
    if (m_async)
        image.m_reloadTicket = decodeInBackground(image, std::move(r));
    else
        m_reloaded.insert_or_assign(image.m_name, load(m_resources, r));
}

void ImageCache::replaceReloaded() {
    for (auto& [name, loaded] : std::exchange(m_reloaded, {})) {
        const auto it = m_images.find(name);
        if (it == m_images.end() || it->second.loading() || loaded.unchanged) continue; // loading: tried again meanwhile
        Image& image = it->second;
        const bool worked = loaded.thrown.empty() && loaded.found && loaded.error.empty() && loaded.decoded.ok();
        if (loaded.reload == Reload::Resize && !worked) { // gone since, or no memory: what is there stays
            image.m_resizeAt = clockTime() + retryDelays.back();
            continue;
        }
        ++m_decodes;
        if (loaded.reload == Reload::Resize) image.m_shown = loaded.shown;
        dropPixels(image);
        if (failed(image)) --m_failures;
        image.m_error.clear();
        image.m_retryAt = std::numeric_limits<double>::infinity();
        image.m_retries = 0;
        finish(image, std::move(loaded));
        requestFrame();
    }
}

void ImageCache::reload(std::string_view name) {
    if (const auto it = m_images.find(keyOf(name)); it != m_images.end()) it->second.m_reload = Reload::Force;
    requestFrame();
}

void ImageCache::retryLater(Image& image) {
    if (image.m_retries >= retryDelays.size()) return;
    const double delay = retryDelays[image.m_retries++];
    image.m_retryAt = clockTime() + delay;
    requestFrameAfter(delay);
}

void ImageCache::finish(Image& image, Loaded loaded) {
    image.m_modified = loaded.modified;
    image.m_stamp = loaded.stamp;
    if (!loaded.thrown.empty()) {
        fail(image, std::format("image '{}': can't be read now ({})", image.m_name, loaded.thrown));
        retryLater(image);
        return;
    }
    DecodedImage& decoded = loaded.decoded;
    if (!loaded.found) {
        fail(image, "image '" + image.m_name + "' not found");
        return;
    }
    if (!loaded.error.empty()) {
        fail(image, "image '" + image.m_name + "': " + loaded.error);
        return;
    }
    if (!decoded.ok() || !decoded.pixels) {
        fail(image, "image '" + image.m_name + "': " + (decoded.error.empty() ? "no pixels" : decoded.error));
        return;
    }
    // The renderer would end the app (SDL_GPU, through ImGui's assert) or draw it black (OpenGL ES, WebGL).
    if (const int side = std::max(decoded.width, decoded.height); side > guaranteedTextureSize && m_maxTextureSize)
        if (const int most = m_maxTextureSize(); most > 0 && side > most) {
            fail(image, std::format("image '{}': too large for the graphics device ({} x {} pixels; at most {} a side)",
                                    image.m_name, decoded.width, decoded.height, most));
            return;
        }
    image.m_fullWidth = decoded.fullWidth;
    image.m_fullHeight = decoded.fullHeight;
    image.m_reduction = decoded.reduction;
    image.m_neededFrame = currentFrame();
    image.m_neededTime = clockTime();
    const bool small = decoded.width < atlasMaxSide && decoded.height < atlasMaxSide;
    // Once enough small images are loaded together (this one counted), and for as long as a page holds one.
    if (small && m_atlas && (!m_pages.empty() || m_smallImages + 1 >= atlasThreshold) && placeInAtlas(image, decoded)) {
        image.m_width = decoded.width;
        image.m_height = decoded.height;
        image.m_bytes = decoded.rgba.size();
        m_bytes += image.m_bytes;
        ++m_smallImages;
        return; // the decoder's buffer goes with `loaded`
    }
    // The texture takes the decoder's buffer as its pixels: what ImTextureData::Create() sets up, without allocating
    // (IM_ALLOC, unchecked but for an assert) and zero-filling a buffer of its own to copy them into. DeleteTexture
    // frees the buffer the decoder's way.
    Texture texture{new ImTextureData};
    texture->Format = ImTextureFormat_RGBA32;
    texture->Status = ImTextureStatus_WantCreate;
    texture->Width = decoded.width;
    texture->Height = decoded.height;
    texture->BytesPerPixel = 4;
    texture->Pixels = decoded.pixels.release();
    texture->UpdateRect.x = texture->UpdateRect.y = static_cast<unsigned short>(~0U);
    texture->UseColors = true;
    // Registered textures with status WantCreate are uploaded by the backend before the frame is drawn.
    ImGui::RegisterUserTexture(texture.get());
    m_context = ImGui::GetCurrentContext();
    image.m_width = decoded.width;
    image.m_height = decoded.height;
    image.m_bytes = decoded.rgba.size();
    m_uploading.emplace_back(image.m_name, texture.get());
    image.m_texture = std::move(texture);
    m_bytes += image.m_bytes;
    if (small) ++m_smallImages;
}

bool ImageCache::placeInAtlas(Image& image, const DecodedImage& decoded, const AtlasPage* moving) {
    constexpr int g = atlasGutter;
    const int width = decoded.width + 2 * g;
    const int height = decoded.height + 2 * g;
    const int frame = currentFrame();
    AtlasPage* page = nullptr;
    std::optional<AtlasRect> slot;
    for (const auto& p : m_pages) {
        if (p.get() == moving || atlasPageLost(*p->texture)) continue;
        if ((slot = p->room.allocate(width, height, frame))) {
            page = p.get();
            break;
        }
    }
    if (!page && moving) return false;
    std::unique_ptr<AtlasPage> added;
    if (!page) {
        added = std::make_unique<AtlasPage>();
        added->texture.reset(new ImTextureData);
        ImTextureData& t = *added->texture;
        t.Format = ImTextureFormat_RGBA32;
        t.Status = ImTextureStatus_WantCreate;
        t.Width = t.Height = atlasPageSize;
        t.BytesPerPixel = 4;
        t.UpdateRect.x = t.UpdateRect.y = static_cast<unsigned short>(~0U);
        t.UsedRect = t.UpdateRect;
        t.UseColors = true;
        page = added.get();
        slot = page->room.allocate(width, height, frame); // an empty page has room for any small image
        if (!slot) return false;
    }
    ImTextureData& t = *page->texture;
    // The backend reads what it creates or updates from Pixels, by the page's width: a buffer of the whole page while
    // an upload waits (only the slots put in meanwhile are written), freed once it is done (freeUploadedPixels()).
    // Zeroed, so a page's empty parts are uploaded as transparent.
    if (!t.Pixels) {
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc): freed with std::free (AtlasPage::freePixels), not IM_FREE
        t.Pixels = static_cast<unsigned char*>(std::calloc(std::size_t{atlasPageSize} * atlasPageSize, 4));
        if (!t.Pixels) {
            if (!added) page->room.free.push_back({*slot, frame - 2}); // given back as it was
            return false;
        }
    }
    // The image with its gutter: each row with its first and last pixel repeated, then the first and last row.
    const auto stride = static_cast<std::size_t>(atlasPageSize) * 4;
    const auto rowBytes = static_cast<std::size_t>(decoded.width) * 4;
    const auto at = [&](int x, int y) {
        return t.Pixels + static_cast<std::size_t>(y) * stride + static_cast<std::size_t>(x) * 4;
    };
    for (int y = 0; y < decoded.height; ++y) {
        const std::uint8_t* src = decoded.pixels.get() + static_cast<std::size_t>(y) * rowBytes;
        unsigned char* dst = at(slot->x + g, slot->y + g + y);
        std::memcpy(dst, src, rowBytes);
        for (int i = 1; i <= g; ++i) {
            std::memcpy(dst - static_cast<std::ptrdiff_t>(i) * 4, src, 4);
            std::memcpy(dst + rowBytes + static_cast<std::size_t>(i - 1) * 4, src + rowBytes - 4, 4);
        }
    }
    const auto fullRow = static_cast<std::size_t>(width) * 4;
    for (int i = 0; i < g; ++i) {
        std::memcpy(at(slot->x, slot->y + i), at(slot->x, slot->y + g), fullRow);
        std::memcpy(at(slot->x, slot->y + g + decoded.height + i), at(slot->x, slot->y + g + decoded.height - 1),
                    fullRow);
    }
    // Uploaded with the page when it is created; else an update of this rect.
    ImTextureDataQueueUpload(&t, slot->x, slot->y, width, height);
    if (added) {
        ImGui::RegisterUserTexture(&t);
        m_context = ImGui::GetCurrentContext();
        m_pages.push_back(std::move(added));
    }
    ++page->images;
    if (!moving) atlasChanged();
    image.m_page = page;
    image.m_slotX = slot->x;
    image.m_slotY = slot->y;
    image.m_slotWidth = slot->width;
    image.m_slotHeight = slot->height;
    constexpr float side = atlasPageSize;
    image.m_uvMin = {static_cast<float>(slot->x + g) / side, static_cast<float>(slot->y + g) / side};
    image.m_uvMax = {static_cast<float>(slot->x + g + decoded.width) / side,
                     static_cast<float>(slot->y + g + decoded.height) / side};
    return true;
}

void ImageCache::leaveAtlas(Image& image) {
    AtlasPage* page = std::exchange(image.m_page, nullptr);
    image.m_uvMin = {0.0f, 0.0f};
    image.m_uvMax = {1.0f, 1.0f};
    if (!page) return;
    if (freeSlot(page, image.m_slotX, image.m_slotY, image.m_slotWidth, image.m_slotHeight) && m_pages.size() > 1)
        m_compactPending = true;
    atlasChanged();
}

void ImageCache::atlasChanged() {
    m_atlasChangedTime = clockTime();
    m_atlasChangedFrame = currentFrame();
}

bool ImageCache::freeSlot(AtlasPage* page, int x, int y, int width, int height) {
    page->room.free.push_back({{x, y, width, height}, currentFrame()});
    if (--page->images > 0) return true;
    // Empty: the page goes, through the backend as a texture does (draw lists may still sample it).
    const auto it = std::ranges::find_if(m_pages, [page](const auto& p) { return p.get() == page; });
    page->freePixels();
    release(std::move(page->texture));
    m_pages.erase(it);
    return false;
}

void ImageCache::wakeForCompaction() {
    const double now = clockTime();
    if (now < m_compactWake) return; // asked for already
    m_compactWake = std::max(now, m_atlasChangedTime + atlasQuietSeconds);
    requestFrameAfter(m_compactWake - now); // now, when only frames are missing
}

void ImageCache::compactAtlas() {
    if (!m_compactPending) return;
    const int frame = currentFrame();
    if (clockTime() < m_atlasChangedTime + atlasQuietSeconds || frame < m_atlasChangedFrame + 2) {
        wakeForCompaction();
        return;
    }
    m_compactPending = false;
    // The page with the fewest images (the latest of those: the earlier pages are tried first for room).
    AtlasPage* from = nullptr;
    for (const auto& p : m_pages)
        if (!p->stuck && !atlasPageLost(*p->texture) && (!from || p->images <= from->images)) from = p.get();
    std::vector<Image*> moving;
    for (auto& [name, image] : m_images)
        if (from && image.m_page == from) moving.push_back(&image);
    // Decodes for a page no longer the one to empty (images came and went meanwhile) aren't kept.
    std::erase_if(m_moveDecodes, [&](const auto& entry) {
        const auto it = m_images.find(entry.first);
        return !from || it == m_images.end() || it->second.m_page != from;
    });
    if (!from || m_pages.size() < 2) return;
    // Tried on a copy of the other pages' room, in the order placeInAtlas() takes them.
    std::vector<AtlasRoom> rooms;
    for (const auto& p : m_pages)
        if (p.get() != from && !atlasPageLost(*p->texture)) rooms.push_back(p->room);
    for (const Image* image : moving) {
        const int width = image->m_width + 2 * atlasGutter;
        const int height = image->m_height + 2 * atlasGutter;
        if (std::ranges::none_of(rooms, [&](AtlasRoom& r) { return r.allocate(width, height, frame).has_value(); }))
            return;
    }
    std::size_t moved = 0;
    bool decoding = false;
    for (Image* image : moving) {
        if (moved == atlasMovesPerFrame) break;
        // Its pixels are only on the GPU now: decoded again, from the file it was decoded from.
        Loaded loaded;
        Request again = request(*image, image->m_shown);
        again.reduction = image->m_reduction;
        if (!m_async) {
            loaded = load(m_resources, again);
        } else if (const auto it = m_moveDecodes.find(image->m_name); it != m_moveDecodes.end()) {
            loaded = std::move(it->second);
            m_moveDecodes.erase(it);
        } else {
            // Its result requests the frame that moves it.
            if (image->m_moveTicket == 0) image->m_moveTicket = decodeInBackground(*image, std::move(again));
            decoding = true;
            continue;
        }
        const DecodedImage& decoded = loaded.decoded;
        if (!loaded.found || !decoded.ok() || !decoded.pixels || decoded.width != image->m_width ||
            decoded.height != image->m_height || loaded.modified != image->m_modified ||
            loaded.stamp != image->m_stamp) {
            from->stuck = true; // refresh() drops a changed image; until then, it stays where it is
            return;
        }
        const int x = image->m_slotX;
        const int y = image->m_slotY;
        const int w = image->m_slotWidth;
        const int h = image->m_slotHeight;
        // The room went to images loaded since (or no memory for a page's buffer): an image that leaves tries again.
        if (!placeInAtlas(*image, decoded, from)) return;
        ++m_moves;
        ++moved;
        freeSlot(from, x, y, w, h); // the last one releases `from`
    }
    // The rest of the page's images in the next frame; once it went, another page may go too. An image that goes into
    // a page or leaves one meanwhile holds it off until the atlas is quiet again.
    m_compactPending = true;
    if (!decoding) requestFrame();
}

bool ImageCache::failed(const Image& image) { return !image.m_error.empty() && !image.loading(); }

void ImageCache::fail(Image& image, std::string error) {
    const bool counted = failed(image);
    image.m_error = std::move(error);
    if (!counted && failed(image)) ++m_failures;
}

void ImageCache::freeUploadedPixels() {
    std::erase_if(m_uploading, [this](const std::pair<std::string, ImTextureData*>& entry) {
        const auto it = m_images.find(entry.first);
        // Dropped meanwhile (its texture went with it), or replaced by a later decode with a texture of its own.
        if (it == m_images.end() || it->second.m_texture.get() != entry.second) return true;
        ImTextureData* texture = entry.second;
        if (texture->Status != ImTextureStatus_OK) return false; // not uploaded yet
        // On the GPU now: the backend reads Pixels only to create or update a texture, and nothing updates these.
        DecodedImage::FreePixels{}(texture->Pixels);
        texture->Pixels = nullptr;
        return true;
    });
    // A page's buffer holds only the slots put in since it was last uploaded: none is needed again.
    for (const auto& page : m_pages)
        if (page->texture->Pixels && page->texture->Status == ImTextureStatus_OK) page->freePixels();
}

void ImageCache::takeResults() {
    if (!m_inbox->ready.load(std::memory_order_acquire)) return;
    std::vector<Inbox::Result> results;
    {
        std::scoped_lock lock{m_inbox->mutex};
        results.swap(m_inbox->results);
        m_inbox->ready.store(false, std::memory_order_relaxed);
    }
    for (auto& r : results) {
        const auto it = m_images.find(r.name);
        if (it != m_images.end() && r.ticket == it->second.m_moveTicket) {
            it->second.m_moveTicket = 0;
            it->second.m_wanted.reset();
            if (!r.cancelled) m_moveDecodes.insert_or_assign(r.name, std::move(r.loaded));
            continue;
        }
        if (it != m_images.end() && r.ticket == it->second.m_reloadTicket) {
            it->second.m_reloadTicket = 0;
            it->second.m_wanted.reset();
            if (!r.cancelled) m_reloaded.insert_or_assign(r.name, std::move(r.loaded));
            continue;
        }
        // Dropped meanwhile (refresh(), clear(); eviction spares loading images), or asked for again since.
        if (it == m_images.end() || it->second.m_ticket != r.ticket) continue;
        Image& image = it->second;
        image.m_ticket = 0;
        image.m_wanted.reset();
        if (r.cancelled) {
            // Not this image's fault: kept as an error for now (the reference get() gave may still be in use this
            // frame), and decoded again by a later get(), or once refresh() dropped it.
            fail(image, "image '" + image.m_name + "': decoding was cancelled");
            image.m_stale = true;
            retryLater(image);
            continue;
        }
        finish(image, std::move(r.loaded));
    }
}

const ImageCache::Image& ImageCache::get(std::string_view name, ShownSize shown, bool check) {
    takeResults();
    // The keys are canonical names (or invalid names as given), and an Image element asks with the canonical name it
    // was given back, so a name is looked up as it is first: normalizing it costs a few strings, every frame. A
    // name that isn't canonical can't equal a key (its canonical form is the only valid name that does).
    if (const auto it = m_images.find(name); it != m_images.end()) {
        use(it->second, shown, check);
        return it->second;
    }
    const std::string key = keyOf(name);
    if (const auto it = m_images.find(key); it != m_images.end()) {
        use(it->second, shown, check);
        return it->second;
    }

    Image& image = m_images.emplace(key, Image{}).first->second;
    image.m_name = key;
    image.m_file = platform::isFileAddress(key);
    use(image, shown, false);
    image.m_shown = shown;
    start(image);
    return image;
}

bool ImageCache::contains(std::string_view name) const {
    return m_images.contains(name) || m_images.contains(keyOf(name)); // canonical already (see get())
}

std::vector<std::string> ImageCache::names() const {
    std::vector<std::string> out;
    out.reserve(m_images.size());
    for (const auto& [name, image] : m_images)
        out.push_back(name);
    return out;
}

std::size_t ImageCache::decodeCount() const { return m_decodes; }

bool ImageCache::atlas() const { return m_atlas; }
void ImageCache::setAtlas(bool atlas) { m_atlas = atlas; }
std::size_t ImageCache::atlasPageCount() const { return m_pages.size(); }
std::size_t ImageCache::atlasMoveCount() const { return m_moves; }
std::size_t ImageCache::atlasImageCount() const {
    std::size_t n = 0;
    for (const auto& page : m_pages)
        n += page->images;
    return n;
}

bool ImageCache::async() const { return m_async; }
void ImageCache::setAsync(bool async) { m_async = async; }

std::size_t ImageCache::pendingCount() const {
    std::scoped_lock lock{m_inbox->mutex};
    return m_inbox->inFlight + m_inbox->results.size();
}

bool ImageCache::waitForPending(std::chrono::milliseconds timeout) {
    {
        std::unique_lock lock{m_inbox->mutex};
        m_inbox->finished.wait_for(lock, timeout, [&] { return m_inbox->inFlight == 0; });
    }
    takeResults();
    return pendingCount() == 0;
}

std::size_t ImageCache::budget() const { return m_budget; }
void ImageCache::setBudget(std::size_t bytes) { m_budget = bytes; }
void ImageCache::setMaxTextureSize(std::function<int()> maxTextureSize) {
    m_maxTextureSize = std::move(maxTextureSize);
}
int ImageCache::maxTextureSize() const { return m_maxTextureSize ? m_maxTextureSize() : 0; }
double ImageCache::idleSeconds() const { return m_idleSeconds; }
void ImageCache::setIdleSeconds(double seconds) { m_idleSeconds = seconds > 0.0 ? seconds : 0.0; } // NaN: 0

double ImageCache::frameTime() {
    const int frame = currentFrame();
    if (frame != m_timeFrame) {
        m_timeFrame = frame;
        m_frameTime = clockTime();
    }
    return m_frameTime;
}

std::size_t ImageCache::evictIdle() {
    if (!(m_idleSeconds > 0.0)) return 0;
    const int keepFrom = currentFrame() - 1;
    const double now = clockTime();
    std::size_t dropped = 0;
    for (auto it = m_images.begin(); it != m_images.end();) {
        const Image& image = it->second;
        if (image.m_bytes > 0 && image.m_lastUsed < keepFrom && now - image.m_lastUsedTime >= m_idleSeconds) {
            it = drop(it);
            ++dropped;
        } else {
            ++it;
        }
    }
    return dropped;
}

double ImageCache::secondsUntilIdleSweep() const {
    constexpr double never = std::numeric_limits<double>::infinity();
    if (!(m_idleSeconds > 0.0)) return never;
    const int keepFrom = currentFrame() - 1;
    double due = never;
    for (const auto& [name, image] : m_images)
        if (image.m_bytes > 0 && image.m_lastUsed < keepFrom) due = std::min(due, image.m_lastUsedTime + m_idleSeconds);
    if (due == never) return never;
    due = std::max(due, m_lastSweep + m_idleSeconds / 4.0);
    return std::max(0.0, due - clockTime());
}

std::size_t ImageCache::sweepIdle() {
    m_lastSweep = clockTime();
    const std::size_t dropped = evictIdle();
    // A released texture is destroyed by the backend in the next frame (see collect()); pages are compacted after one.
    if (!m_released.empty()) requestFrame();
    if (m_compactPending) wakeForCompaction();
    return dropped;
}
std::size_t ImageCache::bytes() const { return m_bytes; }

void ImageCache::dropPixels(Image& image) {
    m_bytes -= image.m_bytes;
    if (image.m_bytes > 0 && image.m_width < atlasMaxSide && image.m_height < atlasMaxSide) --m_smallImages;
    image.m_bytes = 0;
    image.m_width = image.m_height = image.m_fullWidth = image.m_fullHeight = 0;
    release(std::move(image.m_texture));
    leaveAtlas(image);
    m_moveDecodes.erase(image.m_name);
}

ImageCache::Images::iterator ImageCache::drop(Images::iterator it) {
    Image& image = it->second;
    if (failed(image)) --m_failures;
    if (image.m_wanted) image.m_wanted->store(false, std::memory_order_relaxed); // a decode not started yet skips
    dropPixels(image);
    m_reloaded.erase(it->first);
    return m_images.erase(it);
}

std::size_t ImageCache::refresh() {
    std::size_t dropped = 0;
    for (auto it = m_images.begin(); it != m_images.end();) {
        // A loading image's time isn't known yet (see m_modified).
        if (!it->second.m_stale &&
            (it->second.m_file || it->second.loading() || m_resources.modified(it->first) == it->second.m_modified)) {
            ++it;
            continue;
        }
        it = drop(it);
        ++dropped;
    }
    return dropped;
}

std::size_t ImageCache::refresh(const std::map<std::string, std::optional<ResourceTime>>& times) {
    std::size_t dropped = 0;
    for (auto it = m_images.begin(); it != m_images.end();) {
        const auto time = times.find(it->first);
        if (!it->second.m_stale &&
            (it->second.m_file || time == times.end() || it->second.loading() || time->second == it->second.m_modified)) {
            ++it;
            continue;
        }
        it = drop(it);
        ++dropped;
    }
    return dropped;
}

void ImageCache::clear() {
    for (auto it = m_images.begin(); it != m_images.end();)
        it = drop(it);
    m_bytes = 0;
    m_failures = 0;
    m_smallImages = 0;
}

std::size_t ImageCache::trim() {
    const int keepFrom = currentFrame() - 1;
    std::size_t dropped = 0;
    for (auto it = m_images.begin(); it != m_images.end();) {
        // A loading image is spared too: its decode is under way, and it will be drawn when it's done.
        if (!it->second.loading() && (failed(it->second) || it->second.m_lastUsed < keepFrom)) {
            it = drop(it);
            ++dropped;
        } else {
            ++it;
        }
    }
    if (!m_released.empty()) requestFrame();
    if (m_compactPending) wakeForCompaction();
    return dropped;
}

void ImageCache::collect() {
    takeResults();
    replaceReloaded();
    freeUploadedPixels();
    std::erase_if(m_released, [this](const Texture& texture) {
        if (texture->Status != ImTextureStatus_Destroyed) return false;
        unregister(texture.get());
        return true;
    });
    evict();
    compactAtlas();
    // A released texture is destroyed by the backend only in a frame that comes after the release (NewFrame marks it,
    // the backend destroys it while drawing): ask for one, or it would wait for the next input.
    if (!m_released.empty()) requestFrame();
}

void ImageCache::evict() {
    evictIdle();

    // Drawn before the previous frame: no draw list still to be drawn refers to it. Least recently drawn first; among
    // equals, the map's (name) order.
    const int keepFrom = currentFrame() - 1;
    const auto leastRecent = [&](auto&& pick) {
        std::vector<Images::iterator> out;
        for (auto it = m_images.begin(); it != m_images.end(); ++it)
            if (pick(it->second) && it->second.m_lastUsed < keepFrom) out.push_back(it);
        std::ranges::stable_sort(out, {}, [](Images::iterator it) { return it->second.m_lastUsed; });
        return out;
    };

    if (m_budget != 0 && m_bytes > m_budget)
        for (const auto& it : leastRecent([](const Image& image) { return image.m_bytes > 0; })) {
            if (m_bytes <= m_budget) break;
            drop(it);
        }

    // Failures cost no pixels, but each is a name and a message: a script making up names (a missing frame of an
    // animation, a user's input) would grow the cache for ever.
    // m_failures is kept up to date as images fail and go, so the walk happens only when there are too many.
    if (m_failures > maxFailures)
        for (const auto& it : leastRecent([](const Image& image) { return failed(image); })) {
            if (m_failures <= maxFailures) break;
            drop(it); // counts it out of m_failures
        }
}

void ImageCache::release(Texture texture) {
    if (!texture) return;
    // Never uploaded (no backend, or released before a frame drew it), or gone with the backend's device: nothing on the
    // GPU to free. Released only between frames, so no draw list still to be drawn refers to it.
    if (texture->TexID == imgui::invalidTextureId &&
        (texture->Status == ImTextureStatus_WantCreate || texture->Status == ImTextureStatus_Destroyed)) {
        unregister(texture.get());
        return;
    }
    // The next NewFrame() turns this into WantDestroy; the backend destroys it after that frame is drawn, and
    // collect() deletes it.
    texture->WantDestroyNextFrame = true;
    m_released.push_back(std::move(texture));
}

void ImageCache::unregister(ImTextureData* texture) const {
    if (!m_context || ImGui::GetCurrentContext() != m_context) return;
    ImGui::UnregisterUserTexture(texture);
    // The backend's list still holds it until the end of the next frame (ImGui rebuilds it there): an app that quits
    // before then would shut its backend down over a deleted texture.
    ImGui::GetPlatformIO().Textures.find_erase(texture);
}

} // namespace imlui
