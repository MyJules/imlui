// The cache registry: every cache and per-ID or per-element store in imlui registers here once, with a name, the bound
// that keeps it from growing for good (Bound) and a function that tells its size. The memory stats
// (imlui.diag.memory_stats), the dev overlay and its warnings, and the leak suite read every registered store through
// it, so a new cache is watched and checked as soon as it registers.
//
// A store that lives as long as the program registers from its module's private fragment, with a namespace-scope
// `const bool registered = diag::registerCache(...)` (modules initialize what they import first, so the registry is
// there); one that belongs to an object (an ImageCache, a Renderer) keeps a CacheRegistration, which unregisters it
// when the object goes. A store that holds what it can rebuild (entries not in use) may also register a trim function,
// which trimCaches() calls when the OS runs low on memory. Main thread only, like everything that renders: the size and
// trim functions run there.
export module imlui.diag.cache_registry;

import std;

import lua;
import imlui.platform.leak_report;

export namespace imlui::diag {

/// How a store is bounded: what keeps it from growing with the app's lifetime.
enum class BoundKind {
    OwnedByElement, ///< an entry per live element (or per element-made ID), dropped when the element dies
    OwnedByScript,  ///< what the app's code holds (a timer, a task, an object): goes when the code lets go of it
    Lru,            ///< least recently used entries dropped above `limit` (and by age when `frames`/`seconds`)
    Age,            ///< entries not used for `frames` frames (and `seconds` seconds) are dropped
    Cap,            ///< cleared or trimmed when it reaches `limit` entries
    Budget,         ///< bytes kept under `limit` (an entry in use is spared)
    Swept,          ///< swept of dead entries each time it doubled (at least `limit` entries): up to twice what lives
    PerState,       ///< one entry per distinct configuration in use (a theme's fonts, a format, a mount)
    Drained,        ///< emptied as it is processed (each frame, or as its work runs)
};

/// A store's bound. The factories say which fields count.
struct Bound {
    BoundKind kind = BoundKind::OwnedByElement;
    std::size_t limit = 0; ///< Lru, Cap: entries; Budget: bytes; Swept: the smallest size it sweeps at
    int frames = 0;        ///< Lru, Age: unused for this many frames ...
    double seconds = 0.0;  ///< ... and this many seconds

    static constexpr Bound ownedByElement() { return {.kind = BoundKind::OwnedByElement}; }
    static constexpr Bound ownedByScript() { return {.kind = BoundKind::OwnedByScript}; }
    static constexpr Bound lru(std::size_t cap, int frames = 0, double seconds = 0.0) {
        return {.kind = BoundKind::Lru, .limit = cap, .frames = frames, .seconds = seconds};
    }
    static constexpr Bound age(int frames, double seconds = 0.0) {
        return {.kind = BoundKind::Age, .frames = frames, .seconds = seconds};
    }
    static constexpr Bound cap(std::size_t entries) { return {.kind = BoundKind::Cap, .limit = entries}; }
    static constexpr Bound budget(std::size_t bytes) { return {.kind = BoundKind::Budget, .limit = bytes}; }
    static constexpr Bound swept(std::size_t minimum) { return {.kind = BoundKind::Swept, .limit = minimum}; }
    static constexpr Bound perState() { return {.kind = BoundKind::PerState}; }
    static constexpr Bound drained() { return {.kind = BoundKind::Drained}; }
};

/// What a size function reports.
struct CacheSize {
    std::size_t entries = 0;
    std::optional<std::size_t> bytes{}; ///< when the store knows them
    /// The bound's limit now, for a limit set at run time (an image cache's budget); else the registered one.
    std::optional<std::size_t> limit{};
};

/// What a size function may look at: the Lua state of the app (null when there is none; a store in Lua reports 0).
struct CacheContext {
    lua::State* state = nullptr;
    /// Which cacheSnapshot() asks (a new number each call, set by it): stores that share one walk (the DSL's tables)
    /// take it once per snapshot.
    std::uint64_t snapshot = 0;
};

using CacheSizeFn = std::function<CacheSize(const CacheContext&)>;
/// Drops what the store can rebuild when it is needed again (entries not in use now): trimCaches() calls it, between
/// frames, when the OS runs low on memory. What the current or the previous frame used (a draw list still to be drawn
/// may refer to it) stays.
using CacheTrimFn = std::function<void()>;

/// A registered store and its size now.
struct CacheInfo {
    std::string name{};
    Bound bound{};
    CacheSize size{};
};

/// Registers a store that lives as long as the program, with its trim function if it has one. Returns true, for a
/// namespace-scope initializer.
bool registerCache(std::string name, Bound bound, CacheSizeFn size, CacheTrimFn trim = {});
/// Registers a Lua table the state keeps in its registry under `registryKey`: its entries are counted (a walk).
bool registerLuaTable(std::string name, std::string registryKey, Bound bound);

/// A store registered for as long as the object that owns it: unregistered when destroyed. Movable, not copyable.
class CacheRegistration {
public:
    CacheRegistration() = default;
    CacheRegistration(std::string name, Bound bound, CacheSizeFn size, CacheTrimFn trim = {});
    ~CacheRegistration();
    CacheRegistration(CacheRegistration&& other) noexcept;
    CacheRegistration& operator=(CacheRegistration&& other) noexcept;
    CacheRegistration(const CacheRegistration&) = delete;
    CacheRegistration& operator=(const CacheRegistration&) = delete;

private:
    std::uint64_t m_id = 0;
};

/// Every registered store with its size now, in the order they registered. Stores registered by several objects (two
/// image caches) appear once per registration.
[[nodiscard]] std::vector<CacheInfo> cacheSnapshot(const CacheContext& context = {});
/// A store trimCaches() trimmed: its size before and after.
struct CacheTrim {
    std::string name{};
    CacheSize before{};
    CacheSize after{};
};
/// Calls every registered trim function (in the order they registered), between frames, and returns the stores it
/// trimmed with their sizes before and after.
std::vector<CacheTrim> trimCaches(const CacheContext& context = {});

/// The names registered, sorted, each once.
[[nodiscard]] std::vector<std::string> cacheNames();

/// The hard limit a store's size is checked against: entries for Lru and Cap, bytes for Budget (0 budget: none);
/// nullopt for the kinds bounded otherwise (by their owners, by age, by sweeps).
[[nodiscard]] std::optional<std::size_t> hardLimit(const CacheInfo& info);
/// The size hardLimit() is compared with: the bytes for a Budget, the entries otherwise.
[[nodiscard]] std::size_t boundedSize(const CacheInfo& info);
/// Whether the store holds more than `factor` times its hard limit (false without one).
[[nodiscard]] bool overBound(const CacheInfo& info, double factor = 1.0);
/// The kind's name, as the stats and the overlay print it ("lru", "ownedByElement", ...).
[[nodiscard]] std::string_view boundName(BoundKind kind);

} // namespace imlui::diag

module :private;

namespace imlui::diag {

namespace {

struct Entry {
    std::uint64_t id;
    std::string name{};
    Bound bound{};
    CacheSizeFn size;
    CacheTrimFn trim;
};

/// Allocated once and never destroyed: a CacheRegistration may be destroyed during static destruction (an Engine in
/// static storage). Emptied right before the exit leak report of a debug build (newUntilExit).
std::vector<Entry>& entries() {
    static auto* const list = platform::newUntilExit<std::vector<Entry>>();
    return *list;
}
std::uint64_t nextId = 1;

std::uint64_t add(std::string name, Bound bound, CacheSizeFn size, CacheTrimFn trim) {
    const std::uint64_t id = nextId++;
    entries().push_back({id, std::move(name), bound, std::move(size), std::move(trim)});
    return id;
}

} // namespace

bool registerCache(std::string name, Bound bound, CacheSizeFn size, CacheTrimFn trim) {
    add(std::move(name), bound, std::move(size), std::move(trim));
    return true;
}

bool registerLuaTable(std::string name, std::string registryKey, Bound bound) {
    return registerCache(std::move(name), bound, [key = std::move(registryKey)](const CacheContext& c) {
        CacheSize out;
        lua::State* state = c.state;
        if (!state || !lua::checkstack(state, 4)) return out;
        const int top = lua::gettop(state);
        if (lua::rawgetfield(state, lua::registryIndex, key.c_str()) == lua::Type::Table) {
            lua::pushnil(state);
            while (lua::next(state, -2)) {
                ++out.entries;
                lua::pop(state);
            }
        }
        lua::settop(state, top);
        return out;
    });
}

CacheRegistration::CacheRegistration(std::string name, Bound bound, CacheSizeFn size, CacheTrimFn trim)
    : m_id{add(std::move(name), bound, std::move(size), std::move(trim))} {}

CacheRegistration::~CacheRegistration() {
    if (m_id != 0) std::erase_if(entries(), [&](const Entry& e) { return e.id == m_id; });
}

CacheRegistration::CacheRegistration(CacheRegistration&& other) noexcept : m_id{std::exchange(other.m_id, 0)} {}

CacheRegistration& CacheRegistration::operator=(CacheRegistration&& other) noexcept {
    if (this != &other) {
        if (m_id != 0) std::erase_if(entries(), [&](const Entry& e) { return e.id == m_id; });
        m_id = std::exchange(other.m_id, 0);
    }
    return *this;
}

std::vector<CacheInfo> cacheSnapshot(const CacheContext& asked) {
    static std::uint64_t snapshots = 0;
    CacheContext context = asked;
    context.snapshot = ++snapshots;
    std::vector<CacheInfo> out;
    out.reserve(entries().size());
    // By index: a size function must not register, but a copy of the list would cost more than it saves.
    for (std::size_t i = 0; i < entries().size(); ++i) {
        const Entry& e = entries()[i];
        out.push_back({e.name, e.bound, e.size ? e.size(context) : CacheSize{}});
    }
    return out;
}

std::vector<CacheTrim> trimCaches(const CacheContext& context) {
    // By id, looked up again around each call: a trim function may register or unregister stores (the list moves).
    std::vector<std::uint64_t> ids;
    for (const Entry& e : entries())
        if (e.trim) ids.push_back(e.id);
    std::vector<CacheTrim> out;
    for (const std::uint64_t id : ids) {
        const auto find = [&] { return std::ranges::find(entries(), id, &Entry::id); };
        auto it = find();
        if (it == entries().end()) continue;
        CacheTrim trimmed{.name = it->name, .before = it->size ? it->size(context) : CacheSize{}};
        const CacheTrimFn trim = it->trim; // a copy: `it` may not outlive the call
        trim();
        it = find();
        if (it == entries().end()) continue;
        trimmed.after = it->size ? it->size(context) : CacheSize{};
        out.push_back(std::move(trimmed));
    }
    return out;
}

std::vector<std::string> cacheNames() {
    std::vector<std::string> out;
    for (const Entry& e : entries())
        out.push_back(e.name);
    std::ranges::sort(out);
    const auto [first, last] = std::ranges::unique(out);
    out.erase(first, last);
    return out;
}

std::optional<std::size_t> hardLimit(const CacheInfo& info) {
    const std::size_t limit = info.size.limit.value_or(info.bound.limit);
    switch (info.bound.kind) {
    case BoundKind::Lru:
    case BoundKind::Cap: return limit;
    case BoundKind::Budget: return limit > 0 ? std::optional{limit} : std::nullopt;
    default: return std::nullopt;
    }
}

std::size_t boundedSize(const CacheInfo& info) {
    return info.bound.kind == BoundKind::Budget ? info.size.bytes.value_or(0) : info.size.entries;
}

bool overBound(const CacheInfo& info, double factor) {
    const std::optional<std::size_t> limit = hardLimit(info);
    return limit && static_cast<double>(boundedSize(info)) > static_cast<double>(*limit) * factor;
}

std::string_view boundName(BoundKind kind) {
    switch (kind) {
    case BoundKind::OwnedByElement: return "ownedByElement";
    case BoundKind::OwnedByScript: return "ownedByScript";
    case BoundKind::Lru: return "lru";
    case BoundKind::Age: return "age";
    case BoundKind::Cap: return "cap";
    case BoundKind::Budget: return "budget";
    case BoundKind::Swept: return "swept";
    case BoundKind::PerState: return "perState";
    case BoundKind::Drained: return "drained";
    }
    return "unknown";
}

} // namespace imlui::diag
